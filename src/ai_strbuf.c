/* ai_strbuf.c — a growing byte buffer, and UTF-8 checks. See ai_strbuf.h. */
#include "ai_strbuf.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int ai_strbuf_reserve(AiStrBuf *b, size_t extra)
{
    if (b->oom)
        return -1;
    if (extra < b->cap - b->len) /* strictly: the NUL needs a byte */
        return 0;
    size_t cap = b->cap ? b->cap : 256;
    while (cap <= SIZE_MAX / 2 && cap - b->len <= extra)
        cap *= 2;
    char *p = cap - b->len > extra ? realloc(b->s, cap) : NULL;
    if (!p) {
        b->oom = 1;
        return -1;
    }
    b->s = p;
    b->cap = cap;
    b->s[b->len] = '\0';
    return 0;
}

void ai_strbuf_add(AiStrBuf *b, const char *s, size_t n)
{
    if (ai_strbuf_reserve(b, n) < 0)
        return;
    if (n)
        memcpy(b->s + b->len, s, n);
    b->len += n;
    b->s[b->len] = '\0';
}

void ai_strbuf_puts(AiStrBuf *b, const char *s) { ai_strbuf_add(b, s, strlen(s)); }

void ai_strbuf_printf(AiStrBuf *b, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0 || ai_strbuf_reserve(b, (size_t)n) < 0)
        return;
    va_start(ap, fmt);
    vsnprintf(b->s + b->len, b->cap - b->len, fmt, ap);
    va_end(ap);
    b->len += (size_t)n;
}

int ai_strbuf_has_line(const AiStrBuf *lines, const char *s, size_t len)
{
    for (size_t i = 0; i < lines->len;) {
        const char *nl = memchr(lines->s + i, '\n', lines->len - i);
        size_t n = nl ? (size_t)(nl - lines->s) - i : lines->len - i;
        if (n == len && memcmp(lines->s + i, s, n) == 0)
            return 1;
        i += n + 1;
    }
    return 0;
}

const char *ai_strbuf_str(const AiStrBuf *b) { return b->s ? b->s : ""; }

void ai_strbuf_clear(AiStrBuf *b)
{
    b->len = 0;
    b->oom = 0;
    if (b->s)
        b->s[0] = '\0';
}

void ai_strbuf_free(AiStrBuf *b)
{
    free(b->s);
    *b = (AiStrBuf){ 0 };
}

void ai_strbuf_wipe(AiStrBuf *b)
{
    volatile char *p = b->s; /* volatile: the compiler must not skip it */
    for (size_t i = 0; i < b->cap; i++)
        p[i] = 0;
    ai_strbuf_free(b);
}

/* ---- UTF-8 ---------------------------------------------------------------------- */

size_t ai_utf8_decode(const char *s, size_t n, unsigned long *cp)
{
    static const unsigned long least[] = { 0, 0, 0x80, 0x800, 0x10000 };
    if (n == 0)
        return 0;
    unsigned char c = (unsigned char)s[0];
    size_t len = c < 0x80 ? 1 : c >= 0xF0 && c < 0xF8 ? 4 : c >= 0xE0 && c < 0xF0 ? 3
                 : c >= 0xC0 && c < 0xE0 ? 2 : 0;
    if (len == 0 || len > n)
        return 0;
    unsigned long v = len == 1 ? c : c & (0x7Fu >> len);
    for (size_t i = 1; i < len; i++) {
        if (((unsigned char)s[i] & 0xC0) != 0x80)
            return 0;
        v = v << 6 | ((unsigned char)s[i] & 0x3F);
    }
    if (v < least[len] || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF))
        return 0;
    *cp = v;
    return len;
}

void ai_strbuf_add_utf8(AiStrBuf *b, unsigned long cp)
{
    char out[4];
    size_t n = cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
    static const unsigned char lead[] = { 0, 0, 0xC0, 0xE0, 0xF0 };
    for (size_t i = n; i-- > 1; cp >>= 6)
        out[i] = (char)(0x80 | (cp & 0x3F));
    out[0] = (char)(lead[n] | cp);
    ai_strbuf_add(b, out, n);
}

void ai_strbuf_add_clean(AiStrBuf *b, const char *s, size_t n)
{
    for (size_t i = 0; i < n;) {
        unsigned long cp = 0;
        size_t len = ai_utf8_decode(s + i, n - i, &cp);
        int control = (cp < 32 && cp != '\n' && cp != '\t') || (cp >= 127 && cp < 160);
        if (len && cp == '\r')
            ; /* CR LF becomes LF */
        else if (!len || control)
            ai_strbuf_puts(b, AI_UTF8_BAD);
        else
            ai_strbuf_add(b, s + i, len);
        i += len ? len : 1;
    }
}

void ai_strbuf_add_line(AiStrBuf *b, const char *s, size_t n, size_t most)
{
    AiStrBuf clean = { 0 }; /* freed below */
    ai_strbuf_add_clean(&clean, s, n < most * 8 ? n : most * 8);
    size_t shown = 0;
    int space = 1;
    for (size_t i = 0; i < clean.len;) {
        unsigned long cp;
        size_t len = ai_utf8_decode(clean.s + i, clean.len - i, &cp);
        int blank = cp == ' ' || cp == '\n' || cp == '\t';
        if (shown == most) {
            ai_strbuf_puts(b, "…");
            break;
        }
        if (!blank || !space) {
            ai_strbuf_add(b, blank ? " " : clean.s + i, blank ? 1 : len);
            shown++;
        }
        space = blank;
        i += len;
    }
    b->oom |= clean.oom;
    ai_strbuf_free(&clean);
}

#define NEARBY 1024 /* how far a cut moves to fall on a line end */

void ai_truncate(const char *s, size_t len, size_t most, AiStrBuf *out)
{
    if (len <= most) {
        ai_strbuf_add(out, s, len);
        return;
    }
    size_t head = most / 2, tail = len - (most - most / 2), i;
    for (i = head; i > 0 && head - i < NEARBY && s[i - 1] != '\n'; i--)
        ;
    int line = i > 0 && s[i - 1] == '\n';
    head = line ? i : head;
    while (!line && head > 0 && ((unsigned char)s[head] & 0xC0) == 0x80)
        head--;
    for (i = tail; i < len && i - tail < NEARBY && s[i - 1] != '\n'; i++)
        ;
    tail = i < len && s[i - 1] == '\n' ? i : tail;
    while (tail < len && ((unsigned char)s[tail] & 0xC0) == 0x80)
        tail++;
    ai_strbuf_add(out, s, head);
    ai_strbuf_printf(out, "%s[... %zu bytes cut ...]\n", line ? "" : "\n", tail - head);
    ai_strbuf_add(out, s + tail, len - tail);
}

unsigned long long ai_hash(unsigned long long h, const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++)
        h = (h ^ (unsigned char)s[i]) * 1099511628211ULL;
    return h ? h : 1;
}
