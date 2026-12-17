/* ai_outline.c — what a source file defines. See ai_outline.h. */
#include "ai_outline.h"

#include <ctype.h>
#include <string.h>

#include "lookup.h"

#define SHOW 160 /* characters of a line */

typedef struct Language Language;

typedef struct {
    const char *path, *text;
    size_t len;
    const Language *lang;
    AiStrBuf *out;
    long row, n;
    int comment, fence;  /* inside a C comment; inside ``` */
    long open;           /* C: the row of "typedef struct {", until its name comes */
    size_t open_at, open_len;
} Outline;

/* One line of the text: s[0..n), which starts at `at` in the text. */
typedef void (*LineFn)(Outline *o, const char *s, size_t n, size_t at);

struct Language {
    const char *exts;      /* " .c .h " */
    const char *shebang;   /* a part of the #! line, or NULL */
    LineFn line;
    const char *before;    /* " static pub " — words that may stand before a keyword */
    const char *keywords;  /* " fn struct " — what a definition starts with */
    int c_comments;
};

/* ---- small things ------------------------------------------------------------------------- */

static int is_word(char c) { return isalnum((unsigned char)c) || c == '_' || c == '$'; }

static size_t blanks(const char *s, size_t n, size_t i)
{
    while (i < n && (s[i] == ' ' || s[i] == '\t'))
        i++;
    return i;
}

static size_t word_len(const char *s, size_t n, size_t i)
{
    size_t from = i;
    while (i < n && is_word(s[i]))
        i++;
    return i - from;
}

/* Is the word s[0..n) in a list like " static pub "? */
static int in_list(const char *list, const char *s, size_t n)
{
    if (!n || n > 30)
        return 0;
    for (const char *p = list; (p = strchr(p, ' ')) != NULL; p++)
        if (strncmp(p + 1, s, n) == 0 && p[1 + n] == ' ')
            return 1;
    return 0;
}

static void put(Outline *o, long row, const char *s, size_t n)
{
    while (n && (isspace((unsigned char)s[n - 1]) || s[n - 1] == '{'))
        n--;
    size_t i = blanks(s, n, 0);
    ai_strbuf_printf(o->out, "L%ld  %*s", row, (int)(i > 24 ? 24 : i), ""); /* nesting shows */
    ai_strbuf_add_line(o->out, s + i, n - i, SHOW);
    ai_strbuf_puts(o->out, "\n");
    o->n++;
}

/* ---- keywords: Python, JavaScript, Rust, Go ------------------------------------------------- */

/* Does the line define something: "pub async fn name"? */
static int by_keyword(const Language *l, const char *s, size_t n)
{
    for (size_t i = blanks(s, n, 0); i < n; i = blanks(s, n, i)) {
        size_t w = word_len(s, n, i);
        if (in_list(l->keywords, s + i, w) && (i + w == n || strchr(" \t<(!*", s[i + w])))
            return 1;
        if (!w || !in_list(l->before, s + i, w))
            return 0;
        i += w;
        if (i < n && s[i] == '(') { /* pub(crate) */
            const char *end = memchr(s + i, ')', n - i);
            i = end ? (size_t)(end - s) + 1 : n;
        }
    }
    return 0;
}

static void keyword_line(Outline *o, const char *s, size_t n, size_t at)
{
    (void)at;
    if (by_keyword(o->lang, s, n))
        put(o, o->row, s, n);
}

static void go_line(Outline *o, const char *s, size_t n, size_t at)
{
    if (n && s[0] != ' ' && s[0] != '\t') /* a func inside of one is a value */
        keyword_line(o, s, n, at);
}

/* ---- JavaScript: also methods, and functions with a name from a const ---------------------------- */

static int ends_with(const char *s, size_t n, const char *end)
{
    size_t e = strlen(end);
    while (n && isspace((unsigned char)s[n - 1]))
        n--;
    return n >= e && memcmp(s + n - e, end, e) == 0;
}

static int holds(const char *s, size_t n, const char *what)
{
    size_t w = strlen(what);
    for (size_t i = 0; i + w <= n; i++)
        if (memcmp(s + i, what, w) == 0)
            return 1;
    return 0;
}

#define CONTROL " if else for while switch catch return do with function new await throw case try "

/* "  async load(url) {": a name right before the (, and no control word. */
static int is_method(const Language *l, const char *s, size_t n)
{
    size_t i = blanks(s, n, 0), w = word_len(s, n, i);
    if (!i || !ends_with(s, n, "{"))
        return 0;
    while (w && in_list(l->before, s + i, w) && i + w < n && s[i + w] == ' ') {
        i = blanks(s, n, i + w);
        w = word_len(s, n, i);
    }
    return w && i + w < n && s[i + w] == '(' && !in_list(CONTROL, s + i, w) &&
           !holds(s + i, n - i, "=>") && !holds(s + i, n - i, "function");
}

