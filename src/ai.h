/* ai.h — AI mode: one conversation with a model, in the "ai" workspace.
 *
 * ed->ai is NULL until the first :ai. The request runs in the background as
 * a curl process whose pipes are in main.c's poll() set. This file is the
 * session and its states; ai_ui.c has the windows, ai_cmd.c the commands.
 *
 *   IDLE -- send --> STREAMING -- curl is done --> IDLE
 *                     |  ^  `-- it asked for tools --> TOOLS
 *                     |  `---- all have run ------------'|
 *                     `- Ctrl+c --> STOPPING --> IDLE <--' Ctrl+c
 *
 * A tool that runs a command takes its time: from TOOLS to RUNNING, perhaps
 * through APPROVE (the user is asked), and back (ai_run.h). curl never runs
 * at the same time, so both use the same places in poll().
 *
 * In SCOPE mode the AI only reads, answers, and writes the Mission Brief
 * (ai_brief.h, ai_mission.c), which the user edits and launches. In RUN
 * mode it can also edit files and run commands, in a git worktree of its own
 * (ai_worktree.h), inside the Brief's write and run scope: the user's files
 * change when the user accepts an edit (ai_review.c) or lands them all
 * (ai_work.c). Without git it works on the files themselves, and the edits can
 * be taken back. ai.conf says which commands may run.
 */
#ifndef SOAP_AI_H
#define SOAP_AI_H

#include <poll.h>

#include "ai_brief.h"
#include "ai_chat.h"
#include "ai_context.h"
#include "ai_run.h"
#include "ai_tools.h"
#include "ai_transport.h"
#include "soap.h"

#define AI_AGENTS 6     /* at most, the lead too */
#define AI_POLL_FDS (AI_AGENTS * 3) /* stdin, stdout, stderr of each one's curl or command */
#define AI_STEPS_MAX 50 /* requests in one turn, then it asks the user */

/* SCOPE: the AI reads and writes the Mission Brief. RUN: it carries it out
 * in its worktree. */
typedef enum { AI_SCOPE, AI_RUN } AiMode;
typedef enum {
    AI_IDLE, AI_STREAMING, AI_TOOLS, AI_APPROVE, AI_RUNNING, AI_STOPPING
} AiState;

