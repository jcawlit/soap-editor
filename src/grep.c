/* grep.c — the text search behind :grep and gr. See grep.h. */
#include "grep.h"

#include <stdio.h>
#include <string.h>

#include "ai_ignore.h"
#include "search.h"

#define ROW_MAX 300 /* bytes shown of a very long line */

static int in_word(unsigned char c)
{
    return c >= 0x80 || c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z');
}

/* ---- the query ------------------------------------------------------------------------ */

/* The tables for grep_find(): Horspool's search, with case folded or not. */
static int compile(GrepQuery *q, const char *text, size_t len, int ignore_case)
{
    if (len == 0 || len >= sizeof q->pat)
        return -1;
    memcpy(q->pat, text, len);
    q->pat[len] = '\0';
    q->len = len;
    for (int c = 0; c < 256; c++)
        q->fold[c] = (unsigned char)(ignore_case && c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    memset(q->skip, (int)len, sizeof q->skip);
    for (size_t i = 0; i + 1 < len; i++)
        q->skip[q->fold[(unsigned char)text[i]]] = (unsigned char)(len - 1 - i);
    return 0;
}

static size_t trimmed(const char *s, size_t n)
{
    while (n && s[n - 1] == ' ')
        n--;
    return n;
}

int grep_parse(GrepQuery *q, const char *args)
{
    size_t len = trimmed(args, strlen(args)), sep = len;
    *q = (GrepQuery){ 0 };
    for (size_t i = len; i-- > 1 && sep == len;) /* the last " --" that stands alone */
        if (args[i - 1] == ' ' && strncmp(args + i, "--", 2) == 0 &&
            (i + 2 == len || args[i + 2] == ' '))
            sep = i;
    if (sep < len) {
        const char *files = args + sep + 2;
        files += strspn(files, " ");
        snprintf(q->files, sizeof q->files, "%.*s", (int)(args + len - files), files);
    }
    len = trimmed(args, sep);
    char text[GREP_TEXT_MAX];
    if (len >= sizeof text)
        return -1;
    memcpy(text, args, len);
    text[len] = '\0';
    return compile(q, text, len, search_ignores_case(text));
}

int grep_word(GrepQuery *q, const char *word)
{
    *q = (GrepQuery){ .word = 1 };
    return compile(q, word, strlen(word), 0);
}

int grep_word_at(const Line *l, size_t col, char *out, size_t cap)
{
    size_t a = col, b = col;
    if (col >= l->len || !in_word((unsigned char)l->s[col]))
        return 0;
    while (a > 0 && in_word((unsigned char)l->s[a - 1]))
        a--;
    while (b < l->len && in_word((unsigned char)l->s[b]))
        b++;
    if (b - a >= cap)
        return 0;
    memcpy(out, l->s + a, b - a);
    out[b - a] = '\0';
    return 1;
}

int grep_wants_file(const GrepQuery *q, const char *path)
{
    const char *p = q->files;
    if (!*p)
        return 1;
    while (*p) {
        char one[GREP_TEXT_MAX];
        size_t n = strcspn(p, " ");
        memcpy(one, p, n);
        one[n] = '\0';
        if (n > 1 && one[n - 1] == '/')
            one[n - 1] = '\0'; /* "src/" is the folder src */
        if (ai_glob_path(one, path))
            return 1;
        p += n;
        p += strspn(p, " ");
    }
    return 0;
}

/* ---- finding ---------------------------------------------------------------------------- */

static int matches_at(const GrepQuery *q, const char *s, size_t n, size_t at)
{
    for (size_t k = q->len; k-- > 0;)
        if (q->fold[(unsigned char)s[at + k]] != q->fold[(unsigned char)q->pat[k]])
            return 0;
    return !q->word || ((at == 0 || !in_word((unsigned char)s[at - 1])) &&
                        (at + q->len == n || !in_word((unsigned char)s[at + q->len])));
}

size_t grep_find(const GrepQuery *q, const char *s, size_t n, size_t from)
{
    if (!q->len)
        return GREP_NONE;
    for (size_t i = from; i + q->len <= n;
         i += q->skip[q->fold[(unsigned char)s[i + q->len - 1]]])
        if (matches_at(q, s, n, i))
            return i;
    return GREP_NONE;
}

/* ---- the results list --------------------------------------------------------------------- */

/* The line s[a..b) with a match at `at`; a very long one around the match. */
static void add_row(AiStrBuf *out, const char *s, size_t a, size_t b, size_t at, size_t row)
{
    const char *left = "", *right = "";
    if (b > a && s[b - 1] == '\r')
        b--;
    if (b - a > ROW_MAX && at - a > ROW_MAX / 2) {
        a = at - ROW_MAX / 2;
        while (a < at && utf8_cont(s[a]))
            a++;
        left = "…";
    }
    if (b - a > ROW_MAX) {
        b = a + ROW_MAX;
        while (b > a && utf8_cont(s[b]))
            b--;
        right = "…";
    }
    ai_strbuf_printf(out, "%6zu  %s", row, left);
    ai_strbuf_add(out, s + a, b - a);
    ai_strbuf_printf(out, "%s\n", right);
}

size_t grep_text(const GrepQuery *q, const char *name, const char *s, size_t n, size_t most,
                 AiStrBuf *out)
{
    AiStrBuf rows = { 0 }; /* freed below */
    size_t hits = 0, row = 1, counted = 0, at;
    for (size_t i = 0; hits < most && (at = grep_find(q, s, n, i)) != GREP_NONE; hits++) {
        size_t a = at;
        const char *nl;
        while ((nl = memchr(s + counted, '\n', at - counted))) {
            counted = (size_t)(nl - s) + 1;
            row++;
        }
        while (a > i && s[a - 1] != '\n')
            a--;
        nl = memchr(s + at, '\n', n - at);
        size_t end = nl ? (size_t)(nl - s) : n;
        add_row(&rows, s, a, end, at, row);
        i = end < n ? end + 1 : n; /* a line is listed once */
    }
    if (hits) {
        ai_strbuf_printf(out, "%s  (%zu)\n", name, hits);
        ai_strbuf_add(out, ai_strbuf_str(&rows), rows.len);
        out->oom |= rows.oom;
    }
    ai_strbuf_free(&rows);
    return hits;
}

size_t grep_row(const char *s, size_t n, size_t *line)
{
    size_t i = 0;
    while (i < n && s[i] == ' ')
        i++;
    size_t digits = i;
    for (*line = 0; i < n && s[i] >= '0' && s[i] <= '9'; i++)
        *line = *line * 10 + (size_t)(s[i] - '0');
    /* at least 6 wide, as add_row() makes it, then two blanks */
    if (i == digits || i < 6 || i + 2 > n || s[i] != ' ' || s[i + 1] != ' ')
        return GREP_NONE;
    return i + 2;
}

void grep_mark_row(const GrepQuery *q, const char *s, size_t n, unsigned char *mask)
{
    size_t line, from = grep_row(s, n, &line);
    if (from == GREP_NONE)
        return;
    while ((from = grep_find(q, s, n, from)) != GREP_NONE) {
        memset(mask + from, 1, q->len);
        from += q->len;
    }
}
