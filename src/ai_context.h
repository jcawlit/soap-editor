/* ai_context.h — what the user pinned: text that goes with the messages.
 *
 * Each item goes with the next message, and with a later one only if it has
 * changed: what was sent stays as it was, so that the server can keep it.
 * A file is kept by name and read again for each message (ai_mention.c);
 * a selection, a tool's output or a terminal is a copy made when it was
 * pinned. The drawer (gac) lists the items, a row for each. Pure.
 */
#ifndef SOAP_AI_CONTEXT_H
#define SOAP_AI_CONTEXT_H

#include "ai_strbuf.h"

#define AI_PINS_MAX 32
#define AI_PIN_BYTES (64u << 10) /* of one item; the middle of longer ones is cut */

typedef struct {
    int is_file;
    AiStrBuf name;  /* how the Prompt calls it: "@src/main.c", "#selection" */
    AiStrBuf where; /* "src/main.c", "src/main.c:3-9", "*make*" */
    AiStrBuf text;  /* the copy; unused for a file */
    size_t bytes;   /* as last sent */
    unsigned long long sent; /* a hash of what the model has; 0 = nothing yet */
} AiPin;

typedef struct {
    AiPin *pins; /* owned */
    size_t n, cap;
} AiContext;

/* Pin something; what had the same name is replaced. 0, or -1 (full, OOM). */
int ai_context_add(AiContext *c, int is_file, const char *name, const char *where,
                   const char *text, size_t len);
int ai_context_copy(AiContext *to, const AiContext *from); /* 0 or -1 */
const AiPin *ai_context_find(const AiContext *c, const char *name); /* or NULL */
void ai_context_drop(AiContext *c, size_t i);
void ai_context_free(AiContext *c);
size_t ai_context_bytes(const AiContext *c);     /* of what the model does not have yet */
void ai_context_forget(AiContext *c);            /* it has nothing: a new conversation */
/* Is this text of an item news to the model? Then it counts as sent. */
int ai_context_due(AiPin *p, const char *text, size_t len);

/* One item as the model gets it: a title, and the text in a fence that
 * nothing in it can close. ai_context_intro() goes before the first. */
void ai_context_put(AiStrBuf *out, const char *title, const char *text, size_t len);
void ai_context_intro(AiStrBuf *out);

void ai_context_drawer(const AiContext *c, AiStrBuf *out); /* the drawer's text */
size_t ai_context_at(const AiContext *c, size_t row);      /* the item there; c->n if none */

/* ---- mentions in a message ---- */

typedef struct {
    char kind;       /* '@' or '#' */
    const char *s;   /* without it, and without quotes; not NUL-terminated */
    size_t len;
} AiMention;

/* The next one from *at on: @name, @"a name", #selection, at the start of a
 * word. Not in ``` blocks or `code`. Punctuation after it is not part of
 * it. Returns 1 and moves *at behind it, or 0. */
int ai_mention_next(const char *s, size_t len, size_t *at, AiMention *m);

#endif