typedef struct AiSession {
    /* ---- one agent: the focused one. ai_orch.c moves this part, as bytes,
     * between here and bench[]: nothing may point into it. ---- */
    AiState state;
    AiMode mode;
    AiConfig conf;       /* as read for the last message */
    AiChat chat;         /* the truth; the Transcript shows it */
    AiTransport net;
    AiRun run;           /* the command for run_cmd */
    AiBrief brief;       /* the Mission Brief: what runs without asking */
    AiStrBuf steer;      /* what the user sent while the AI worked: the next request takes it */
    AiStrBuf spot_path;  /* the Spotlight: a file, below the project; "" = none yet */
    AiStrBuf spot_intent; /* ...why the AI looked there, in its words */
    size_t spot_line;    /* ...where, from 1 */
    AiStrBuf trail;      /* Explored / Touched: "R path:line", "M path", "T cmd", newest first */
    int launched;        /* the Brief was launched: its budget counts */
    char model_pick[AI_NAME_MAX]; /* /model NAME: this one in every mode; "" = as configured */
    long mission_steps;  /* requests since the launch */
    long mission_tokens; /* tokens since then that the server did not have yet */
    unsigned long long brief_sent; /* a hash of the Brief's text the model has; 0 = none */
    AiWorktree work;     /* where the AI edits; AI_WT_NONE until it does */
    AiChanges changes;   /* what it changed there, when the diff was last drawn */
    size_t hunks;        /* how many places that are, as the diff shows them */
    int review_due;      /* they have changed since */
    unsigned long long drawn; /* a hash of the diff's text */
    AiStrBuf work_note;  /* for the model's next result: what is not in its copy */
    AiStrBuf work_told;  /* the same for the user, when there is a place */
    int staged;          /* there are new ones in this turn */
    Buffer *transcript;  /* one ref: it outlives its windows; so do the others */
    Buffer *log;         /* every tool call with all of its output */
    Buffer *diff;        /* the changes as a diff */
    Buffer *command;     /* one that is too long for the approval bar */
    AiStrBuf allowed;    /* files that hold secrets but .aiignore allows: told */
    AiStrBuf allowed_due; /* ...and still to be told; a line each */
    size_t log_bytes;
    int steps;           /* requests in this turn */
    AiStrBuf error;      /* what went wrong in this turn; "" = nothing */
    int cut;             /* the answer reached max_tokens */
    int failed;          /* the last turn did: sending an empty Prompt retries */
    long in, cached, out; /* tokens of the last request: all it read, what of it
                          * the server still had, and what it wrote; 0 = not said */
    long used;           /* tokens the server counted, 0 = unknown... */
    size_t used_bytes;   /* ...when the conversation had this many bytes */
    unsigned spin;       /* moves with every piece received */
    size_t agent_no;     /* which: 0 is the lead, which has the Brief's window */
    char name[AI_BRIEF_NAME_MAX]; /* of its [agent.NAME] or /spawn; "" = the lead */
    AiAgentRole role;
    AiStrBuf after;      /* agents it waits for, one a line: it is not launched yet */
    int done;            /* it has finished: 1 well, -1 not */

    /* ---- what all agents share ---- */
    char *root;          /* the project's real path, fixed at creation; owned */
    int spot_paused;     /* ...it does not follow the AI: the user looks around */
    Pos spot_at;         /* ...where it put the cursor: elsewhere, the user moved */
    unsigned long long mission_hash; /* of the Mission's text as shown */
    AiMiddleware mw;     /* zeroed: text passes unchanged */
    AiContext pins;      /* sent with the messages; the drawer lists them */
    long long drop_until; /* ms: until then another :ai drop does it */
    size_t saved;        /* worktrees that earlier sessions left here */
    Buffer *prompt;      /* one ref: what the user writes, to the focused agent */
    Buffer *payload;     /* :ai inspect */
    Buffer *brief_buf;   /* *ai:brief*: the Brief's text, the user's to edit */
    Buffer *drawer;      /* the pins */
    Buffer *under;       /* what the drawer's window showed before, or NULL */
    Buffer *spot;        /* *ai:spotlight*: the file the AI works on, as it has it */
    Buffer *mission;     /* *ai:mission*: the Brief at a glance, and where it has been */
    unsigned long brief_edits; /* brief_buf->edits when it and `brief` were the same */
    int brief_due;       /* `brief` changed: its text waits until the user stops typing */
    unsigned withdrawn;  /* how often pins were taken back: ai_pins_withdraw() */
    const char *curl;    /* the program; tests use their own */
    struct AiSession *bench[AI_AGENTS]; /* the agents' parts, but not the one above; owned */
    size_t nagents;      /* 1 = only the lead */
    size_t cur;          /* whose part is above now: in ai_orch.c's loops, any */
    size_t focus;        /* ...and when it is done: the one the user sees */
} AiSession;

/* ---- ai.c: the session, sending, stopping ---- */
int ai_session_start(SoapEditor *ed);  /* make ed->ai if needed; 0, or -1 + message */
void ai_free(SoapEditor *ed);          /* stops a request; before layout_free() */
int ai_send(SoapEditor *ed);           /* the Prompt; 0, or -1 + message */
int ai_interrupt(SoapEditor *ed);      /* Ctrl+c: 1 if there was something to stop */
int ai_clear(SoapEditor *ed);          /* forget the conversation */
int ai_agent_step(SoapEditor *ed);     /* send the conversation as it is; 0, or -1 + message */
/* Add the user's message, with what is pinned and news to the model. 0, or
 * -1 + message: then nothing was added. */
