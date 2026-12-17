/* ai_policy.h — which paths of the project the AI may see, and which
 * commands it may run.
 *
 * Every path goes through the same two questions, whichever tool or @mention
 * it comes from: is it written as a path inside the project, and is it
 * blocked? Blocked are files that usually hold secrets (a built-in list),
 * what .gitignore ignores, and what .aiignore lists, where !pattern allows
 * any of them again. ai_fs.c asks with the real path, after links.
 *
 * A command is a list of words for execvp(). There is no shell, and anything
 * that would mean something to one is refused. ai.conf decides about the rest;
 * what it does not list is refused. Pure.
 */
#ifndef SOAP_AI_POLICY_H
#define SOAP_AI_POLICY_H

#include "ai_config.h"
#include "ai_ignore.h"
#include "ai_strbuf.h"

#define AI_PATH_MAX 4096

typedef struct {
    AiIgnore built_in, git, ai;
} AiRules;

typedef struct {
    int blocked;
    const AiIgnoreRule *rule; /* why; NULL with blocked set: it is in .git */
    int secret;               /* not blocked, but only because a ! allows it */
} AiVerdict;

int ai_rules_init(AiRules *r); /* the built-in list; 0 or -1 */
void ai_rules_free(AiRules *r);

/* NULL if the path may be looked up, else what is wrong with how it is
 * written: absolute, with "..", empty, with control characters. */
const char *ai_policy_spelling(const char *path, size_t len);
/* The part of `full` below `root` ("" for root itself), or NULL if it is
 * outside. Both are real paths. "/a/project-2" is not inside "/a/project". */
const char *ai_policy_inside(const char *root, const char *full);

/* One file or folder whose parents are known to be allowed. */
AiVerdict ai_policy_entry(const AiRules *r, const char *path, size_t len, int is_dir);
/* A path with its parents: what is in a blocked folder is blocked. The first
 * `from` bytes (a folder with its slash) are not asked about. */
AiVerdict ai_policy_path(const AiRules *r, const char *path, size_t from, int is_dir);
void ai_policy_why(const AiVerdict *v, AiStrBuf *out); /* "blocked by *.pem (built in)" */

/* ---- commands ---- */

#define AI_CMD_MAX 4096 /* bytes of a command */

/* A command line into words ('..', ".." and \ as usual, nothing else). 0, with
 * *argv for runner_free_args(), or -1 and what is wrong with it. */
int ai_policy_split(const char *cmd, size_t len, char ***argv, const char **why);

typedef struct {
    AiTier tier;
    const char *why; /* for DENY and ASK */
} AiExec;

/* May it run? In PLAN mode only if [exec] plan lists it too. An allowed one
 * still asks if an argument points outside or names an output file. That is
 * a speed bump, not a sandbox. */
AiExec ai_policy_exec(const AiConfig *c, const char *const *argv, int plan);
/* The words with quotes where they need some: no two commands look the same. */
void ai_policy_show(const char *const *argv, AiStrBuf *out);
/* "git status, make" — what can run in this mode; nothing if nothing can. */
void ai_policy_commands(const AiConfig *c, int plan, AiStrBuf *out);

#endif
