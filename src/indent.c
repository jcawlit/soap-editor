/* indent.c — brace-based reindenting. See indent.h. */
#include "indent.h"

#include <ctype.h>
#include <string.h>

int indent_supported(const char *path)
{
    static const char *const exts[] = { ".c",  ".h",    ".cc",  ".cpp", ".cxx", ".hpp", ".hh",
                                        ".java", ".js", ".ts",  ".jsx", ".tsx", ".cs",  ".rs",
                                        ".go", ".swift", ".kt", ".css", ".json", ".php", NULL };
    const char *dot = path ? strrchr(path, '.') : NULL;
    for (size_t i = 0; dot && exts[i]; i++)
        if (strcmp(dot, exts[i]) == 0)
            return 1;
    return 0;
}

static size_t skip_ws(const char *s, size_t len, size_t i)
{
    while (i < len && (s[i] == ' ' || s[i] == '\t'))
        i++;
    return i;
}

/* Bracket balance of s[i..len), skipping strings and comments. Updates
 * *in_comment; *last gets the last significant character (or 0). */
static int balance(const char *s, size_t len, size_t i, int *in_comment, char *last)
{
    int net = 0;
    *last = 0;
    for (; i < len; i++) {
        char c = s[i];
        if (*in_comment) {
            if (c == '*' && i + 1 < len && s[i + 1] == '/') {
                *in_comment = 0;
                i++;
            }
            continue;
        }
        if (c == '/' && i + 1 < len && s[i + 1] == '/')
            break;
        if (c == '/' && i + 1 < len && s[i + 1] == '*') {
            *in_comment = 1;
            i++;
            continue;
        }
        if (c == '"' || c == '\'') {
            for (i++; i < len && s[i] != c; i++)
                i += s[i] == '\\';
        } else if (strchr("{([", c)) {
            net++;
        } else if (strchr("})]", c)) {
            net--;
        }
        if (!isspace((unsigned char)c))
            *last = c;
    }
    return net;
}

static int starts_word(const char *s, size_t len, size_t i, const char *w)
{
    size_t n = strlen(w);
    return i + n <= len && memcmp(s + i, w, n) == 0 &&
           (i + n == len || !(isalnum((unsigned char)s[i + n]) || s[i + n] == '_'));
}

/* "if (x)" / "else" / "for (...)" with no '{' or ';': the next line is its body. */
static int braceless_control(const char *s, size_t len, size_t i, int net, char last)
{
    static const char *const words[] = { "if", "else", "for", "while", "do", NULL };
    if (net != 0 || last == '{' || last == ';' || last == '}')
        return 0;
    for (size_t k = 0; words[k]; k++)
        if (starts_word(s, len, i, words[k]))
            return 1;
    return 0;
}

static size_t leading_closers(const char *s, size_t len, size_t i)
{
    size_t n = 0;
    while (i + n < len && strchr("})]", s[i + n]) && s[i + n])
        n++;
    return n;
}

void indent_begin(IndentState *st, const char *s, size_t len, int in_comment, int unit)
{
    *st = (IndentState){ 0, in_comment, 0, unit > 0 ? unit : 4 };
    if (!s)
        return;
    size_t cols = 0, i = 0;
    for (; i < len && (s[i] == ' ' || s[i] == '\t'); i++)
        cols = s[i] == '\t' ? (cols / (size_t)st->unit + 1) * (size_t)st->unit : cols + 1;
    char last;
    int was_comment = st->in_comment;
    size_t lead = was_comment ? 0 : leading_closers(s, len, i);
    int net = balance(s, len, i, &st->in_comment, &last);
    st->depth = (int)(cols / (size_t)st->unit) + (int)lead + net;
    if (st->depth < 0)
        st->depth = 0;
    if (!was_comment && braceless_control(s, len, skip_ws(s, len, i + lead), net + (int)lead, last))
        st->pending = 1;
}

int indent_next(IndentState *st, const char *s, size_t len)
{
    size_t i = skip_ws(s, len, 0);
    if (i == len)
        return -1;
    char last;
    if (st->in_comment) { /* keep " * " lines lined up under the opening slash-star */
        balance(s, len, i, &st->in_comment, &last);
        return st->depth * st->unit + (s[i] == '*' ? 1 : 0);
    }
    if (s[i] == '#') {
        st->depth += balance(s, len, i, &st->in_comment, &last);
        return 0;
    }
    size_t lead = leading_closers(s, len, i);
    int level = st->depth - (int)lead + (s[i] == '{' ? 0 : st->pending);
    int net = balance(s, len, i, &st->in_comment, &last);
    int extra = s[i] == '{' ? 0 : st->pending;
    st->pending = braceless_control(s, len, skip_ws(s, len, i + lead), net + (int)lead, last) ? extra + 1 : 0;
    st->depth += net;
    if (st->depth < 0)
        st->depth = 0;
    return (level > 0 ? level : 0) * st->unit;
}
