/* git.h — understand what git prints: `git status` and diffs.
 *
 * Pure: text in, answers out. Running git is editor_git.c's job. Paths in a
 * GitStatus are relative to the top of the repository, as git gives them.
 */
#ifndef SOAP_GIT_H
#define SOAP_GIT_H

#include <stddef.h>

#include "buffer.h"

/* A file's state, or the strongest one inside a folder (later = stronger). */
typedef enum {
    GIT_CLEAN,
    GIT_IGNORED,
    GIT_STAGED,     /* everything in it is ready to commit */
    GIT_UNTRACKED,
    GIT_MODIFIED,   /* has changes that are not staged */
    GIT_CONFLICT,
} GitMark;

/* One changed path. x / y are git's two letters: x = staged, y = not staged
 * ('.' = nothing), e.g. "M." staged, ".M" modified, "??" untracked. */
typedef struct {
    const char *path;   /* points into GitStatus.text; "dir/" for a new folder */
    const char *orig;   /* renamed from, or NULL */
    char x, y;
    int conflict;
} GitEntry;

typedef struct {
    GitEntry *items;    /* sorted by path */
    size_t n, cap;
} GitList;

typedef struct {
    char *text;         /* git's output, owned; the entries point into it */
    char branch[96];    /* "main", or "(a1b2c3d)" when detached */
    int ahead, behind;  /* commits, compared with the upstream branch */
    int unborn;         /* no commit yet */
    GitList changes, ignored;
} GitStatus;

/* Parse `git status --porcelain=v2 --branch -z --ignored`. Takes ownership of
 * `text` (malloc'd), even on failure. 0, or -1 when out of memory. */
int git_parse_status(GitStatus *s, char *text, size_t len);
void git_status_free(GitStatus *s);

GitMark git_entry_mark(const GitEntry *e);
GitMark git_mark(const GitStatus *s, const char *path, int is_dir);

/* Which file and line does row `row` of a diff show? 1 if found: `path` is
 * the new name in the diff and *line (1-based) counts in the new file. */
int git_diff_target(const Buffer *diff, size_t row, char *path, size_t cap, size_t *line);

#endif
