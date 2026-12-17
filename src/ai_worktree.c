/* ai_worktree.c — make and remove the AI's worktree. See ai_worktree.h. */
#define _XOPEN_SOURCE 700 /* realpath() is an XSI part of POSIX.1-2008 */

#include "ai_worktree.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "ai_git.h"
#include "ai_policy.h"

#define AGENT "builder" /* more than one will come */
#define MISSING_MAX 10  /* names in `missing` */

/* ---- what git says ----------------------------------------------------------------------- */

int ai_worktree_top(const char *root, AiStrBuf *top)
{
    AiGit g = { .cwd = root };
    AiStrBuf out = { 0 }; /* freed below */
    char *real = NULL;    /* freed below */
    if (ai_git_line(&g, &out, NULL, "rev-parse", "--show-toplevel", NULL) == 0 && out.len &&
        ai_git_line(&g, NULL, NULL, "rev-parse", "--verify", "--quiet", "HEAD^{commit}", NULL) == 0)
        real = realpath(out.s, NULL);
    int inside = real && ai_policy_inside(real, root) != NULL;
    if (inside)
        ai_strbuf_puts(top, real);
    free(real);
    ai_strbuf_free(&out);
    return inside && !top->oom;
}

/* w->base: HEAD, or a commit of what the user has not committed. */
static int find_base(AiWorktree *w, AiStrBuf *why)
{
    AiGit g = { .cwd = w->top };
    AiStrBuf status = { 0 }; /* freed below */
    int rc = ai_git_line(&g, &status, why, "status", "--porcelain", "--untracked-files=no", NULL);
    if (rc == 0 && status.len)
        rc = ai_git_line(&g, &w->base, why, "stash", "create", NULL);
    w->dirty = w->base.len > 0;
    if (rc == 0 && !w->base.len)
        rc = ai_git_line(&g, &w->base, why, "rev-parse", "HEAD", NULL);
    ai_strbuf_free(&status);
    return rc == 0 && !w->base.oom ? 0 : -1;
}

/* Files git does not know are not in the base. The AI should hear of them. */
static void find_missing(AiWorktree *w)
{
    AiGit g = { .cwd = w->top };
    AiStrBuf list = { 0 }; /* freed below */
    size_t n = 0;
    ai_git_line(&g, &list, NULL, "ls-files", "--others", "--exclude-standard", "--directory",
                "--no-empty-directory", "-z", NULL);
    for (size_t i = 0; i < list.len; i += strlen(list.s + i) + 1)
        if (n++ < MISSING_MAX) {
            ai_strbuf_puts(&w->missing, n > 1 ? ", " : "");
            ai_strbuf_add_line(&w->missing, list.s + i, strlen(list.s + i), 120);
        }
    if (n > MISSING_MAX)
        ai_strbuf_printf(&w->missing, " and %zu more", n - MISSING_MAX);
    ai_strbuf_free(&list);
}

/* ---- links -------------------------------------------------------------------------------------- */

/* [worktree] link = node_modules: what git ignores is not in a checkout, but
 * a build may need it. Never a reason to fail. */
static void link_folder(const AiWorktree *w, const char *name)
{
    char from[AI_PATH_MAX], to[AI_PATH_MAX];
    struct stat st;
    AiGit g = { .cwd = w->top };
    if (ai_policy_spelling(name, strlen(name)) ||
        (size_t)snprintf(from, sizeof from, "%s/%s", w->top, name) >= sizeof from ||
        (size_t)snprintf(to, sizeof to, "%s/%s", w->path, name) >= sizeof to ||
        stat(from, &st) < 0 || !S_ISDIR(st.st_mode) || lstat(to, &st) == 0 ||
        ai_git_line(&g, NULL, NULL, "check-ignore", "-q", "--", name, NULL) != 0)
        return;
    for (char *c = to + strlen(w->path) + 1; (c = strchr(c, '/')); c++) {
        *c = '\0';
        int rc = mkdir(to, 0777);
        *c = '/';
        if (rc < 0 && errno != EEXIST)
            return;
    }
    if (symlink(from, to) < 0)
        return; /* the build will say what it misses */
}

/* ---- open ----------------------------------------------------------------------------------------- */

static char *copy(const AiStrBuf *s) { return s->oom ? NULL : strdup(ai_strbuf_str(s)); }

