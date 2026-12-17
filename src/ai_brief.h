/* ai_brief.h — the Mission Brief: what the AI is to do, where it may write,
 * which commands check its work, and how much it may spend.
 *
 *   # Mission: Regex in search_grep
 *   write  = src/ai_search.c, tests/        # where edits may go; empty: anywhere
 *   run    = make, make test                # commands that run without asking
 *   budget = 20 steps, 60k tok
 *
 *   ## Steps
 *   [x] 1. Read how find() works
 *   [>] 2. Use regcomp
 *   [ ] 3. Test it
 *
 *   ## Codebase Map
 *   - src/ai_search.c:22  find(): the literal loop
 *
 * It is the text of the Brief window, which the user edits as any text and
 * the model changes with update_brief. Both go through the parser, so what
 * is used is always what can be read there. Pure.
 */
#ifndef SOAP_AI_BRIEF_H
#define SOAP_AI_BRIEF_H

#include "ai_json.h"
#include "ai_strbuf.h"

#define AI_BRIEF_BYTES (64u << 10)  /* of its text */
#define AI_BRIEF_STEPS_MAX 50
#define AI_BRIEF_MAP_MAX 60
#define AI_BRIEF_LIST_MAX 32        /* entries of write, of run */
#define AI_BRIEF_STEPS 25           /* the budget, if the Brief does not say */
#define AI_BRIEF_TOKENS 80000L

/* A step's state is the character between its brackets. */
typedef enum {
    AI_STEP_TODO = ' ', AI_STEP_ACTIVE = '>', AI_STEP_DONE = 'x', AI_STEP_FAILED = '!',
} AiStepState;

typedef struct {
    char state;         /* an AiStepState */
    AiStrBuf text;
} AiStep;

typedef struct {
    AiStrBuf path;      /* relative to the project */
    long line;          /* 0 = none */
    AiStrBuf summary;
} AiMapEntry;

typedef struct AiBrief {
    AiStrBuf title;
    AiStrBuf model;     /* a [model.NAME] of ai.conf; "" = the builder's */
    AiStrBuf base;      /* "HEAD", or "" = with the user's uncommitted changes */
    AiStrBuf write;     /* globs, one a line; "" = anywhere in the project */
    AiStrBuf run;       /* commands, one a line: they match what starts like them */
    long steps_max;     /* requests to the model, from the launch */
    long tokens_max;    /* tokens sent and received, without what the server kept */
    AiStep steps[AI_BRIEF_STEPS_MAX];
    size_t nsteps;
    AiMapEntry map[AI_BRIEF_MAP_MAX];
    size_t nmap;
} AiBrief;

typedef struct {
    int line;           /* 1-based; 0 = about all of it */
    char msg[160];
} AiBriefError;

void ai_brief_init(AiBrief *b);  /* empty, with the default budget */
void ai_brief_free(AiBrief *b);  /* and init again */
/* Read the text. 0, or -1 + err: then b is empty. An empty text is an empty
 * Brief, which has no title. */
int ai_brief_parse(AiBrief *b, const char *text, size_t len, AiBriefError *err);
void ai_brief_text(const AiBrief *b, AiStrBuf *out); /* as the parser reads it */

/* May an edit go to this path (relative to the project)? */
int ai_brief_may_write(const AiBrief *b, const char *rel);
/* Do the words start like one of the run entries? */
int ai_brief_may_run(const AiBrief *b, const char *const *words);
int ai_brief_add_run(AiBrief *b, const char *cmd); /* 0, or -1 + nothing if too many */
/* "src/a.c, tests/" — one of its lists, for a message; "" if empty. */
void ai_brief_list(const AiStrBuf *list, AiStrBuf *out);

/* One line as in the text: ai_brief_set(b, "write", "src/, tests/"), or a
 * step ("[ ] 1. Do it") or map entry ("- src/a.c:3  what") at the end.
 * 0, or -1 + err (line 0). */
int ai_brief_set(AiBrief *b, const char *key, const char *value, AiBriefError *err);
int ai_brief_add(AiBrief *b, const char *line, AiBriefError *err);

/* ---- ai_brief_update.c: the update_brief tool ---- */

/* Apply the tool's arguments (object `obj` of j). Before the launch all can
 * change; after it (`launched`) only the steps' states and new map entries:
 * the scope is the user's. `changed` gets what changed: "title, steps".
 * 0, or -1 + why: then b is as it was. */
int ai_brief_update(AiBrief *b, const AiJson *j, long obj, int launched, AiStrBuf *changed,
                    AiStrBuf *why);

#endif
