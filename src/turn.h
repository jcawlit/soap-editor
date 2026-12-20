/* turn.h — what did the agent change? For any program in a terminal window.
 *
 * A turn belongs to a git repository. When you send something (Enter) to a
 * program in a terminal there, soap takes a baseline: an index file of its own
 * with every file as it is now (`git add -A` with GIT_INDEX_FILE). When the
 * program goes quiet, the files that differ from it are counted, and review.c
 * shows them. Accepting a change puts it into the baseline; rejecting it
 * reverses it in the files. Your own index, stash and commits are not touched.
 *
 * The baseline stays until everything was reviewed, so answering the agent's
 * questions, or not looking for a while, loses nothing. */
#ifndef SOAP_TURN_H
#define SOAP_TURN_H

#include "ai_git.h"
#include "soap.h"
#include "termpane.h"

#define TURNS_MAX 8     /* repositories at once */
#define TURN_UNDO 50

typedef struct {
    AiStrBuf patch;
    int rejected;       /* else accepted */
} TurnStep;

typedef struct {
    char *top;          /* the repository; NULL = this slot is free */
    char base[512];     /* the baseline's index file */
    char view[520];     /* a copy that also knows the new files, for git diff */
    int ready;          /* there is a baseline */
    int clean;          /* nothing left to review: the next message starts anew */
    size_t changed;     /* files that differ, when last counted */
    char who[32];       /* the program */
    char since[8];      /* "14:02" */
    RunnerJob job;      /* taking the baseline, or counting */
    int counting;       /* ...which of them */
    TurnStep undo[TURN_UNDO];
    size_t nundo;
} Turn;

typedef struct Turns {
    Turn t[TURNS_MAX];
} Turns;

/* ---- the terminal's side: called with each event ---- */
void turn_key(SoapEditor *ed, TermPane *tp, int key);        /* before it is sent */
void turn_output(SoapEditor *ed, TermPane *tp, long long now); /* before editor_alert_output() */
int turn_tick(SoapEditor *ed, long long now);                /* 1 = redraw */
int turn_timeout(const SoapEditor *ed, long long now);       /* ms; -1 = never */
void turns_free(SoapEditor *ed);

/* ---- your own saves are not the agent's ---- */
Turn *turn_before_save(SoapEditor *ed, const char *path); /* non-NULL: nobody else changed it... */
void turn_after_save(Turn *t, const char *path);          /* ...so it goes into the baseline */

/* ---- for turn_watch.c ---- */
int turn_job(Turn *t, int counting);          /* start it; 0 or -1 */
int turn_job_done(Turn *t);                   /* it ended; 1 if it was counting */
int turn_busy(const SoapEditor *ed, const Turn *t); /* a program is at work in it */

const char *turn_agent(size_t i);              /* the i-th agent soap knows; NULL: no more */

/* ---- for review.c ---- */
Turn *turn_of(const SoapEditor *ed, const char *top); /* NULL: none */
const char *turn_review_key(const SoapEditor *ed, char *out, size_t cap); /* "Alt+r" */
Turn *turn_here(SoapEditor *ed);              /* the focused window's, else one with changes */
const Turn *turn_waiting(const SoapEditor *ed); /* one with changes, for the top bar; NULL */
int turn_start(SoapEditor *ed, const char *dir, const char *who); /* 0, or -1: no repository */
/* The differences as `git diff` prints them (with a summary first), and the
 * files' names in that order, each with a NUL. 0 or -1 + why. */
int turn_diff(Turn *t, AiStrBuf *text, AiStrBuf *names, AiStrBuf *why);
int turn_file_patch(Turn *t, const char *path, AiStrBuf *out, AiStrBuf *why); /* NULL: all */
/* Accept or reject a patch, taking it over for turn_undo(). 0 or -1 + why. */
int turn_apply(Turn *t, AiStrBuf *patch, int reject, AiStrBuf *why);
int turn_undo(Turn *t, int *rejected, AiStrBuf *why); /* 1, 0 = nothing to undo, -1 */

#endif
