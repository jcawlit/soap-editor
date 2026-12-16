/* ai_json.c — JSON strings out, JSON values in. See ai_json.h. */
#include "ai_json.h"

#include <stdlib.h>
#include <string.h>

/* ---- writing --------------------------------------------------------------------- */

void ai_json_put_string(AiStrBuf *out, const char *s, size_t n)
{
    ai_strbuf_add(out, "\"", 1);
    for (size_t i = 0; i < n;) {
        unsigned long cp = 0;
        size_t len = ai_utf8_decode(s + i, n - i, &cp);
        if (!len)
            ai_strbuf_puts(out, AI_UTF8_BAD);
        else if (cp == '"' || cp == '\\')
            ai_strbuf_printf(out, "\\%c", (int)cp);
        else if (cp == '\n')
            ai_strbuf_add(out, "\\n", 2);
        else if (cp == '\t')
            ai_strbuf_add(out, "\\t", 2);
        else if (cp == '\r')
            ai_strbuf_add(out, "\\r", 2);
        else if (cp < 32 || (cp >= 127 && cp < 160))
            ai_strbuf_printf(out, "\\u%04lx", cp);
        else
            ai_strbuf_add(out, s + i, len);
        i += len ? len : 1;
    }
    ai_strbuf_add(out, "\"", 1);
}

/* ---- reading --------------------------------------------------------------------- */

typedef struct {
    AiJson *j;
    size_t i; /* the next byte */
} Parser;

static int peek(const Parser *p)
{
    return p->i < p->j->len ? (unsigned char)p->j->s[p->i] : -1;
}

static void skip_space(Parser *p)
{
    while (peek(p) == ' ' || peek(p) == '\t' || peek(p) == '\n' || peek(p) == '\r')
        p->i++;
}

static int take(Parser *p, int c)
{
    if (peek(p) != c)
        return 0;
    p->i++;
    return 1;
}

/* Add a token that starts here; its number, or -1 when out of memory. */
static long push(Parser *p, AiJsonType type)
{
    AiJson *j = p->j;
    if (j->ntoks == j->cap) {
        size_t cap = j->cap ? j->cap * 2 : 32;
        AiJsonTok *t = realloc(j->toks, cap * sizeof *t);
        if (!t)
            return -1;
        j->toks = t;
        j->cap = cap;
    }
    j->toks[j->ntoks] = (AiJsonTok){ .type = type, .start = p->i };
    return (long)j->ntoks++;
}

static int finish(Parser *p, long t, size_t end)
{
    p->j->toks[t].end = end;
    p->j->toks[t].next = p->j->ntoks;
    return 0;
}

