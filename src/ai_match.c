/* ai_match.c — literal and regular patterns. See ai_match.h. */
#include "ai_match.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define PATTERN_MAX 500
#define REPEAT_MAX 1000      /* a{20}, and (a{20}b){50}: the product */
#define LINE_SEEN (64u << 10) /* of a longer line only this much is matched */

static int lower(char c) { return tolower((unsigned char)c); }

/* An upper case letter, but not the one of \S or \W? */
static int has_upper(const AiStrBuf *pat, int regex)
{
    for (size_t i = 0; i < pat->len; i++) {
        if (regex && pat->s[i] == '\\')
            i++;
        else if (isupper((unsigned char)pat->s[i]))
            return 1;
    }
    return 0;
}

/* Behind the [...] that starts at i. A ] right at its start is an ordinary
 * character, and so is what stands in [:alpha:]. */
static size_t skip_set(const char *s, size_t i)
{
    i += s[i + 1] == '^' ? 2 : 1;
    if (s[i] == ']')
        i++;
    while (s[i] && s[i] != ']') {
        if (s[i] == '[' && s[i + 1] && strchr(":.=", s[i + 1])) {
            char end[3] = { s[i + 1], ']', '\0' };
            const char *e = strstr(s + i + 2, end);
            i = e ? (size_t)(e - s) + 1 : i;
        }
        i++;
    }
    return i;
}

/* What is wrong with an expression that regcomp() would take, or NULL. */
static const char *too_much(const char *s)
{
    long product = 1;
    for (size_t i = 0; s[i]; i++) {
        if (s[i] == '\\') {
            if (s[++i] >= '1' && s[i] <= '9')
                return "back-references (\\1) are not supported";
            if (!s[i])
                break;
        } else if (s[i] == '[') {
            i = skip_set(s, i);
            if (!s[i])
                break;
        } else if (s[i] == '{' && isdigit((unsigned char)s[i + 1])) {
            char *end;
            long n = strtol(s + i + 1, &end, 10);
            if (*end == ',' && isdigit((unsigned char)end[1]))
                n = strtol(end + 1, NULL, 10);
            if (n > REPEAT_MAX || (product *= n > 0 ? n : 1) > REPEAT_MAX)
                return "the repeats {n} are too large";
        }
    }
    return NULL;
}

int ai_match_init(AiMatch *m, const AiStrBuf *pat, int regex, int fold, AiStrBuf *why)
{
    const char *bad = !pat->len                            ? "the pattern is empty"
                      : memchr(pat->s, '\n', pat->len)     ? "the pattern must be on one line"
                      : pat->len > PATTERN_MAX             ? "the pattern is too long"
                      : regex                              ? too_much(pat->s)
                                                           : NULL;
    *m = (AiMatch){ .pat = pat->s, .len = pat->len };
    if (bad) {
        ai_strbuf_puts(why, bad);
        return -1;
    }
    m->fold = fold < 0 ? !has_upper(pat, regex) : fold;
    if (!regex)
        return 0;
    int rc = regcomp(&m->re, pat->s, REG_EXTENDED | (m->fold ? REG_ICASE : 0));
    if (rc != 0) {
        char text[120];
        regerror(rc, &m->re, text, sizeof text);
        ai_strbuf_printf(why, "not a regular expression (POSIX extended): %s", text);
        return -1;
    }
    m->is_regex = 1;
    return 0;
}

void ai_match_free(AiMatch *m)
{
    if (m->is_regex)
        regfree(&m->re);
    m->is_regex = 0;
    ai_strbuf_free(&m->line);
}

static int literal(const AiMatch *m, const char *s, size_t n, size_t *at)
{
    int first = lower(m->pat[0]);
    for (size_t i = 0; i + m->len <= n; i++) {
        if (!m->fold) {
            const char *p = memchr(s + i, m->pat[0], n - m->len + 1 - i);
            if (!p)
                return 0;
            i = (size_t)(p - s);
            if (memcmp(p, m->pat, m->len) != 0)
                continue;
        } else {
            size_t k = 0;
            if (lower(s[i]) != first)
                continue;
            while (k < m->len && lower(s[i + k]) == lower(m->pat[k]))
                k++;
            if (k < m->len)
                continue;
        }
        *at = i;
        return 1;
    }
    return 0;
}

int ai_match_line(AiMatch *m, const char *s, size_t n, size_t *at)
{
    regmatch_t hit;
    if (!m->is_regex)
        return literal(m, s, n, at);
    ai_strbuf_clear(&m->line);
    ai_strbuf_add(&m->line, s, n > LINE_SEEN ? LINE_SEEN : n);
    if (m->line.oom || regexec(&m->re, ai_strbuf_str(&m->line), 1, &hit, 0) != 0)
        return 0;
    *at = (size_t)hit.rm_so;
    return 1;
}
