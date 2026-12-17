/* ai_strbuf.h — a growing byte buffer for AI mode: JSON, streams, messages.
 *
 * A zeroed AiStrBuf is empty. The text is always NUL-terminated once
 * something was added (it may also hold NUL bytes: trust `len`). A failed
 * allocation sets `oom` and every later append is a no-op, so callers check
 * once, at the end. Pure.
 */
#ifndef SOAP_AI_STRBUF_H
#define SOAP_AI_STRBUF_H

#include <stddef.h>

#if defined(__GNUC__)
#define AI_PRINTF(a, b) __attribute__((format(printf, a, b)))
#else
#define AI_PRINTF(a, b)
#endif

typedef struct {
    char *s;          /* owned; NULL until something is added */
    size_t len, cap;
    int oom;
} AiStrBuf;

int ai_strbuf_reserve(AiStrBuf *b, size_t extra); /* room for `extra` more; 0 or -1 */
void ai_strbuf_add(AiStrBuf *b, const char *s, size_t n);
void ai_strbuf_puts(AiStrBuf *b, const char *s);
void ai_strbuf_printf(AiStrBuf *b, const char *fmt, ...) AI_PRINTF(2, 3);
/* Text from a model or a server, made safe to draw: control characters (C0
 * but \n and \t, DEL, C1) and broken UTF-8 become U+FFFD; \r is dropped. */
void ai_strbuf_add_clean(AiStrBuf *b, const char *s, size_t n);
/* The same on one line: runs of blanks and line breaks become one space, and
 * what is over `most` characters becomes "…". */
void ai_strbuf_add_line(AiStrBuf *b, const char *s, size_t n, size_t most);
/* s, or if it is longer than `most` its start and its end, about half each,
 * with "[... N bytes cut ...]" between. Cuts at line ends where there are
 * some nearby, never inside a character. The same input gives the same. */
void ai_truncate(const char *s, size_t len, size_t most, AiStrBuf *out);
/* Is s[0..n) one of the lines in b? */
int ai_strbuf_has_line(const AiStrBuf *b, const char *s, size_t n);
const char *ai_strbuf_str(const AiStrBuf *b);     /* never NULL */
void ai_strbuf_clear(AiStrBuf *b);                /* empty it, keep the memory */
void ai_strbuf_free(AiStrBuf *b);
void ai_strbuf_wipe(AiStrBuf *b);                 /* overwrite, then free: for secrets */

/* The bytes of the valid UTF-8 character at s[0..n), its code point in *cp;
 * 0 if there is none (broken, overlong, a surrogate). */
size_t ai_utf8_decode(const char *s, size_t n, unsigned long *cp);
void ai_strbuf_add_utf8(AiStrBuf *b, unsigned long cp);

/* FNV-1a, to tell whether a text is still the same: h is AI_HASH_START, or
 * the hash of what came before s. Never 0. */
#define AI_HASH_START 14695981039346656037ULL
unsigned long long ai_hash(unsigned long long h, const char *s, size_t n);

#define AI_UTF8_BAD "\xEF\xBF\xBD" /* U+FFFD, the replacement character */

#endif