int ai_worktree_set_root(AiWorktree *w, const char *root)
{
    const char *below = ai_policy_inside(w->top, root);
    AiStrBuf s = { 0 }; /* freed below */
    ai_strbuf_printf(&s, "%s%s%s", w->path, below && *below ? "/" : "", below ? below : "");
    free(w->root);
    w->root = copy(&s);
    ai_strbuf_free(&s);
    struct stat st; /* a folder that git does not know: the AI can still work there */
    if (w->root && lstat(w->root, &st) < 0)
        mkdir(w->root, 0777);
    return w->root ? 0 : -1;
}

/* Where it goes: <folder>/<time>-<pid>-<n>-builder. */
static int name_it(AiWorktree *w, AiStrBuf *why)
{
    static unsigned count; /* two in one second */
    AiStrBuf s = { 0 };    /* freed below */
    if (ai_worktree_folder(w->top, &s, why) < 0) {
        ai_strbuf_free(&s);
        return -1;
    }
    w->created = (long long)time(NULL);
    ai_strbuf_printf(&s, "/%llx-%lx-%x-" AGENT, (unsigned long long)w->created,
                     (unsigned long)getpid(), count++);
    w->path = copy(&s);
    ai_strbuf_puts(&s, ".ini");
    w->manifest = copy(&s);
    ai_strbuf_free(&s);
    if (w->path && w->manifest)
        return 0;
    ai_strbuf_puts(why, "out of memory");
    return -1;
}

static int open_snapshot(AiWorktree *w, const char *root, AiStrBuf *why)
{
    w->kind = AI_WT_SNAPSHOT;
    w->top = strdup(root);
    w->path = strdup(root);
    w->root = strdup(root);
    if (w->top && w->path && w->root)
        return 0;
    ai_worktree_free(w);
    ai_strbuf_puts(why, "out of memory");
    return -1;
}

int ai_worktree_open(AiWorktree *w, const char *root, const char *title,
                     char (*links)[64], size_t nlinks, AiStrBuf *why)
{
    AiStrBuf top = { 0 }; /* freed below */
    *w = (AiWorktree){ .lock = -1 };
    int is_git = ai_worktree_top(root, &top);
    w->top = is_git ? copy(&top) : NULL;
    ai_strbuf_free(&top);
    if (!is_git)
        return open_snapshot(w, root, why);
    ai_strbuf_add_line(&w->title, title, strlen(title), 80);
    AiGit g = { .cwd = w->top };
    /* the manifest first: whatever happens then, the worktree can be found */
    int rc = w->top && find_base(w, why) == 0 && name_it(w, why) == 0 ? ai_manifest_write(w, why)
                                                                     : -1;
    if (rc == 0 && ai_git_line(&g, NULL, why, "worktree", "add", "--detach", "--quiet", w->path,
                               ai_strbuf_str(&w->base), NULL) != 0)
        rc = -1;
    if (rc == 0 && ai_worktree_set_root(w, root) < 0)
        rc = -1;
    if (rc < 0) {
        ai_strbuf_puts(why, why->len ? "" : "out of memory");
        if (w->manifest)
            ai_worktree_drop(w, NULL);
        ai_worktree_free(w);
        return -1;
    }
    w->kind = AI_WT_GIT;
    for (size_t i = 0; i < nlinks; i++)
        link_folder(w, links[i]);
    find_missing(w);
    return 0;
}

/* ---- the end ------------------------------------------------------------------------------------------ */

int ai_worktree_drop(AiWorktree *w, AiStrBuf *why)
{
    AiGit g = { .cwd = w->top };
    struct stat st;
    int there = lstat(w->path, &st) == 0;
    if (there && ai_git_line(&g, NULL, why, "worktree", "remove", "--force", w->path, NULL) != 0)
        return -1; /* with its manifest: it can be tried again */
    unlink(w->manifest);
    ai_git_line(&g, NULL, NULL, "worktree", "prune", NULL);
    ai_worktree_free(w);
    return 0;
}

void ai_worktree_free(AiWorktree *w)
{
    if (w->manifest && w->lock >= 0)
        close(w->lock);
    free(w->top);
    free(w->path);
    free(w->root);
    free(w->manifest);
    ai_strbuf_free(&w->base);
    ai_strbuf_free(&w->title);
    ai_strbuf_free(&w->missing);
    ai_changes_free(&w->snaps);
    *w = (AiWorktree){ .lock = -1 };
}