int ai_add_message(SoapEditor *ed, const char *text, size_t len);

/* ---- ai_orch.c: several agents ---- */
typedef struct {
    const char *name;    /* letters, digits, - and _ */
    AiAgentRole role;
    const AiBrief *scope; /* its scope and steps; `after` too */
    const char *model;   /* a [model.NAME]; NULL or "" = as the role says */
} AiAgentSpec;
/* A new agent, not launched: its number from 0, or -1 + message. */
int ai_orch_add(SoapEditor *ed, const AiAgentSpec *spec);
/* Put agent k's part in the session (0 <= k < nagents). Others than
 * ai_poll.c put the focused one back after it. */
void ai_orch_use(SoapEditor *ed, size_t k);
int ai_orch_focus(SoapEditor *ed, size_t k); /* the user sees it: 0, or -1 + message */
const AiSession *ai_agent_part(const AiSession *ai, size_t k); /* its fields, to read */
int ai_orch_find(const AiSession *ai, const char *word, size_t n); /* "#2" or a name: k, or -1 */
void ai_orch_free(SoapEditor *ed);   /* all agents' parts */
size_t ai_command_groups(const SoapEditor *ed, pid_t out[AI_AGENTS]); /* of the commands that run */

/* ---- ai_squad.c: who works ---- */
int ai_squad_spawn(SoapEditor *ed, const char *arg, size_t n); /* /spawn: 0, or -1 + message */
int ai_squad_go(SoapEditor *ed);  /* Go with [agent.NAME] sections: 0, or -1 + message */
int ai_squad_tick(SoapEditor *ed); /* those with after = start when those are done; 1 = draw */
/* ---- ai_squad_cmd.c: the Prompt's words for them; 0, or -1 + message ---- */
int ai_squad_land(SoapEditor *ed, const char *arg, size_t n); /* /land #N, /land all */
int ai_squad_drop(SoapEditor *ed, const char *arg, size_t n); /* /drop #N */
int ai_squad_term(SoapEditor *ed, const char *arg, size_t n); /* /term [#N] */
int ai_squad_all(SoapEditor *ed, const char *note, size_t n); /* @all NOTE */

/* ---- ai_steer.c: what the user says while the AI works ---- */
int ai_steer_busy(AiState s);          /* would a send now be queued? */
/* Queue it, say so in the Transcript, empty the Prompt: 0, or -1 + message. */
int ai_steer_queue(SoapEditor *ed, const char *text, size_t len);
int ai_steer_take(SoapEditor *ed);     /* the queue becomes a message: 0, or -1 + message */
void ai_steer_return(SoapEditor *ed);  /* the turn is over: the queue goes back to the Prompt */

/* ---- ai_slash.c: /commands in the Prompt ---- */
/* Is text a /command? Then it was done: *rc is 0, or -1 + message. */
int ai_slash(SoapEditor *ed, const char *text, size_t len, int *rc);

/* ---- ai_launch.c: from SCOPE to RUN ---- */
int ai_go(SoapEditor *ed);             /* launch the Brief, anew; 0, or -1 + message */
/* The first message of a mission: `text`, with the Brief, in this mode. The
 * model starts anew. 0, or -1 + message: nothing has changed. */
int ai_launch(SoapEditor *ed, const char *text, size_t len, AiMode mode);
/* /run TASK: launch at once, with the Brief as it is. 0, or -1 + message. */
int ai_quick_run(SoapEditor *ed, const char *task, size_t len);
int ai_brief_ready(const AiSession *ai); /* has it something to launch? */
/* Is the launched mission's budget spent? Then 1 + message. */
int ai_budget_spent(SoapEditor *ed);
void ai_budget_count(AiSession *ai);   /* a request is over: count what it cost */
/* The model for the mode: the builder's in RUN, or the Brief's. 0, or -1 + message. */
int ai_pick_model(SoapEditor *ed);
/* The request that ai_send() would send now. 0, or -1 + message. */
int ai_next_request(SoapEditor *ed, AiStrBuf *out);
size_t ai_sent_bytes(const AiSession *ai); /* all that goes with a request */
long ai_tokens(const AiSession *ai);   /* the same, in tokens, about */

