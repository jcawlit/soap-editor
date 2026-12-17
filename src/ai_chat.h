/* ai_chat.h — the conversation: a list of blocks, and two views of it.
 *
 * The blocks are the truth. The Transcript window's text (ai_chat_text.c)
 * and the request sent to the model (ai_request.c) are both made from them.
 *
 * One turn can take several steps: the model answers with tool calls, gets
 * their results, and answers again. What belongs to one answer has the same
 * `step`. Pure.
 */
#ifndef SOAP_AI_CHAT_H
#define SOAP_AI_CHAT_H

#include "ai_config.h"
#include "ai_strbuf.h"

#define AI_CALLS_MAX 64           /* tool calls in one answer */
#define AI_ARGS_MAX (1u << 20)    /* bytes of one call's arguments */

typedef enum {
    AI_USER,
    AI_ASSISTANT,
    AI_THINK,       /* what the model thought before it went on */
    AI_CALL,        /* the model uses a tool */
    AI_NOTE,        /* from soap: an error, a limit. Never sent */
    AI_INTERRUPTED, /* Ctrl+c: the next message tells the model */
} AiBlockKind;

typedef struct {
    AiBlockKind kind;
    size_t step;    /* AI_ASSISTANT, AI_THINK, AI_CALL */
    AiStrBuf text;  /* what was said; AI_CALL: the result, as it is sent */
    AiStrBuf model; /* AI_ASSISTANT, AI_THINK, AI_CALL: who; "" = not said */
    /* AI_USER only: */
    AiStrBuf pinned; /* what was pinned, as this message took it along */
    /* AI_THINK only: */
    AiStrBuf sig;   /* the server's proof that it is unchanged; "" = not sent back */
    int hidden;     /* the server only gave `sig`, not what it says */
    unsigned long epoch; /* AiChat.epoch when it came */
    /* AI_CALL; `index`, `brief`, `done` and `folded` also AI_THINK: */
    long index;     /* the server's number for it, -1 = none */
    AiStrBuf id, name, args; /* args: raw JSON, joined from its pieces */
    AiStrBuf title, brief;   /* for the Transcript: "src/a.c:1-80", "80 lines" */
    AiStrBuf intent;         /* and why, in the model's words; may be empty */
    int done;       /* it has its result */
    int folded;     /* the Transcript shows one line, not the result */
} AiBlock;

typedef struct {
    AiBlock *blocks; /* owned */
    size_t n, cap;
    size_t step;     /* what new blocks get */
    size_t from;     /* the first block that is sent: a launch starts anew */
    size_t aged;     /* old results before this block are sent as one line */
    unsigned long long prefix; /* of the last request: ai_chat_prepare() */
    unsigned long epoch; /* goes up when something sent before has changed */
} AiChat;

int ai_chat_add(AiChat *c, AiBlockKind kind, const char *text, size_t len); /* 0 or -1 */
AiBlock *ai_chat_last(const AiChat *c);          /* NULL if there are none */
void ai_chat_truncate(AiChat *c, size_t n);      /* keep the first n blocks */
size_t ai_chat_last_user(const AiChat *c);       /* its number; c->n if none */
size_t ai_chat_step_start(const AiChat *c);      /* the first block of c->step; c->n if none */
void ai_chat_unpin(AiChat *c);                   /* drop what the messages took along */
void ai_chat_free(AiChat *c);                    /* also: forget everything */

/* ---- tool calls ---- */

/* The call of this step that a streamed piece belongs to, added if it is
 * new. Pieces of several calls may come in any order; the index tells them
 * apart, or a new id where a server sends none. NULL = too many, or OOM. */
AiBlock *ai_chat_call(AiChat *c, long index, const char *id, const char *name);
/* The first call of this step without a result, or NULL. */
AiBlock *ai_chat_next_call(const AiChat *c);
/* The answer is complete: give calls that came without an id one. 0 or -1. */
int ai_chat_name_calls(AiChat *c);
/* The turn ends early. Calls without a result get `result` if they arrived
 * completely; half a call, or any with result == NULL, is dropped. So every
 * call that is left has a result, which servers insist on. */
void ai_chat_settle(AiChat *c, const char *result);
int ai_chat_args_ok(const AiBlock *b);           /* a whole JSON object? */
/* The block for a piece of what the model thinks; AI_THINK, or NULL = OOM. */
AiBlock *ai_chat_thought(AiChat *c, long index);
/* It has thought to the end, if the last block is such. 1 if it is now. */
int ai_chat_thought_done(AiChat *c);
int ai_from_model(const AiBlock *b);             /* AI_ASSISTANT, AI_THINK, AI_CALL */

/* ---- ai_age.c: old results ---- */

#define AI_AGED_KEEP 4  /* the newest results are always sent whole... */
#define AI_AGED_BATCH 8 /* ...and older ones too, until this many can age at once */

/* Before a request: decide which results have aged. `prefix` stands for what
 * comes before the conversation (the model, the tools, the system text): a
 * hash of it. */
void ai_chat_prepare(AiChat *c, unsigned long long prefix);
/* /compact: all results the model has answered to age now. How many did. */
size_t ai_chat_compact(AiChat *c);
void ai_chat_result(const AiChat *c, size_t i, AiStrBuf *out); /* call i's, as it is sent */

/* ---- ai_chat_text.c: the Transcript ---- */

/* A turn starts with a line like "── ai · model ──────", padded to this many
 * columns: what the Transcript has in an 80-column terminal beside a file. */
#define AI_RULE_COLS 30

/* What a block looks like in the Transcript, its end excepted: text streamed
 * into it later just goes after it. */
void ai_chat_block_text(const AiChat *c, size_t i, AiStrBuf *out);
void ai_chat_text(const AiChat *c, AiStrBuf *out); /* all of them */
/* The tool call shown at this row of the Transcript, and the row its first
 * line is on; c->n if there is none. */
size_t ai_chat_call_at(const AiChat *c, size_t row, size_t *first);

/* ---- ai_request.c, ai_request_claude.c: the JSON for conf->api ---- */

typedef struct {
    const char *tools;   /* a JSON array, or NULL: no tools */
    int stage;           /* RUN mode: it edits its copy */
    const char *commands; /* what run_cmd may run: "make, git log"; NULL or "": nothing */
} AiExtras;

/* `x` may be NULL: neither. */
void ai_chat_request(const AiChat *c, const AiConfig *conf, const AiExtras *x, AiStrBuf *out);
void ai_chat_system(const AiExtras *x, AiStrBuf *out); /* the system message */
size_t ai_chat_bytes(const AiChat *c);           /* of text that is sent, about */

#define AI_INTERRUPTED_TEXT "[Interrupted by user]"

#endif
