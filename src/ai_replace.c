/* ai_replace.c — exact, unique replacement. See ai_replace.h. */
#include "ai_replace.h"

#include <stdlib.h>
#include <string.h>

/* Knuth-Morris-Pratt: a plain search takes time n * plen on texts like
 * "aaaa...", and these come from a model. */
size_t ai_count_matches(const char *s, size_t n, const char *pat, size_t plen, size_t *first)
{
    size_t count = 0, k = 0;
    if (!plen || plen > n)
        return 0;
    size_t *back = malloc(plen * sizeof *back); /* freed below */
    if (!back)
        return (size_t)-1;
    back[0] = 0; /* [i]: how much of pat's start ends pat[0..i] */
    for (size_t i = 1; i < plen; i++) {
        while (k && pat[i] != pat[k])
            k = back[k - 1];
        k += pat[i] == pat[k];
        back[i] = k;
    }
    k = 0;
    for (size_t i = 0; i < n; i++) {
        while (k && (k == plen || s[i] != pat[k]))
            k = back[k - 1];
        k += s[i] == pat[k];
        if (k == plen && count++ == 0)
            *first = i + 1 - plen;
    }
    free(back);
    return count;
}

size_t ai_replace(AiStrBuf *text, const AiStrBuf *old, const AiStrBuf *fresh, AiStrBuf *why)
{
    const char *s = ai_strbuf_str(text);
    size_t at = 0, line = 1;
    size_t n = ai_count_matches(s, text->len, ai_strbuf_str(old), old->len, &at);
    if (!old->len) {
        ai_strbuf_puts(why, "old_str is empty: it must be the text to replace (write_file makes a "
                            "new file)");
    } else if (n == (size_t)-1) {
        ai_strbuf_puts(why, "out of memory");
    } else if (n == 0) {
        ai_strbuf_puts(why, "old_str is not in the file: read it again and copy the text exactly, "
                            "with its blanks");
        if (memchr(s, '\r', text->len) && !memchr(ai_strbuf_str(old), '\r', old->len))
            ai_strbuf_puts(why, " (its lines end with \\r\\n)");
    } else if (n > 1) {
        ai_strbuf_printf(why, "old_str is in the file %zu times: add lines around it until it is "
                              "there once", n);
    } else if (old->len == fresh->len && memcmp(old->s, fresh->s, old->len) == 0) {
        ai_strbuf_puts(why, "old_str and new_str are the same");
    }
    if (why->len)
        return 0;
    AiStrBuf out = { 0 }; /* text takes it */
    ai_strbuf_add(&out, s, at);
    ai_strbuf_add(&out, ai_strbuf_str(fresh), fresh->len);
    ai_strbuf_add(&out, s + at + old->len, text->len - at - old->len);
    if (out.oom) {
        ai_strbuf_free(&out);
        ai_strbuf_puts(why, "out of memory");
        return 0;
    }
    for (size_t i = 0; i < at; i++)
        line += s[i] == '\n';
    ai_strbuf_free(text);
    *text = out;
    return line;
}
