/* syntax.c — language tables and the line tokenizer. See syntax.h.
 * To add a language: write its word lists and one SyntaxDef row below. */
#include "syntax.h"

#include <ctype.h>
#include <string.h>

/* ---- language tables ------------------------------------------------------------ */

static const char *const c_match[] = { ".c", ".h", NULL };
static const char *const c_keywords[] = {
    "auto", "break", "case", "const", "continue", "default", "do", "else", "enum",
    "extern", "for", "goto", "if", "inline", "register", "restrict", "return", "sizeof",
    "static", "struct", "switch", "typedef", "union", "volatile", "while", "NULL",
    "true", "false", "_Static_assert", "_Noreturn", "_Alignof", NULL,
};
static const char *const c_types[] = {
    "void", "char", "short", "int", "long", "float", "double", "signed", "unsigned",
    "bool", "_Bool", "FILE", "va_list", "DIR", NULL,
};

static const char *const make_match[] = { "Makefile", "makefile", "GNUmakefile", ".mk", NULL };
static const char *const make_keywords[] = {
    "ifeq", "ifneq", "ifdef", "ifndef", "else", "endif", "include", "define", "endef",
    "export", "override", ".PHONY", NULL,
};

static const char *const sh_match[] = { ".sh", ".bash", NULL };
static const char *const sh_keywords[] = {
    "if", "then", "else", "elif", "fi", "for", "while", "until", "do", "done", "case",
    "esac", "in", "function", "return", "local", "export", "exit", "set", NULL,
};

static const char *const md_match[] = { ".md", ".markdown", NULL };

static const char *const diff_match[] = { ".diff", ".patch", NULL };

static const char *const none[] = { NULL };

static const SyntaxDef languages[] = {
    /* name        match       keywords       types    line  block open/close  preproc rules */
    { "c",         c_match,    c_keywords,    c_types, "//", "/*", "*/",       1,      0 },
    { "make",      make_match, make_keywords, none,    "#",  NULL, NULL,       0,      0 },
    { "sh",        sh_match,   sh_keywords,   none,    "#",  NULL, NULL,       0,      0 },
    { "markdown",  md_match,   none,          none,    NULL, NULL, NULL,       0,      SYN_MD_FILE },
    { "wiki-list", none,       none,          none,    NULL, NULL, NULL,       0,      SYN_MD_WIKI_LIST },
    { "diff",      diff_match, none,          none,    NULL, NULL, NULL,       0,      SYN_DIFF },
};

const SyntaxDef *syntax_named(const char *name)
{
    for (size_t i = 0; i < sizeof languages / sizeof languages[0]; i++)
        if (strcmp(languages[i].name, name) == 0)
            return &languages[i];
    return NULL;
}

const SyntaxDef *syntax_for_path(const char *path)
{
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    const char *ext = strrchr(base, '.');
    for (size_t i = 0; i < sizeof languages / sizeof languages[0]; i++) {
        for (const char *const *m = languages[i].match; *m; m++) {
            if ((*m)[0] == '.' ? (ext && strcmp(ext, *m) == 0) : strcmp(base, *m) == 0)
                return &languages[i];
        }
    }
    return NULL;
}

/* ---- tokenizer -------------------------------------------------------------------- */

static int is_ident(char c) { return isalnum((unsigned char)c) || c == '_'; }

static int starts(const char *s, size_t len, size_t i, const char *tok)
{
    size_t n = tok ? strlen(tok) : 0;
    return n && i + n <= len && memcmp(s + i, tok, n) == 0;
}

static int in_list(const char *const *list, const char *w, size_t n)
{
    for (; list && *list; list++)
        if (strlen(*list) == n && memcmp(*list, w, n) == 0)
            return 1;
    return 0;
}

static void mark(unsigned char *out, size_t from, size_t to, int tok)
{
    if (out)
        memset(out + from, tok, to - from);
}

/* Length of the word starting at i, with its token type in *tok. */
static size_t scan_word(const SyntaxDef *d, const char *s, size_t len, size_t i, int *tok)
{
    size_t j = i;
    while (j < len && (is_ident(s[j]) || (s[j] == '.' && j == i))) /* ".PHONY" */
        j++;
    size_t n = j - i;
    if (in_list(d->keywords, s + i, n))
        *tok = TOK_KEYWORD;
    else if (in_list(d->types, s + i, n) ||
             (d->c_preproc && n > 2 && s[j - 2] == '_' && s[j - 1] == 't'))
        *tok = TOK_TYPE;
    else
        *tok = -1;
    return n ? n : 1;
}

