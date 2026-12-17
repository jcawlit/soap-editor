/* ai_policy.h — which paths of the project the AI may see, and which
 * commands it may run.
 *
 * Every path goes through the same two questions, whichever tool or @mention
 * it comes from: is it written as a path inside the project, and is it
 * blocked? Blocked are files that usually hold secrets (a built-in list),
 * what .gitignore ignores, and what .aiignore lists, where !pattern allows
 * any of them again. ai_fs.c asks with the real path, after links.
 *
 * A command is a line for /bin/sh, read by ai_shell.h. ai.conf and the
 * Mission Brief say which programs run without asking. Pure.
 */
#ifndef SOAP_AI_POLICY_H
#define SOAP_AI_POLICY_H

#include "ai_config.h"
#include "ai_ignore.h"
#include "ai_shell.h"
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

/* ---- ai_policy_exec.c: commands ---- */

#define AI_CMD_MAX 4096 /* bytes of a command */

struct AiBrief;

typedef struct {
    AiTier tier;
    const char *why; /* for DENY and ASK */
    int scopable;    /* ASK only because a command is not in the mission's run scope */
} AiExec;

/* May the line run? In SCOPE mode (`plan`) it runs in the user's own files:
 * each program must be allowed and listed under [exec] plan, a downstream
 * filter of a pipe must only read, and nothing may be written. Else, in the
 * AI's copy, each program must be allowed by ai.conf or start like one of
 * the Brief's run entries (`brief` may be NULL); a pipe's downstream filters
 * that only read need neither. Whatever the lists say, the network, more
 * privileges, paths outside the project, files that may hold secrets and
 * what sh would expand ask first. That is a speed bump, not a sandbox. */
AiExec ai_policy_exec(const AiConfig *c, const struct AiBrief *brief, const AiShell *sh,
                      int plan);
/* The run entries that would let it run without asking: "make check\n". */
void ai_policy_scope(const AiConfig *c, const struct AiBrief *brief, const AiShell *sh,
                     AiStrBuf *out);
/* ai_policy_filter.c: may this segment read a pipe without being listed? It
 * must only read: head, tail, grep, sed -n with a script that prints ... */
int ai_policy_filter(const char *const *words, int plan);
/* The word that is sed's script or awk's program: /re/p is no path. 0 = none. */
size_t ai_policy_script_at(const char *const *words);
/* Does a word or a redirection's file look like a secret's name (.env, a.pem)? */
int ai_policy_secret_name(const char *word);
/* "/etc", "~/x", "a/../../x", and the same after = : or , as in --file=/etc/x */
int ai_policy_outside(const char *word);
/* The words with quotes where they need some: no two commands look the same. */
void ai_policy_show(const char *const *argv, AiStrBuf *out);
/* "git status, make" — what can run in this mode; nothing if nothing can. */
void ai_policy_commands(const AiConfig *c, int plan, AiStrBuf *out);

#endif