/* "export const load = async (url) => {", only where it is not nested. */
static int is_const_function(const char *s, size_t n)
{
    if (!n || isspace((unsigned char)s[0]))
        return 0;
    size_t i = strncmp(s, "export ", n < 7 ? n : 7) == 0 ? 7 : 0, w = word_len(s, n, i);
    const char *eq = memchr(s, '=', n);
    if (!eq || !in_list(" const let var ", s + i, w))
        return 0;
    size_t from = blanks(s, n, (size_t)(eq - s) + 1);
    return holds(s + from, n - from, "=>") ||
           (n - from >= 8 && holds(s + from, n - from < 15 ? n - from : 15, "function"));
}

static void js_line(Outline *o, const char *s, size_t n, size_t at)
{
    const Language *l = o->lang;
    (void)at;
    if (by_keyword(l, s, n) || is_method(l, s, n) || is_const_function(s, n))
        put(o, o->row, s, n);
}

/* ---- C and C++ --------------------------------------------------------------------------------- */

static int is_header(const Outline *o)
{
    const char *dot = strrchr(o->path, '.');
    return dot && dot[1] == 'h';
}

/* What comes after the parameters that start in this line: '{' for a body,
 * ';' for a prototype. They may go on over some lines. */
static char after_params(const Outline *o, size_t at)
{
    size_t most = o->len - at > 4000 ? at + 4000 : o->len;
    int depth = 0, seen = 0;
    for (size_t i = at; i < most; i++) {
        char c = o->text[i];
        depth += c == '(' ? 1 : c == ')' ? -1 : 0;
        seen |= c == '(';
        if (seen && depth <= 0 && (c == '{' || c == ';'))
            return c;
    }
    return 0;
}

/* A struct, union, enum, class or namespace with its body, not a variable
 * or a function's type. */
static int is_tag(const char *s, size_t n)
{
    size_t i = 0, w = word_len(s, n, 0);
    while (in_list(" static const extern typedef inline ", s + i, w)) {
        i = blanks(s, n, i + w);
        w = word_len(s, n, i);
    }
    if (!in_list(" struct union enum class namespace ", s + i, w))
        return 0;
    const char *body = memchr(s, '{', n);
    size_t head = body ? (size_t)(body - s) : n;
    return !memchr(s, '(', head) && !memchr(s, ';', head) && !memchr(s, '=', head) &&
           (body || !ends_with(s, n, ","));
}

static void c_function(Outline *o, const char *s, size_t n, size_t at)
{
    char name[128];
    size_t end = n;
    while (end && (isspace((unsigned char)s[end - 1]) || strchr(";,", s[end - 1])))
        end--; /* lookup_func_name() takes neither */
    if (!lookup_func_name(s, end, name, sizeof name) || strncmp(s, "typedef", 7) == 0)
        return;
    char next = after_params(o, at);
    if (next == '{' || (next == ';' && is_header(o)))
        put(o, o->row, s, end);
}

static void c_line(Outline *o, const char *s, size_t n, size_t at)
{
    if (!n || s[0] == ' ' || s[0] == '\t')
        return;
    if (s[0] == '#') { /* #define NAME(x): a macro that looks like a function */
        size_t i = blanks(s, n, 1), w = word_len(s, n, i);
        i = in_list(" define ", s + i, w) ? blanks(s, n, i + w) : n;
        w = word_len(s, n, i);
        if (w && i + w < n && s[i + w] == '(')
            put(o, o->row, s, ends_with(s, n, "\\") ? n - 1 : n);
    } else if (s[0] == '}' && o->open) { /* } Name; */
        AiStrBuf whole = { 0 }; /* freed below */
        ai_strbuf_add(&whole, o->text + o->open_at, o->open_len);
        ai_strbuf_puts(&whole, " ... ");
        ai_strbuf_add(&whole, s, n);
        put(o, o->open, ai_strbuf_str(&whole), whole.len);
        o->out->oom |= whole.oom;
        ai_strbuf_free(&whole);
        o->open = 0;
    } else if (strncmp(s, "typedef", n < 7 ? n : 7) == 0 && n > 7) {
        if (memchr(s, ';', n)) {
            put(o, o->row, s, n);
        } else if (is_tag(s, n)) {
            o->open = o->row;
            o->open_at = at;
            o->open_len = n;
        }
    } else if (is_tag(s, n)) {
        put(o, o->row, s, n);
    } else {
        c_function(o, s, n, at);
    }
}

