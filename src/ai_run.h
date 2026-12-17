/* ai_run.h — the command the AI asked for: one at a time, in the background.
 *
 *   run_cmd --> ai_run_call() --> runs at once: AI_RUNNING
 *                             `-> asks first:   AI_APPROVE -- y, s --> AI_RUNNING
 *                                                          `- n ----> the AI is told
 *
 * The line runs as /bin/sh -c LINE, in the AI's worktree, as a child like
 * curl (ai_proc.h): its own process group, stdin /dev/null, a non-blocking
 * pipe in main.c's poll(), without the API key in its environment. Without
 * a worktree it works on the files on disk, so its result starts with the
 * names of those whose newest text is only in soap.
 */
#ifndef SOAP_AI_RUN_H
#define SOAP_AI_RUN_H

#include "ai_proc.h"
#include "ai_tools.h"
#include "soap.h"

#define AI_RUN_MS (10 * 60 * 1000)     /* then it is stopped */
#define AI_RUN_OUTPUT (8u << 20)       /* bytes kept; of more, the middle goes */
#define AI_APPROVE_PAUSE_MS 400        /* keys typed as the question appears do not count */

#define AI_APPROVE_LABEL " RUN? "       /* the mode's name in the status bar */

typedef struct {
    char *cmd;          /* the line for /bin/sh that waits or runs; owned, NULL = none */
    AiStrBuf shown;     /* the same, as the bar shows it */
    const char *asks;   /* why the user is asked */
    int scopable;       /* ...only because it is not in the mission's run scope */
    AiStrBuf unseen;    /* files with unsaved edits: "src/a.c; src/b.c" */
    size_t nunseen;
    AiProc proc;
    AiStrBuf out;
    size_t dropped;     /* bytes of output that are gone */
    long long started;    /* ms */
    long long deadline; /* ms */
    int late;           /* it was stopped at the deadline */
    /* the question (ai_approve.c) */
    long long since;    /* ms; answers count AI_APPROVE_PAUSE_MS after this */
    int told;           /* said that a command waits */
    int seen;           /* a long one was read to its end */
} AiRun;

/* ---- ai_run.c ---- */
void ai_run_call(SoapEditor *ed, AiToolResult *r); /* a checked command; takes r->cmd */
void ai_run_start(SoapEditor *ed);                 /* the one that waits */
void ai_run_refuse(SoapEditor *ed);                /* the user said no */
/* Add what it runs to the Brief's run entries, so that it does not ask again.
 * 0, or -1: nothing could be added. */
int ai_run_scope(SoapEditor *ed);
void ai_run_interrupt(SoapEditor *ed);             /* stop it; its output so far is the result */
void ai_run_free(AiRun *run);                      /* kills it */
int ai_run_pump(SoapEditor *ed);                   /* its pipe is ready: 1 = there was output */
int ai_run_tick(SoapEditor *ed, long long now);    /* 1 = it is over */

/* ---- ai_approve.c: the question, in the two bottom rows (MODE_AI_APPROVE) ---- */
int ai_approve_tick(SoapEditor *ed, long long now); /* ask when the user can see it; 1 = draw */
void ai_approve_key(SoapEditor *ed, int key);       /* every key in that mode */
void ai_approve_close(SoapEditor *ed);              /* back to NORMAL */
int ai_approve_fits(const SoapEditor *ed);          /* the whole command is in the bar */
void ai_approve_keys(const SoapEditor *ed, char *out, size_t cap); /* the lower row */

#endif
