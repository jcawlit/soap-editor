/* search.c — literal search and substitution. See search.h. */
#include "search.h"

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define NPOS SIZE_MAX

/* First match at index >= from. Lines may contain NUL bytes, so no strstr. */
static size_t find_first(const Line *l, size_t from, const char *pat, size_t plen)
{
    for (size_t i = from; plen && i + plen <= l->len; i++)
        if (memcmp(l->s + i, pat, plen) == 0)
            return i;
    return NPOS;
}

/* Last match starting at index < limit. */
static size_t find_last(const Line *l, size_t limit, const char *pat, size_t plen)
{
    size_t best = NPOS;
    for (size_t i = 0; plen && i < limit && i + plen <= l->len; i++)
        if (memcmp(l->s + i, pat, plen) == 0)
            best = i;
    return best;
}

int search_next(const Buffer *b, const char *pattern, Pos from, int forward, Pos *out)
{
    size_t plen = strlen(pattern), n = b->nlines;
    if (plen == 0 || from.row >= n)
        return SEARCH_NOT_FOUND;
    /* Visit every row once, then the starting row again for wrapped hits. */
    for (size_t step = 0; step <= n; step++) {
        size_t row = forward ? (from.row + step) % n : (from.row + n - step % n) % n;
        const Line *l = &b->lines[row];
        size_t col;
        if (forward)
            col = find_first(l, step == 0 ? from.col + 1 : 0, pattern, plen);
        else
            col = find_last(l, step == 0 ? from.col : l->len + 1, pattern, plen);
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

static size_t count_line(const Line *l, const SubSpec *s, size_t plen)
{
    size_t n = 0, at, i = 0;
    while ((at = find_first(l, i, s->pattern, plen)) != NPOS) {
        n++;
        if (!s->global)
            break;
        i = at + plen;
    }
    return n;
}

static int replace_line(Buffer *b, size_t row, const SubSpec *s, size_t plen, size_t n)
{
    const Line *l = &b->lines[row];
    size_t rlen = strlen(s->replacement);
    char *out = malloc(l->len - n * plen + n * rlen + 1);
    if (!out)
        return -1;
    size_t i = 0, o = 0, at;
    for (size_t done = 0; done < n && (at = find_first(l, i, s->pattern, plen)) != NPOS; done++) {
        memcpy(out + o, l->s + i, at - i);
        o += at - i;
        memcpy(out + o, s->replacement, rlen);
        o += rlen;
        i = at + plen;
    }
    memcpy(out + o, l->s + i, l->len - i);
    o += l->len - i;
    int rc = buffer_set_line(b, row, out, o);
    free(out);
    return rc;
}

long search_replace(Buffer *b, size_t first, size_t last, const SubSpec *s)
{
    size_t plen = strlen(s->pattern);
    if (plen == 0 || first >= b->nlines)
        return 0;
    if (last >= b->nlines)
        last = b->nlines - 1;
    long total = 0;
    for (size_t r = first; r <= last; r++)
        total += (long)count_line(&b->lines[r], s, plen);
    if (total == 0)
        return 0;
    if (buffer_snapshot(b) < 0)
        return -1;
    for (size_t r = first; r <= last; r++) {
        size_t n = count_line(&b->lines[r], s, plen);
        if (n && replace_line(b, r, s, plen, n) < 0)
            return -1;
    }
    buffer_clamp(b, 0);
    return total;
}
