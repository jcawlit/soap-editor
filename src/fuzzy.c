/* fuzzy.c — score a path against typed letters. See fuzzy.h. */
#include "fuzzy.h"

#include <ctype.h>
#include <string.h>

enum { BASE = 1000, RUN = 16, WORD = 12, IN_NAME = 60, NAME_START = 30, GAP_MAX = 10 };

static int same(char want, char have)
{
    return want == have || (!isupper((unsigned char)want) && tolower((unsigned char)have) == want);
}

static int word_start(const char *s, size_t i)
{
    if (i == 0 || !isalnum((unsigned char)s[i - 1]))
        return 1;
    return isupper((unsigned char)s[i]) && islower((unsigned char)s[i - 1]);
}

/* Match greedily from path[from]: forward to find an end, then backward for
 * the tightest match with that end. */
static int score_from(const char *q, const char *path, size_t from, unsigned char *hits)
{
    size_t n = strlen(path), qn = strlen(q), k = 0, i = from;
    for (; i < n && k < qn; i++)
        k += same(q[k], path[i]);
    if (k < qn)
        return -1;
    if (hits)
        memset(hits, 0, n);
    int score = BASE;
    size_t last = 0; /* the match to the right, +1 */
    while (k > 0 && i-- > from) {
        if (!same(q[k - 1], path[i]))
            continue;
        k--;
        if (hits)
            hits[i] = 1;
        score += word_start(path, i) ? WORD : 0;
        if (last) {
            size_t gap = last - 1 - i - 1;
            score += gap == 0 ? RUN : -(int)(gap < GAP_MAX ? gap : GAP_MAX);
        }
        last = i + 1;
    }
    if (from && last == from + 1)
        score += NAME_START;
    return score;
}

int fuzzy_score(const char *query, const char *path, unsigned char *hits)
{
    char q[256];
    size_t n = 0, len = strlen(path);
    for (; *query && n + 1 < sizeof q; query++)
        if (*query != ' ')
            q[n++] = *query;
    q[n] = '\0';
    if (hits)
        memset(hits, 0, len);
    const char *slash = strrchr(path, '/');
    size_t name = slash ? (size_t)(slash - path) + 1 : 0;
    int score = score_from(q, path, name, hits);
    if (score >= 0)
        score += IN_NAME; /* found in the file's own name */
    else
        score = score_from(q, path, 0, hits);
    return score < 0 ? -1 : score - (int)(len < 200 ? len / 4 : 50); /* short paths first */
}