static int hex_digit(int c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* The value of the 4 hex digits at s, or -1. */
static long hex4(const char *s, size_t n)
{
    long v = 0;
    if (n < 4)
        return -1;
    for (int i = 0; i < 4; i++) {
        int d = hex_digit((unsigned char)s[i]);
        if (d < 0)
            return -1;
        v = v * 16 + d;
    }
    return v;
}

static int parse_string(Parser *p)
{
    if (!take(p, '"'))
        return -1;
    long t = push(p, AI_JSON_STRING);
    if (t < 0)
        return -1;
    for (int c; (c = peek(p)) != '"'; p->i++) {
        if (c < 32) /* a control character, or (-1) the end */
            return -1;
        if (c != '\\')
            continue;
        p->i++;
        c = peek(p);
        if (c < 0 || !strchr("\"\\/bfnrtu", c) || c == 0)
            return -1;
        if (c == 'u') {
            if (hex4(p->j->s + p->i + 1, p->j->len - p->i - 1) < 0)
                return -1;
            p->i += 4;
        }
    }
    finish(p, t, p->i);
    p->i++; /* the closing quote */
    return 0;
}

static int digits(Parser *p)
{
    size_t from = p->i;
    while (peek(p) >= '0' && peek(p) <= '9')
        p->i++;
    return p->i > from ? 0 : -1;
}

static int parse_number(Parser *p)
{
    long t = push(p, AI_JSON_NUMBER);
    if (t < 0)
        return -1;
    take(p, '-');
    if (!take(p, '0') && digits(p) < 0)
        return -1;
    if (take(p, '.') && digits(p) < 0)
        return -1;
    if (take(p, 'e') || take(p, 'E')) {
        if (!take(p, '+'))
            take(p, '-');
        if (digits(p) < 0)
            return -1;
    }
    return finish(p, t, p->i);
}

static int parse_word(Parser *p, const char *word, AiJsonType type)
{
    size_t n = strlen(word);
    if (p->j->len - p->i < n || memcmp(p->j->s + p->i, word, n) != 0)
        return -1;
    long t = push(p, type);
    if (t < 0)
        return -1;
    p->i += n;
    return finish(p, t, p->i);
}

static int parse_value(Parser *p, int depth);

/* { "key": value, ... } or [ value, ... ] */
static int parse_group(Parser *p, int depth, int object)
{
    int close = object ? '}' : ']';
    long t = push(p, object ? AI_JSON_OBJECT : AI_JSON_ARRAY);
    if (t < 0 || depth >= AI_JSON_DEPTH)
        return -1;
    p->i++; /* the opening bracket */
    skip_space(p);
    if (take(p, close))
        return finish(p, t, p->i);
    for (;;) {
        skip_space(p);
        if (object) {
            if (parse_string(p) < 0)
                return -1;
            skip_space(p);
            if (!take(p, ':'))
                return -1;
        }
        if (parse_value(p, depth + 1) < 0)
            return -1;
        skip_space(p);
        if (take(p, close))
            return finish(p, t, p->i);
        if (!take(p, ','))
            return -1;
    }
}

static int parse_value(Parser *p, int depth)
{
    skip_space(p);
    switch (peek(p)) {
    case '{': return parse_group(p, depth, 1);
    case '[': return parse_group(p, depth, 0);
    case '"': return parse_string(p);
    case 't': return parse_word(p, "true", AI_JSON_BOOL);
    case 'f': return parse_word(p, "false", AI_JSON_BOOL);
    case 'n': return parse_word(p, "null", AI_JSON_NULL);
    default:  return parse_number(p);
    }
}

int ai_json_parse(AiJson *j, const char *s, size_t len)
{
    *j = (AiJson){ .s = s, .len = len };
    Parser p = { .j = j };
    if (parse_value(&p, 0) < 0)
        return -1;
    skip_space(&p);
    return p.i == len ? 0 : -1;
}

void ai_json_free(AiJson *j)
{
    free(j->toks);
    *j = (AiJson){ 0 };
}

/* ---- lookups --------------------------------------------------------------------- */

int ai_json_is(const AiJson *j, long tok, AiJsonType type)
{
    return tok >= 0 && (size_t)tok < j->ntoks && j->toks[tok].type == type;
}

long ai_json_get(const AiJson *j, long obj, const char *key)
{
    size_t n = strlen(key);
    if (!ai_json_is(j, obj, AI_JSON_OBJECT))
        return AI_JSON_NONE;
    for (size_t k = (size_t)obj + 1; k < j->toks[obj].next; k = j->toks[k + 1].next) {
        const AiJsonTok *t = &j->toks[k];
        if (t->end - t->start == n && memcmp(j->s + t->start, key, n) == 0)
            return (long)k + 1;
    }
    return AI_JSON_NONE;
}

long ai_json_at(const AiJson *j, long arr, size_t i)
{
    if (!ai_json_is(j, arr, AI_JSON_ARRAY))
        return AI_JSON_NONE;
    for (size_t k = (size_t)arr + 1; k < j->toks[arr].next; k = j->toks[k].next)
        if (i-- == 0)
            return (long)k;
    return AI_JSON_NONE;
}

/* The character of the \u escape whose digits start at s[*i]; *i moves past
 * it, and past a second one that completes a surrogate pair. */
static unsigned long escaped_char(const char *s, size_t end, size_t *i)
{
    unsigned long hi = (unsigned long)hex4(s + *i, end - *i);
    *i += 4;
    if (hi < 0xD800 || hi > 0xDFFF)
        return hi;
    if (hi < 0xDC00 && end - *i >= 6 && s[*i] == '\\' && s[*i + 1] == 'u') {
        unsigned long lo = (unsigned long)hex4(s + *i + 2, 4);
        if (lo >= 0xDC00 && lo <= 0xDFFF) {
            *i += 6;
            return 0x10000 + ((hi - 0xD800) << 10) + (lo - 0xDC00);
        }
    }
    return 0xFFFD; /* half a pair */
}

int ai_json_string(const AiJson *j, long tok, AiStrBuf *out)
{
    static const char from[] = "bfnrt", to[] = "\b\f\n\r\t";
    if (!ai_json_is(j, tok, AI_JSON_STRING))
        return -1;
    size_t i = j->toks[tok].start, end = j->toks[tok].end;
    while (i < end) {
        size_t run = i;
        while (run < end && j->s[run] != '\\')
            run++;
        ai_strbuf_add(out, j->s + i, run - i);
        if ((i = run) >= end)
            break;
        char c = j->s[i + 1]; /* the parser checked that it is there */
        i += 2;
        const char *p = strchr(from, c);
        if (c == 'u')
            ai_strbuf_add_utf8(out, escaped_char(j->s, end, &i));
        else
            ai_strbuf_add(out, p ? &to[p - from] : &c, 1);
    }
    return 0;
}

long ai_json_long(const AiJson *j, long tok, long fallback)
{
    if (!ai_json_is(j, tok, AI_JSON_NUMBER))
        return fallback;
    long v = 0;
    for (size_t i = j->toks[tok].start; i < j->toks[tok].end; i++) {
        if (j->s[i] < '0' || j->s[i] > '9' || v > 100000000000000)
            return fallback;
        v = v * 10 + (j->s[i] - '0');
    }
    return v;
}