/* A quoted string from s[i]; backslash escapes the next character. */
static size_t scan_string(const char *s, size_t len, size_t i)
{
    char q = s[i];
    size_t j = i + 1;
    while (j < len && s[j] != q)
        j += (s[j] == '\\' && j + 1 < len) ? 2 : 1;
    return (j < len ? j + 1 : len) - i;
}

/* A diff line is one colour, chosen by how it starts. */
static int diff_line(const char *s, size_t len, unsigned char *out)
{
    static const struct {
        const char *with;
        int tok;
    } rules[] = { /* the first match wins */
        { "diff ", TOK_HEADING }, { "+++ ", TOK_COMMENT }, { "--- ", TOK_COMMENT },
        { "index ", TOK_COMMENT }, { "@@", TOK_PREPROC },  { "+", TOK_ADD },
        { "-", TOK_DEL },
    };
    int tok = TOK_NORMAL;
    for (size_t i = 0; i < sizeof rules / sizeof rules[0] && tok == TOK_NORMAL; i++)
        if (starts(s, len, 0, rules[i].with))
            tok = rules[i].tok;
    mark(out, 0, len, tok);
    return 0;
}

int syntax_tokenize_line(const SyntaxDef *d, const char *s, size_t len, int in_comment,
                         unsigned char *out)
{
    if (d->rules == SYN_DIFF)
        return diff_line(s, len, out);
    if (d->rules)
        return syntax_md_line(d, s, len, in_comment, out);
    size_t i = 0;
    while (i < len && (s[i] == ' ' || s[i] == '\t'))
        i++;
    int base = (d->c_preproc && !in_comment && i < len && s[i] == '#') ? TOK_PREPROC : TOK_NORMAL;
    mark(out, 0, i, base);
    while (i < len) {
        if (in_comment) {
            size_t j = i;
            while (j < len && !starts(s, len, j, d->block_close))
                j++;
            size_t end = j < len ? j + strlen(d->block_close) : len;
            mark(out, i, end, TOK_COMMENT);
            in_comment = j >= len;
            i = end;
        } else if (starts(s, len, i, d->block_open)) {
            mark(out, i, i + strlen(d->block_open), TOK_COMMENT);
            i += strlen(d->block_open);
            in_comment = 1;
        } else if (starts(s, len, i, d->line_comment) &&
                   (d->line_comment[0] != '#' || i == 0 || isspace((unsigned char)s[i - 1]))) {
            mark(out, i, len, TOK_COMMENT);
            i = len;
        } else if (s[i] == '"' || s[i] == '\'') {
            size_t n = scan_string(s, len, i);
            mark(out, i, i + n, TOK_STRING);
            i += n;
        } else if (isdigit((unsigned char)s[i]) && (i == 0 || !is_ident(s[i - 1]))) {
            size_t j = i;
            while (j < len && (is_ident(s[j]) || s[j] == '.'))
                j++;
            mark(out, i, j, TOK_NUMBER);
            i = j;
        } else if (is_ident(s[i]) || (s[i] == '.' && !d->c_preproc)) {
            int tok;
            size_t n = scan_word(d, s, len, i, &tok);
            mark(out, i, i + n, tok >= 0 && base == TOK_NORMAL ? tok : base);
            i += n;
        } else {
            mark(out, i, i + 1, base);
            i++;
        }
    }
    return in_comment;
}

void syntax_update(Buffer *b, size_t upto)
{
    const SyntaxDef *d = b->syntax;
    if (!d)
        return;
    if (upto >= b->nlines)
        upto = b->nlines - 1;
    if (b->hl_valid == 0) {
        b->lines[0].in_comment = 0;
        b->hl_valid = 1;
    }
    while (b->hl_valid <= upto) {
        const Line *prev = &b->lines[b->hl_valid - 1];
        b->lines[b->hl_valid].in_comment =
            (unsigned char)syntax_tokenize_line(d, prev->s, prev->len, prev->in_comment, NULL);
        b->hl_valid++;
    }
}
