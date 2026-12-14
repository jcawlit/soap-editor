/* syntax_md.c — Markdown colouring for .md files and the :wiki tab. Pure.
 *
 *   # Heading                 TOK_HEADING (the whole line)
 *   ``` fenced block ```      TOK_CODE (state carried like a block comment)
 *   `code`                    TOK_CODE
 *   :wiki page, [text](url)   TOK_LINK, so links look like links
 *   - item / * item           the bullet is TOK_KEYWORD
 *       indented 4+           the first column (up to a double space) is
 *                             TOK_CODE: key tables read as "keys  meaning"
 *
 * In the wiki's page list / search results (SYN_MD_WIKI_LIST) the leading
 * "name" or "name:LINE" of a line indented by two spaces is a link too.
 */
#include "syntax.h"

#include <ctype.h>
#include <string.h>

static void mark(unsigned char *out, size_t from, size_t to, int tok)
{
    if (out && to > from)
        memset(out + from, tok, to - from);
}

static size_t indent_of(const char *s, size_t len)
{
    size_t i = 0;
    while (i < len && s[i] == ' ')
        i++;
    return i;
}

static int is_name_char(char c)
{
    return islower((unsigned char)c) || isdigit((unsigned char)c) || c == '-' || c == '_';
}

/* ":wiki name" at i: returns its length, or 0. */
static size_t wiki_link_at(const char *s, size_t len, size_t i)
{
    if (i + 6 >= len || memcmp(s + i, ":wiki ", 6) != 0 || !is_name_char(s[i + 6]))
        return 0;
    size_t j = i + 6;
    while (j < len && is_name_char(s[j]))
        j++;
    return j - i;
}

/* "[text](target)" at i: returns its length, or 0. */
static size_t md_link_at(const char *s, size_t len, size_t i)
{
    if (s[i] != '[')
        return 0;
    const char *close = memchr(s + i, ']', len - i);
    if (!close || (size_t)(close - s) + 1 >= len || close[1] != '(')
        return 0;
    const char *end = memchr(close, ')', len - (size_t)(close - s));
    return end ? (size_t)(end - s) + 1 - i : 0;
}

/* Inline rules over s[from..len): code spans and links. */
static void inline_marks(const char *s, size_t len, size_t from, unsigned char *out)
{
    for (size_t i = from; i < len;) {
        size_t n = wiki_link_at(s, len, i);
        if (n || (n = md_link_at(s, len, i))) {
            mark(out, i, i + n, TOK_LINK);
            i += n;
        } else if (s[i] == '`') {
            const char *end = memchr(s + i + 1, '`', len - i - 1);
            size_t stop = end ? (size_t)(end - s) + 1 : len;
            mark(out, i, stop, TOK_CODE);
            for (size_t k = i + 1; k < stop; k++) /* a link inside `...` stays a link */
                if ((n = wiki_link_at(s, stop, k)))
                    mark(out, k, k + n, TOK_LINK);
            i = stop;
        } else {
            i++;
        }
    }
}

int syntax_md_line(const SyntaxDef *d, const char *s, size_t len, int in_fence,
                   unsigned char *out)
{
    size_t ind = indent_of(s, len);
    mark(out, 0, len, TOK_NORMAL);
    if (ind <= 3 && len - ind >= 3 && memcmp(s + ind, "```", 3) == 0) {
        mark(out, 0, len, TOK_CODE);
        return !in_fence;
    }
    if (in_fence) {
        mark(out, 0, len, TOK_CODE);
        return 1;
    }
    if (ind <= 3 && ind < len && s[ind] == '#') {
        mark(out, 0, len, TOK_HEADING);
        return 0;
    }
    size_t from = 0;
    if (d->markdown == SYN_MD_WIKI_LIST && ind == 2 && is_name_char(s[2])) {
        size_t j = 2;
        while (j < len && (is_name_char(s[j]) || s[j] == ':'))
            j++;
        mark(out, 2, j, TOK_LINK);
        from = j;
    } else if (ind >= 4) { /* "keys    meaning": colour the first column */
        size_t j = ind;
        while (j < len && !(s[j] == ' ' && j + 1 < len && s[j + 1] == ' '))
            j++;
        mark(out, ind, j, TOK_CODE);
        from = j;
    } else if (ind + 1 < len && (s[ind] == '-' || s[ind] == '*') && s[ind + 1] == ' ') {
        mark(out, ind, ind + 1, TOK_KEYWORD);
        from = ind + 2;
    }
    inline_marks(s, len, from, out);
    return 0;
}
