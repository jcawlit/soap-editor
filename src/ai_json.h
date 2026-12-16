/* ai_json.h — the JSON that AI mode needs: write strings, read answers.
 *
 * Reading is strict and makes an array of tokens that point into the text,
 * so the text must outlive the AiJson. Token 0 is the whole value. Lookups
 * take and return token numbers; AI_JSON_NONE (-1) is accepted everywhere
 * and means "not there", so lookups can be nested without checks. Pure.
 */
#ifndef SOAP_AI_JSON_H
#define SOAP_AI_JSON_H

#include "ai_strbuf.h"

/* ---- writing ---- */

/* s as a quoted JSON string. Broken UTF-8 becomes U+FFFD; control
 * characters (DEL and C1 too) are escaped, so the result is safe to draw. */
void ai_json_put_string(AiStrBuf *out, const char *s, size_t n);

/* ---- reading ---- */

#define AI_JSON_DEPTH 32 /* deeper nesting is refused */
#define AI_JSON_NONE (-1L)

typedef enum {
    AI_JSON_OBJECT, AI_JSON_ARRAY, AI_JSON_STRING, AI_JSON_NUMBER, AI_JSON_BOOL, AI_JSON_NULL,
} AiJsonType;

typedef struct {
    AiJsonType type;
    size_t start, end;  /* bytes in the text; a string's without its quotes */
    size_t next;        /* the token after this value and all it holds */
} AiJsonTok;

typedef struct {
    const char *s;      /* borrowed */
    size_t len;
    AiJsonTok *toks;    /* owned; an object holds key, value, key, value ... */
    size_t ntoks, cap;
} AiJson;

int ai_json_parse(AiJson *j, const char *s, size_t len); /* 0, or -1; then free it either way */
void ai_json_free(AiJson *j);
long ai_json_get(const AiJson *j, long obj, const char *key);
long ai_json_at(const AiJson *j, long arr, size_t i);
int ai_json_is(const AiJson *j, long tok, AiJsonType type);
/* Append the decoded string; lone surrogates become U+FFFD. 0, or -1 if the
 * token is not a string. */
int ai_json_string(const AiJson *j, long tok, AiStrBuf *out);
long ai_json_long(const AiJson *j, long tok, long fallback); /* whole numbers >= 0 */

#endif
