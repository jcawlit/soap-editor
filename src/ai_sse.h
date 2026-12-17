/* ai_sse.h — read a streamed chat answer: bytes in, events out.
 *
 * The server sends "server-sent events": lines like `data: {json}`, ended by
 * a blank line. ai_sse_feed() takes the bytes in pieces of any size (down to
 * one at a time) and calls `fn` for what they say. What each event holds
 * says whether it is in OpenAI's format or in Anthropic's. Pure.
 */
#ifndef SOAP_AI_SSE_H
#define SOAP_AI_SSE_H

#include "ai_strbuf.h"

#define AI_SSE_LINE_MAX (1u << 20) /* a longer line or event is an error */
#define AI_SSE_OTHER_MAX 4096      /* kept of an answer that is not events */

typedef enum {
    AI_EV_TEXT,    /* text[0..len): more of the answer */
    AI_EV_FINISH,  /* text: why it ended: "stop", "length", ... */
    AI_EV_USAGE,   /* tokens_in, tokens_cached, tokens_out so far; 0 = not said */
    AI_EV_ERROR,   /* text: what went wrong */
    AI_EV_CALL,    /* a piece of a tool call: index, id, name; text: more arguments */
    AI_EV_THINK,   /* text: more of what the model thinks; index; sig, hidden */
} AiEventType;

typedef struct {
    AiEventType type;
    const char *text;  /* only valid during the call; NUL-terminated */
    size_t len;
    long tokens_in;    /* all of the request... */
    long tokens_cached; /* ...and how much of it the server still had */
    long tokens_out;
    long index;        /* which call of this answer; -1 = not said */
    const char *id, *name; /* AI_EV_CALL; "" = not in this piece */
    const char *sig;   /* AI_EV_THINK: a piece of its signature, or "" */
    int hidden;        /* AI_EV_THINK: the server does not show what it says */
} AiEvent;

typedef void (*AiEventFn)(void *ctx, const AiEvent *ev);

typedef struct {
    AiStrBuf line;     /* the line being received */
    AiStrBuf data;     /* the event's data so far */
    AiStrBuf other;    /* lines that are no event: an error page, as text */
    int has_data;
    int skipping;      /* in a line that is too long */
    int after_cr;      /* a \n now belongs to the \r before it */
    size_t events;     /* how many had data */
} AiSse;

void ai_sse_feed(AiSse *p, const char *s, size_t n, AiEventFn fn, void *ctx);
void ai_sse_end(AiSse *p, AiEventFn fn, void *ctx); /* the stream is over: take the rest */
void ai_sse_free(AiSse *p);

/* What an error body says: its "error"."message" if it is JSON like that,
 * else its start. One line, safe to draw. */
void ai_error_text(const char *body, size_t len, AiStrBuf *out);

#endif
