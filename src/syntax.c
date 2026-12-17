/* syntax.c — the line tokenizer. See syntax.h; the languages themselves are
 * in syntax_langs.c. */
#include "syntax.h"

#include <ctype.h>
#include <string.h>

#include "grep.h"

#define STATE_MULTI 2 /* line state: 0, 1 = in a block comment, 2 + k = in multi[k] */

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

/* A line of :grep's results (grep.c): a file's name, a numbered line, or
 * the summary in [ ] at the end. */
static int results_line(const char *s, size_t len, unsigned char *out)
{
    size_t line, text = grep_row(s, len, &line);
    if (text != GREP_NONE) {
        mark(out, 0, text, TOK_COMMENT);
        mark(out, text, len, TOK_NORMAL);
    } else {
        mark(out, 0, len, len && s[0] == '[' && s[len - 1] == ']' ? TOK_COMMENT : TOK_HEADING);
    }
    return 0;
}

/* Which multi-line string starts at i? Its index in d->multi, or -1. */
static int multi_at(const SyntaxDef *d, const char *s, size_t len, size_t i)
{
    for (int k = 0; d->multi && d->multi[k]; k++)
        if (starts(s, len, i, d->multi[k]))
            return k;
    return -1;
}

/* From i inside a comment or a long string: where it ends on this line.
 * *state becomes 0 if it does. */
static size_t finish_block(const SyntaxDef *d, const char *s, size_t len, size_t i, int *state)
{
    const char *close = *state == 1 ? d->block_close : d->multi[*state - STATE_MULTI];
    size_t n = strlen(close);
    for (; i < len; i++) {
        if (*state != 1 && s[i] == '\\') {
            i++; /* an escaped character does not close it */
        } else if (starts(s, len, i, close)) {
            *state = 0;
            return i + n;
        }
    }
    return len;
}

/* Is the string that ended at i a JSON key ("name": ...)? */
static int before_colon(const char *s, size_t len, size_t i)
{
    while (i < len && (s[i] == ' ' || s[i] == '\t'))
        i++;
    return i < len && s[i] == ':';
}

int syntax_tokenize_line(const SyntaxDef *d, const char *s, size_t len, int in_comment,
                         unsigned char *out)
{
    if (d->rules == SYN_DIFF)
        return diff_line(s, len, out);
    if (d->rules == SYN_RESULTS)
        return results_line(s, len, out);
    if (d->rules)
        return syntax_md_line(d, s, len, in_comment, out);
    size_t i = 0;
    while (i < len && (s[i] == ' ' || s[i] == '\t'))
        i++;
    int base = (d->c_preproc && !in_comment && i < len && s[i] == '#') ? TOK_PREPROC : TOK_NORMAL;
    mark(out, 0, i, base);
    while (i < len) {
        int multi = in_comment ? -1 : multi_at(d, s, len, i);
        if (in_comment) {
            int tok = in_comment == 1 ? TOK_COMMENT : TOK_STRING;
            size_t end = finish_block(d, s, len, i, &in_comment);
            mark(out, i, end, tok);
            i = end;
        } else if (multi >= 0) {
            size_t n = strlen(d->multi[multi]);
            mark(out, i, i + n, TOK_STRING);
            i += n;
            in_comment = STATE_MULTI + multi;
        } else if (d->decorators && s[i] == '@' && i + 1 < len && is_ident(s[i + 1])) {
            size_t j = i + 1;
            while (j < len && (is_ident(s[j]) || s[j] == '.'))
                j++;
            mark(out, i, j, TOK_PREPROC);
            i = j;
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
            mark(out, i, i + n, d->key_strings && before_colon(s, len, i + n) ? TOK_TYPE
                                                                              : TOK_STRING);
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
