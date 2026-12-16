/* search.c — literal search and substitution. See search.h. */
#include "search.h"

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define NPOS SIZE_MAX

int search_ignores_case(const char *pattern)
{
    for (; *pattern; pattern++)
        if (isupper((unsigned char)*pattern))
            return 0;
    return 1;
}

static int same(const char *a, const char *b, size_t n, int fold)
{
    if (!fold)
        return memcmp(a, b, n) == 0;
    for (size_t i = 0; i < n; i++)
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return 0;
    return 1;
}

/* First match at index >= from. Lines may contain NUL bytes, so no strstr. */
static size_t find_first(const Line *l, size_t from, const char *pat, size_t plen, int fold)
{
    for (size_t i = from; plen && i + plen <= l->len; i++)
        if (same(l->s + i, pat, plen, fold))
            return i;
    return NPOS;
}

/* Last match starting at index < limit. */
static size_t find_last(const Line *l, size_t limit, const char *pat, size_t plen, int fold)
{
    size_t best = NPOS;
    for (size_t i = 0; plen && i < limit && i + plen <= l->len; i++)
        if (same(l->s + i, pat, plen, fold))
            best = i;
    return best;
}

int search_mark_line(const Line *l, const char *pattern, unsigned char *mask)
{
    size_t plen = strlen(pattern), at, i = 0;
    int n = 0, fold = search_ignores_case(pattern);
    memset(mask, 0, l->len);
    while ((at = find_first(l, i, pattern, plen, fold)) != NPOS) {
        memset(mask + at, 1, plen);
        i = at + plen;
        n++;
    }
    return n;
}

int search_next(const Buffer *b, const char *pattern, Pos from, int forward, Pos *out)
{
    size_t plen = strlen(pattern), n = b->nlines;
    int fold = search_ignores_case(pattern);
    if (plen == 0 || from.row >= n)
        return SEARCH_NOT_FOUND;
    /* Visit every row once, then the starting row again for wrapped hits. */
    for (size_t step = 0; step <= n; step++) {
        size_t row = forward ? (from.row + step) % n : (from.row + n - step % n) % n;
        const Line *l = &b->lines[row];
        size_t col;
        if (forward)
            col = find_first(l, step == 0 ? from.col + 1 : 0, pattern, plen, fold);
        else
            col = find_last(l, step == 0 ? from.col : l->len + 1, pattern, plen, fold);
        if (col == NPOS)
            continue;
        *out = (Pos){ row, col };
        int wrapped = step == n || (forward ? from.row + step >= n : step > from.row);
        return wrapped ? SEARCH_WRAPPED : SEARCH_FOUND;
    }
    return SEARCH_NOT_FOUND;
}

/* Copy one delimited part into dst, handling "\<delim>" and "\\".
 * Returns a pointer to the delimiter (or NUL) that ended it, NULL if too long. */
static const char *read_part(const char *p, char delim, char *dst, size_t cap)
{
    size_t n = 0;
    while (*p && *p != delim) {
        char c = *p++;
        if (c == '\\' && (*p == delim || *p == '\\'))
            c = *p++;
        if (n + 1 >= cap)
            return NULL;
        dst[n++] = c;
    }
    dst[n] = '\0';
    return p;
}

int search_parse_sub(const char *spec, SubSpec *out)
{
    memset(out, 0, sizeof *out);
    char delim = spec[0];
    if (!delim || delim == ' ' || delim == '\\' || isalnum((unsigned char)delim))
        return -1;
    const char *p = read_part(spec + 1, delim, out->pattern, sizeof out->pattern);
    if (!p || !out->pattern[0])
        return -1;
    if (*p == delim) {
        p = read_part(p + 1, delim, out->replacement, sizeof out->replacement);
        if (!p)
            return -1;
        if (*p == delim)
            p++;
    }
    for (; *p; p++) {
        if (*p == 'g')
            out->global = 1;
        else if (*p != ' ')
            return -1;
    }
    return 0;
}

/* Matches wholly inside l->s[lo..hi), which the flags allow replacing. */
static size_t count_line(const Line *l, size_t lo, size_t hi, const SubSpec *s, size_t plen)
{
    size_t n = 0, at, i = lo;
    while ((at = find_first(l, i, s->pattern, plen, 0)) != NPOS && at + plen <= hi) {
        n++;
        if (!s->global)
            break;
        i = at + plen;
    }
    return n;
}

static int replace_line(Buffer *b, size_t row, size_t lo, const SubSpec *s, size_t plen, size_t n)
{
    const Line *l = &b->lines[row];
    size_t rlen = strlen(s->replacement);
    char *out = malloc(l->len - n * plen + n * rlen + 1);
    if (!out)
        return -1;
    size_t i = 0, o = 0, from = lo, at;
    for (size_t done = 0;
         done < n && (at = find_first(l, from, s->pattern, plen, 0)) != NPOS; done++) {
        memcpy(out + o, l->s + i, at - i);
        o += at - i;
        memcpy(out + o, s->replacement, rlen);
        o += rlen;
        i = from = at + plen;
    }
    memcpy(out + o, l->s + i, l->len - i);
    o += l->len - i;
    int rc = buffer_set_line(b, row, out, o);
    free(out);
    return rc;
}

long search_replace_range(Buffer *b, Pos from, Pos to, const SubSpec *s)
{
    size_t plen = strlen(s->pattern);
    if (plen == 0 || from.row >= b->nlines)
        return 0;
    if (to.row >= b->nlines)
        to = (Pos){ b->nlines - 1, SIZE_MAX };
    long total = 0;
    for (int pass = 0; pass < 2; pass++) { /* count first: no undo step for nothing */
        for (size_t r = from.row; r <= to.row; r++) {
            const Line *l = &b->lines[r];
            size_t lo = r == from.row ? from.col : 0, hi = r == to.row ? to.col : l->len;
            size_t n = count_line(l, lo, hi < l->len ? hi : l->len, s, plen);
            if (pass == 0)
                total += (long)n;
            else if (n && replace_line(b, r, lo, s, plen, n) < 0)
                return -1;
        }
        if (total == 0)
            return 0;
        if (pass == 0 && buffer_snapshot(b) < 0)
            return -1;
    }
    buffer_clamp(b, 0);
    return total;
}

long search_replace(Buffer *b, size_t first, size_t last, const SubSpec *s)
{
    return search_replace_range(b, (Pos){ first, 0 }, (Pos){ last, SIZE_MAX }, s);
}
