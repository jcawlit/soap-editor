/* ai.h — AI mode: one conversation with a model, in the "ai" workspace.
 *
 * ed->ai is NULL until the first :ai. The request runs in the background as
 * a curl process whose pipes are in main.c's poll() set. This file is the
 * session and its states; ai_ui.c has the windows, ai_cmd.c the commands.
 *
 *   IDLE -- send --> STREAMING -- curl is done --> IDLE
 *                        `-- Ctrl+c --> STOPPING -- curl is gone --> IDLE
 */
#ifndef SOAP_AI_H
#define SOAP_AI_H

#include <poll.h>

#include "ai_chat.h"
#include "ai_transport.h"
#include "soap.h"

#define AI_POLL_FDS 3 /* curl's stdin, stdout, stderr */

typedef enum { AI_IDLE, AI_STREAMING, AI_STOPPING } AiState;

typedef struct AiSession {
    AiState state;
    char *root;          /* the project's real path, fixed at creation; owned */
    AiConfig conf;       /* as read for the last message */
    AiChat chat;         /* the truth; the Transcript shows it */
    AiTransport net;
    AiMiddleware mw;     /* zeroed: text passes unchanged */
    Buffer *transcript, *prompt, *log; /* one ref each: they outlive their windows */
    AiStrBuf error;      /* what went wrong in this turn; "" = nothing */
    int cut;             /* the answer reached max_tokens */
    int failed;          /* the last turn did: sending an empty Prompt retries */
    long used;           /* tokens the server counted, 0 = unknown... */
    size_t used_bytes;   /* ...when the conversation had this many bytes */
    unsigned spin;       /* moves with every piece received */
    const char *curl;    /* the program; tests use their own */
} AiSession;

/* ---- ai.c ---- */
int ai_session_start(SoapEditor *ed);  /* make ed->ai if needed; 0, or -1 + message */
void ai_free(SoapEditor *ed);          /* stops a request; before layout_free() */
int ai_send(SoapEditor *ed);           /* the Prompt; 0, or -1 + message */
int ai_interrupt(SoapEditor *ed);      /* Ctrl+c: 1 if there was something to stop */
int ai_clear(SoapEditor *ed);          /* forget the conversation */
/* The request that ai_send() would send now. 0, or -1 + message. */
int ai_next_request(SoapEditor *ed, AiStrBuf *out);
long ai_tokens(const AiSession *ai);   /* about how long the conversation is */

/* The event loop's side (main.c). */
void ai_poll_fill(const SoapEditor *ed, struct pollfd fds[AI_POLL_FDS]);
int ai_timeout(const SoapEditor *ed);  /* ms; -1 = nothing to wait for */
int ai_pump(SoapEditor *ed, const struct pollfd fds[AI_POLL_FDS]); /* 1 = text to draw */
int ai_tick(SoapEditor *ed, long long now); /* 1 = the turn ended: draw */

/* ---- ai_files.c: ~/.config/soap/ai.conf and the project's .soap-ai.conf ---- */
int ai_config_path(char *out, size_t cap);  /* 0 or -1 */
/* Both files into *c. 0, or -1 + a message that says what to do. */
int ai_config_load(SoapEditor *ed, const char *root, AiConfig *c);
/* Write the commented default if there is no file yet. 1 = written, 0 = it
 * was there, -1 + message. */
int ai_config_create(SoapEditor *ed, const char *path);

#endif