/* C++ has classes: what is in them is indented. */
static void cpp_line(Outline *o, const char *s, size_t n, size_t at)
{
    size_t i = blanks(s, n, 0);
    if (!i) {
        c_line(o, s, n, at);
        return;
    }
    char name[128];
    size_t w = word_len(s, n, i);
    if (in_list(CONTROL, s + i, w) || !ends_with(s, n, "{"))
        return;
    if (is_tag(s + i, n - i) || lookup_func_name(s + i, n - i, name, sizeof name))
        put(o, o->row, s, n);
}

/* ---- shell and Markdown ------------------------------------------------------------------------------ */

static void shell_line(Outline *o, const char *s, size_t n, size_t at)
{
    size_t i = blanks(s, n, 0), w = 0;
    (void)at;
    int keyword = in_list(" function ", s + i, word_len(s, n, i));
    if (keyword)
        i = blanks(s, n, i + 8);
    while (i + w < n && (is_word(s[i + w]) || strchr("-.:", s[i + w])))
        w++;
    size_t after = blanks(s, n, i + w);
    if (w && (keyword || (after + 1 < n && s[after] == '(' && s[blanks(s, n, after + 1)] == ')')))
        put(o, o->row, s, n);
}

static void markdown_line(Outline *o, const char *s, size_t n, size_t at)
{
    size_t hashes = 0;
    (void)at;
    if (n >= 3 && (strncmp(s, "```", 3) == 0 || strncmp(s, "~~~", 3) == 0))
        o->fence = !o->fence;
    while (hashes < n && s[hashes] == '#')
        hashes++;
    if (!o->fence && hashes && hashes <= 6 && hashes < n && s[hashes] == ' ')
        put(o, o->row, s, n);
}

/* ---- languages ----------------------------------------------------------------------------------------- */

static const Language languages[] = {
    { " .c .h ", NULL, c_line, "", "", 1 },
    { " .cc .cpp .cxx .hh .hpp .hxx ", NULL, cpp_line, "", "", 1 },
    { " .py .pyi ", "python", keyword_line, " async ", " def class ", 0 },
    { " .js .jsx .mjs .cjs .ts .tsx .mts .cts ", "node", js_line,
      " export default async declare abstract public private protected static readonly override "
      "get set const ", " function class interface enum type namespace ", 1 },
    { " .rs ", NULL, keyword_line, " pub async unsafe const extern default ",
      " fn struct enum trait impl mod type union macro_rules ", 1 },
    { " .go ", NULL, go_line, "", " func type ", 1 },
    { " .sh .bash .zsh .ksh ", "sh", shell_line, "", "", 0 },
    { " .md .markdown ", NULL, markdown_line, "", "", 0 },
};

static const Language *language(const Outline *o)
{
    const char *slash = strrchr(o->path, '/'), *dot = strrchr(slash ? slash : o->path, '.');
    const char *nl = memchr(o->text, '\n', o->len);
    size_t first = nl ? (size_t)(nl - o->text) : o->len;
    int script = !dot && first > 2 && strncmp(o->text, "#!", 2) == 0;
    for (size_t i = 0; i < sizeof languages / sizeof languages[0]; i++) {
        const Language *l = &languages[i];
        if (dot ? in_list(l->exts, dot, strlen(dot))
                : script && l->shebang && holds(o->text, first, l->shebang))
            return l;
    }
    return NULL;
}

/* Does a C comment go on after this line? Strings count. */
static int in_comment(const char *s, size_t n, int in)
{
    char quote = 0;
    for (size_t i = 0; i < n; i++) {
        char next = i + 1 < n ? s[i + 1] : '\0';
        if (in) {
            if (s[i] == '*' && next == '/') {
                in = 0;
                i++;
            }
        } else if (quote) {
            if (s[i] == '\\')
                i++;
            else if (s[i] == quote)
                quote = 0;
        } else if (s[i] == '"' || s[i] == '\'') {
            quote = s[i];
        } else if (s[i] == '/' && next == '/') {
            return 0;
        } else if (s[i] == '/' && next == '*') {
            in = 1;
            i++;
        }
    }
    return in;
}

long ai_outline(const char *path, const char *text, size_t len, AiStrBuf *out)
{
    Outline o = { .path = path, .text = text, .len = len, .out = out };
    const Language *l = o.lang = language(&o);
    if (!l)
        return -1;
    for (size_t i = 0; i < len;) {
        const char *nl = memchr(text + i, '\n', len - i);
        size_t end = nl ? (size_t)(nl - text) : len, n = end - i;
        if (n && text[i + n - 1] == '\r')
            n--;
        o.row++;
        if (!o.comment)
            l->line(&o, text + i, n, i);
        if (l->c_comments)
            o.comment = in_comment(text + i, n, o.comment);
        i = end + 1;
    }
    return o.n;
}
