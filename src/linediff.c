/* linediff.c — compare two texts line by line (Myers' O(ND) algorithm on
 * hashes of the lines). See linediff.h. */
#include "linediff.h"

#include <stdlib.h>
#include <string.h>

#define MAX_EDITS 600 /* more differences than this: mark everything in between */

typedef unsigned long long Hash;

static Hash hash_line(const char *s, size_t len)
{
    Hash h = 14695981039346656037ULL; /* FNV-1a */
    for (size_t i = 0; i < len; i++)
        h = (h ^ (unsigned char)s[i]) * 1099511628211ULL;
    return h;
}

/* The lines of a text the way buffer_load() splits them: a newline at the
 * very end does not start another line. malloc'd, or NULL. */
static Hash *hash_text(const char *s, size_t len, size_t *n)
{
    size_t lines = 1;
    for (size_t i = 0; i + 1 < len; i++)
        lines += s[i] == '\n';
    Hash *h = malloc(lines * sizeof *h);
    *n = 0;
    for (size_t i = 0; h && *n < lines;) {
        const char *nl = i < len ? memchr(s + i, '\n', len - i) : NULL;
        size_t end = nl ? (size_t)(nl - s) : len;
        h[(*n)++] = hash_line(s + i, end - i);
        i = end + 1;
    }
    return h;
}

/* A run where `gone` old lines became `fresh` new ones, at new line `at`. */
static void mark_run(unsigned char *marks, size_t nlines, size_t at, size_t gone, size_t fresh)
{
    for (size_t i = 0; i < fresh; i++)
        marks[at + i] = i < gone ? LINE_CHANGED : LINE_ADDED;
    if (gone && !fresh && nlines) {
        if (at > 0 && marks[at - 1] == LINE_SAME)
            marks[at - 1] = LINE_GONE_BELOW;
        else if (at == 0 && marks[0] == LINE_SAME)
            marks[0] = LINE_GONE_ABOVE;
    }
}

/* Furthest x on diagonal k after d edits, given the row for d - 1; -1 if it
 * cannot be reached. *down: the edit adds a new line (else it drops an old
 * one). Rows hold x for k = -d..d at [k + d]. */
static long reach(const int *prev, int d, long k, long n, long m, int *down)
{
    long w = d - 1;
    long left = k - 1 < -w ? -1 : prev[k - 1 + w], up = k + 1 > w ? -1 : prev[k + 1 + w];
    if (left >= n)
        left = -1;
    if (up - k > m)
        up = -1;
    *down = up > left;
    return *down ? up : left < 0 ? -1 : left + 1;
}

/* From the end back to the start, marking each run of edits. */
static void walk_back(int *const *trace, int d, long n, long m, size_t off, unsigned char *marks,
                      size_t nlines)
{
    long x = n, y = m;
    size_t gone = 0, fresh = 0;
    for (; d > 0; d--) {
        int down;
        long k = x - y, start = reach(trace[d - 1], d, k, n, m, &down);
        if (x > start) { /* equal lines here: the run after them is complete */
            mark_run(marks, nlines, off + (size_t)y, gone, fresh);
            gone = fresh = 0;
        }
        gone += !down;
        fresh += down != 0;
        x = down ? start : start - 1;
        y = start - k - (down ? 1 : 0);
    }
    mark_run(marks, nlines, off + (size_t)y, gone, fresh);
}

/* Shortest edit script from a[0..n) to c[0..m). 0 if done, 1 if there are
 * too many edits, -1 on OOM. */
static int myers(const Hash *a, long n, const Hash *c, long m, size_t off, unsigned char *marks,
                 size_t nlines)
{
    int **trace = calloc(MAX_EDITS + 1, sizeof *trace), rc = 1; /* freed below */
    if (!trace)
        return -1;
    for (int d = 0; d <= MAX_EDITS && rc == 1; d++) {
        int *v = trace[d] = malloc((size_t)(2 * d + 1) * sizeof *v);
        if (!v)
            rc = -1;
        for (long k = -d; v && k <= d; k++) {
            int down;
            long x = (k + d) % 2 ? -1 : d ? reach(trace[d - 1], d, k, n, m, &down) : 0;
            while (x >= 0 && x < n && x - k < m && a[x] == c[x - k])
                x++;
            v[k + d] = (int)x;
            if (x == n && x - k == m) {
                walk_back(trace, d, n, m, off, marks, nlines);
                rc = 0;
                break;
            }
        }
    }
    for (int d = 0; d <= MAX_EDITS; d++)
        free(trace[d]);
    free(trace);
    return rc;
}

int linediff(const char *old, size_t len, const Buffer *b, unsigned char *marks)
{
    size_t n, m = b->nlines, head = 0, tail = 0;
    Hash *a = hash_text(old, len, &n), *c = malloc(m * sizeof *c); /* freed below */
    memset(marks, LINE_SAME, m);
    int rc = a && c ? 0 : -1;
    for (size_t i = 0; rc == 0 && i < m; i++)
        c[i] = hash_line(b->lines[i].s, b->lines[i].len);
    while (rc == 0 && head < n && head < m && a[head] == c[head])
        head++;
    while (rc == 0 && tail < n - head && tail < m - head && a[n - 1 - tail] == c[m - 1 - tail])
        tail++;
    if (rc == 0 && (n - head - tail || m - head - tail)) {
        rc = myers(a + head, (long)(n - head - tail), c + head, (long)(m - head - tail), head,
                   marks, m);
        if (rc == 1) { /* rewritten: no point in matching it up */
            mark_run(marks, m, head, n - head - tail, m - head - tail);
            rc = 0;
        }
    }
    free(a);
    free(c);
    return rc;
}
