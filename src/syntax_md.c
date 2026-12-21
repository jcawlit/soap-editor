/* syntax_md.c — Markdown colouring for .md files and the :wiki tab. Pure.
 *
 *   # Heading                 TOK_HEADING (the whole line)
 *   ``` or ~~~ blocks         TOK_CODE, or the colours of the language named
 *                             after the fence (```python)
 *   **bold** *italic*         TOK_BOLD, TOK_ITALIC; ~~struck~~ TOK_COMMENT
 *   `code`                    TOK_CODE
 *   :wiki page, [text](url)   TOK_LINK, so links look like links
 *   - item, 1. item           the marker is TOK_KEYWORD; [ ] and [x] too
 *   > quote                   TOK_QUOTE
 *   | a | b |                 the first row is TOK_BOLD, bars TOK_COMMENT
 *       indented 4+           code, unless it belongs to a list. In the wiki
 *                             only the first column (up to a double space):
 *                             key tables read as "keys  meaning"
 *
 * In the wiki's page list / search results (SYN_MD_WIKI_LIST) the leading
 * "name" or "name:LINE" of a line indented by two spaces is a link too.
 *
 * The AI Transcript (SYN_MD_CHAT) is Markdown whose "── you ──" and
 * "── ai · model ──" lines are headings. They also end a ``` block that an
 * interrupted answer left open.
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

/* A bare https://... at i: returns its length, or 0. */
static size_t url_at(const char *s, size_t len, size_t i)
{
    size_t n = len - i >= 8 && memcmp(s + i, "https://", 8) == 0   ? 8
               : len - i >= 7 && memcmp(s + i, "http://", 7) == 0 ? 7 : 0;
    if (!n)
        return 0;
    while (i + n < len && !strchr(" \t)>\"'`|", s[i + n]))
        n++;
    return n;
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

/* ---- line state -------------------------------------------------------------------
 * One byte per line: 0 = text, IN_LIST, IN_TABLE, or a fence: the language
 * inside it and that language's own state (a comment that goes on). */

enum { TEXT = 0, FENCE = 1, IN_LIST = 2, IN_TABLE = 3, TILDE = 1024 };

static int fence_state(int tilde, long lang, int inner)
{
    return (tilde ? TILDE : 0) | (lang < 0 ? FENCE : (int)(lang + 1) * 8 + (inner & 7));
}

static int is_fence(int state)
{
    int s = state & ~TILDE;
    return s == FENCE || s >= 8;
}

/* ``` or ~~~ at s[ind..]: how many, 0 if it is no fence. */
static size_t fence_run(const char *s, size_t len, size_t ind)
{
    size_t n = 0;
    while (ind + n < len && (s[ind] == '`' || s[ind] == '~') && s[ind + n] == s[ind])
        n++;
    return n >= 3 ? n : 0;
}

/* A line inside a block; returns the state after it. */
static int in_fence(const char *s, size_t len, int state, unsigned char *out)
{
    size_t ind = indent_of(s, len), n = fence_run(s, len, ind);
    int tilde = (state & TILDE) != 0, body = state & ~TILDE;
    if (n && (s[ind] == '~') == tilde && indent_of(s + ind + n, len - ind - n) == len - ind - n) {
        mark(out, 0, len, TOK_COMMENT);
        return ind ? IN_LIST : TEXT; /* an indented block belongs to a list item */
    }
    const SyntaxDef *d = body >= 8 ? syntax_at((size_t)(body / 8 - 1)) : NULL;
    if (!d) {
        mark(out, 0, len, TOK_CODE);
        return state;
    }
    return fence_state(tilde, body / 8 - 1, syntax_tokenize_line(d, s, len, body & 7, out));
}

/* ---- inside a line ------------------------------------------------------------------ */

#define EMPHASIS_MAX 2000 /* bytes searched for the closing marker */

static size_t run_length(const char *s, size_t len, size_t i)
{
    size_t n = 1;
    while (i + n < len && s[i + n] == s[i])
        n++;
    return n;
}

/* Text between * _ or ~ markers of length n at i: where the closing run
 * starts, or 0. "snake_case" and "2 * 3" are not emphasis. */
static size_t emphasis_end(const char *s, size_t len, size_t i, size_t n)
{
    char c = s[i];
    if (i + n >= len || s[i + n] == ' ' || (c == '~' && n != 2) || n > 3)
        return 0;
    if (c == '_' && i && isalnum((unsigned char)s[i - 1]))
        return 0;
    size_t stop = len - i > EMPHASIS_MAX ? i + EMPHASIS_MAX : len;
    for (size_t j = i + n; j < stop; j++) {
        if (s[j] == '`') { /* markers inside `code` do not count */
            const char *end = memchr(s + j + 1, '`', stop - j - 1);
            if (end)
                j = (size_t)(end - s);
            continue;
        }
        if (s[j] != c)
            continue;
        size_t m = run_length(s, stop, j);
        if (m == n && s[j - 1] != ' ' &&
            (c != '_' || j + m >= len || !isalnum((unsigned char)s[j + m])))
            return j;
        j += m - 1;
    }
    return 0;
}

/* Code spans, links and emphasis over s[from..len). */
static void inline_marks(const char *s, size_t len, size_t from, unsigned char *out, int depth)
{
    if (!out)
        return;
    for (size_t i = from; i < len;) {
        size_t n = wiki_link_at(s, len, i);
        if (n || (n = md_link_at(s, len, i)) || (n = url_at(s, len, i))) {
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
        } else if (s[i] == '\\') {
            i += 2; /* an escaped marker is text */
        } else if (s[i] == '*' || s[i] == '_' || s[i] == '~') {
            n = run_length(s, len, i);
            size_t end = emphasis_end(s, len, i, n);
            if (end) {
                mark(out, i, end + n, s[i] == '~' ? TOK_COMMENT : n == 1 ? TOK_ITALIC : TOK_BOLD);
                if (depth < 4)
                    inline_marks(s, end, i + n, out, depth + 1);
            }
            i = end ? end + n : i + n;
        } else {
            i++;
        }
    }
}

/* ---- whole lines ----------------------------------------------------------------------- */

static int is_heading(const char *s, size_t len, size_t ind)
{
    size_t n = 0;
    while (ind + n < len && s[ind + n] == '#')
        n++;
    return ind <= 3 && n >= 1 && n <= 6 && (ind + n == len || s[ind + n] == ' ');
}

/* "---", "***", "* * *": a line across the page. */
static int is_rule(const char *s, size_t len, size_t ind)
{
    size_t n = 0;
    for (size_t i = ind; i < len; i++) {
        if (s[i] != ' ' && (s[i] != s[ind] || !strchr("-*_", s[i])))
            return 0;
        n += s[i] != ' ';
    }
    return n >= 3;
}

/* "- ", "* ", "+ ", "12. " or "3) " at `ind`: the marker's length, or 0. */
static size_t list_marker(const char *s, size_t len, size_t ind)
{
    size_t i = ind;
    while (i < len && i - ind < 9 && isdigit((unsigned char)s[i]))
        i++;
    if (i > ind)
        i = i < len && (s[i] == '.' || s[i] == ')') ? i + 1 : 0;
    else if (i < len && strchr("-*+", s[i]))
        i++;
    return i > ind && (i == len || s[i] == ' ') ? i - ind : 0;
}

/* After a list marker: "[ ] " or "[x] ". Returns where the text starts. */
static size_t checkbox(const char *s, size_t len, size_t i, unsigned char *out)
{
    if (i + 4 > len || s[i] != ' ' || s[i + 1] != '[' || s[i + 3] != ']' ||
        !strchr(" xX", s[i + 2]) || (i + 4 < len && s[i + 4] != ' '))
        return i;
    mark(out, i + 1, i + 4, s[i + 2] == ' ' ? TOK_KEYWORD : TOK_ADD);
    return i + 4;
}

static int table_row(const char *s, size_t len, int state, unsigned char *out)
{
    size_t plain = 0;
    for (size_t i = 0; i < len; i++)
        plain += strchr("|-: ", s[i]) == NULL;
    if (!plain) { /* |---|:-:| */
        mark(out, 0, len, TOK_COMMENT);
        return IN_TABLE;
    }
    if (state != IN_TABLE)
        mark(out, 0, len, TOK_BOLD);
    inline_marks(s, len, 0, out, 0);
    for (size_t i = 0; out && i < len; i++)
        if (s[i] == '|' && out[i] != TOK_CODE && (i == 0 || s[i - 1] != '\\'))
            out[i] = TOK_COMMENT;
    return IN_TABLE;
}

/* The line ai_chat_text.c puts before each turn. */
static int is_turn(const char *s, size_t len)
{
    static const char *const starts[] = { "── you ", "── ai " };
    for (size_t i = 0; i < 2; i++)
        if (len >= strlen(starts[i]) && memcmp(s, starts[i], strlen(starts[i])) == 0)
            return 1;
    return 0;
}

int syntax_md_line(const SyntaxDef *d, const char *s, size_t len, int state,
                   unsigned char *out)
{
    if (d->rules == SYN_MD_CHAT && is_turn(s, len)) {
        mark(out, 0, len, TOK_HEADING);
        return TEXT;
    }
    if (is_fence(state))
        return in_fence(s, len, state, out);
    size_t ind = indent_of(s, len), n;
    mark(out, 0, len, TOK_NORMAL);
    if (ind == len) /* a blank line does not end a list */
        return state == IN_LIST ? IN_LIST : TEXT;
    if ((n = fence_run(s, len, ind)) && (s[ind] == '~' || !memchr(s + ind + n, '`', len - ind - n))) {
        mark(out, 0, len, TOK_COMMENT);
        size_t at = ind + n + indent_of(s + ind + n, len - ind - n);
        return fence_state(s[ind] == '~', syntax_fence_language(s + at, len - at), 0);
    }
    if (is_heading(s, len, ind)) {
        mark(out, 0, len, TOK_HEADING);
        return TEXT;
    }
    if (s[ind] == '|')
        return table_row(s, len, state, out);
    if (is_rule(s, len, ind)) {
        mark(out, 0, len, TOK_COMMENT);
        return TEXT;
    }
    size_t from = ind;
    int wiki = d->rules == SYN_MD_WIKI || d->rules == SYN_MD_WIKI_LIST, next = ind >= 2 && state == IN_LIST ? IN_LIST : TEXT;
    if (d->rules == SYN_MD_WIKI_LIST && ind == 2 && is_name_char(s[2])) {
        while (from < len && (is_name_char(s[from]) || s[from] == ':'))
            from++;
        mark(out, 2, from, TOK_LINK);
    } else if ((n = list_marker(s, len, ind)) && (ind < 4 || state == IN_LIST) &&
               !(wiki && ind >= 4 && ind + n + 1 < len && s[ind + n + 1] == ' ')) {
        mark(out, ind, ind + n, TOK_KEYWORD);
        from = checkbox(s, len, ind + n, out);
        next = IN_LIST;
    } else if (ind >= 4 && wiki) { /* "keys    meaning": colour the first column */
        while (from < len && !(s[from] == ' ' && from + 1 < len && s[from + 1] == ' '))
            from++;
        mark(out, ind, from, TOK_CODE);
    } else if (ind >= 4 && state != IN_LIST) {
        mark(out, 0, len, TOK_CODE);
        return TEXT;
    } else if (s[ind] == '>') {
        mark(out, ind, len, TOK_QUOTE);
    }
    inline_marks(s, len, from, out, 0);
    return next;
}
