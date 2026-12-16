/* ai_chat.h — the conversation: a list of blocks, and two views of it.
 *
 * The blocks are the truth. The Transcript window's text and the request
 * sent to the model are both made from them. Pure.
 */
#ifndef SOAP_AI_CHAT_H
#define SOAP_AI_CHAT_H

#include "ai_config.h"
#include "ai_strbuf.h"

typedef enum {
    AI_USER,
    AI_ASSISTANT,
    AI_NOTE,        /* from soap: an error, a limit. Never sent */
    AI_INTERRUPTED, /* Ctrl+c: the next message tells the model */
} AiBlockKind;

typedef struct {
    AiBlockKind kind;
    AiStrBuf text;
    AiStrBuf model; /* AI_ASSISTANT: who answered; "" = not said */
} AiBlock;

typedef struct {
    AiBlock *blocks; /* owned */
    size_t n, cap;
} AiChat;

int ai_chat_add(AiChat *c, AiBlockKind kind, const char *text, size_t len); /* 0 or -1 */
AiBlock *ai_chat_last(const AiChat *c);          /* NULL if there are none */
void ai_chat_truncate(AiChat *c, size_t n);      /* keep the first n blocks */
size_t ai_chat_last_user(const AiChat *c);       /* its number; c->n if none */
void ai_chat_free(AiChat *c);                    /* also: forget everything */

/* A turn starts with a line like "── ai · model ──────", padded to this many
 * columns: what the Transcript has in an 80-column terminal beside a file. */
#define AI_RULE_COLS 30

/* What a block looks like in the Transcript, its end excepted: text streamed
 * into it later just goes after it. */
void ai_chat_block_text(const AiChat *c, size_t i, AiStrBuf *out);
void ai_chat_text(const AiChat *c, AiStrBuf *out); /* all of them */

/* The request: JSON for POST base_url/chat/completions. */
void ai_chat_request(const AiChat *c, const AiConfig *conf, AiStrBuf *out);
const char *ai_chat_system(void);                /* the system message */
size_t ai_chat_bytes(const AiChat *c);           /* of text that is sent */

#endif