/* ---- ai_agent.c: what comes back, and the loop of steps ---- */
void ai_agent_event(void *ctx, const AiEvent *ev); /* a piece of the answer; ctx: ed */
void ai_agent_step_done(SoapEditor *ed); /* curl is gone */
void ai_agent_tool(SoapEditor *ed);    /* run the next call, or send the results */
void ai_agent_result(SoapEditor *ed, AiBlock *b, const AiToolResult *r); /* a call is done */
void ai_add_note(SoapEditor *ed, AiBlockKind kind, const char *text);
/* Files that usually hold secrets were read because .aiignore allows it, a
 * line each: the user is told once about each, when there is a place. */
void ai_allowed_secrets(SoapEditor *ed, const AiStrBuf *paths);
void ai_tell_secrets(SoapEditor *ed);

/* ---- ai_review.c: the diff window, and what the user decides in it ---- */
void ai_review_refresh(SoapEditor *ed); /* look what the AI changed, and draw it */
void ai_review_edited(SoapEditor *ed);  /* a tool or a command did: look again soon... */
void ai_review_flush(SoapEditor *ed);   /* ...now, if so */
int ai_review_show(SoapEditor *ed);     /* :ai diff; 0, or -1 + message */
/* The usual action of a key was meant for the diff: 1 if it did something else. */
int ai_review_action(SoapEditor *ed, void (*fn)(SoapEditor *ed));

/* ---- ai_work.c: where the AI works ---- */
int ai_work_begin(SoapEditor *ed, AiStrBuf *why); /* a tool needs it; 0, or -1 + why */
void ai_work_tell(SoapEditor *ed);      /* tell the user that it was opened */
void ai_work_renew(SoapEditor *ed);     /* a new message: without edits, start afresh then */
void ai_work_end(SoapEditor *ed);       /* soap closes: a worktree with edits stays on disk */
int ai_work_unsaved(SoapEditor *ed, const char *path); /* has the user's file? 1 + message */
int ai_land(SoapEditor *ed);            /* :ai land; 0, or -1 + message */
int ai_drop(SoapEditor *ed, int force); /* :ai drop, which asks first */
void ai_work_find_saved(SoapEditor *ed); /* counts them in ai->saved */
int ai_resume(SoapEditor *ed);          /* :ai resume */
int ai_cleanup(SoapEditor *ed, int force); /* :ai cleanup */

/* ---- ai_mention.c: open files and pins ---- */
AiToolEnv ai_tool_env(SoapEditor *ed);
/* A Buffer's text as :w would write it, but "" for one empty line. */
void ai_buffer_text(const Buffer *b, AiStrBuf *out);
/* Pin every @mention in a message. *before gets the pins as they were: give
 * it to ai_unpin(), or free it. -1 + message = one failed, nothing pinned. */
int ai_pin_mentions(SoapEditor *ed, const char *text, size_t len, AiContext *before);
void ai_unpin(SoapEditor *ed, AiContext *before);
/* The selected text (malloc'd) and its place, or NULL if there is none. */
char *ai_selection(SoapEditor *ed, size_t *len, char *where, size_t cap);
int ai_pin_selection(SoapEditor *ed, const char *text, size_t len, const char *where);
/* Take all pinned material out of the conversation, as one item must not be
 * sent again. The next message brings what is still pinned. */
void ai_pins_withdraw(AiSession *ai);
/* Add to `out` what the model does not have yet, or not as it is now, of the
 * pins and the Plan; files are read now. 0, or -1 + message. */
int ai_context_text(SoapEditor *ed, AiStrBuf *out);

/* ---- ai_poll.c: the event loop's side (main.c) ---- */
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
