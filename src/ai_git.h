/* ai_git.h — run one git command for the AI's worktree and wait for it.
 *
 * No shell, no prompts, stdout and stderr apart. Unlike runner_capture() it
 * can feed stdin and use another index file, so that the user's own index is
 * never touched. Nothing here knows the editor.
 */
#ifndef SOAP_AI_GIT_H
#define SOAP_AI_GIT_H

#include "ai_strbuf.h"

#define AI_GIT_MS 120000 /* then it is stopped */

typedef struct {
    const char *cwd;
    const char *index;     /* instead of the repository's index; NULL = that one */
    const AiStrBuf *input; /* for stdin; NULL = none */
} AiGit;

/* git with args[] (NULL-terminated). Its exit status, or -1 if it did not run
 * to its end. stdout is added to `out`; unless it was 0, `why` gets what git
 * says. Both may be NULL. */
int ai_git(const AiGit *g, const char *const *args, AiStrBuf *out, AiStrBuf *why);
/* The same for a few words: ai_git_line(&g, out, why, "rev-parse", "HEAD", NULL).
 * `out` is without the line break at its end. */
int ai_git_line(const AiGit *g, AiStrBuf *out, AiStrBuf *why, const char *arg, ...);

#endif
