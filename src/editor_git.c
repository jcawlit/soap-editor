/* editor_git.c — run git for the sidebar: status in the background, stage /
 * unstage and diffs on request. See editor_git.h. */
#include "editor_git.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "actions.h"
#include "editor.h"
#include "editor_refresh.h"
#include "syntax.h"

/* ---- status ------------------------------------------------------------------------ */

/* The closest folder at or above `dir` with a .git (a file in worktrees and
 * submodules). malloc'd, or NULL. */
static char *find_top(const char *dir)
{
    char path[4096], dotgit[4200];
    struct stat st;
    if (strcmp(dir, "/") == 0)
        dir = ""; /* as below */
    if ((size_t)snprintf(path, sizeof path, "%s", dir) >= sizeof path)
        return NULL;
    for (;;) {
        snprintf(dotgit, sizeof dotgit, "%s/.git", path);
        if (stat(dotgit, &st) == 0)
            return strdup(path);
        char *slash = strrchr(path, '/');
        if (!slash || !path[0])
            return NULL;
        *slash = '\0'; /* "/a" -> "", which stands for "/" */
    }
}

static void forget(SoapEditor *ed)
{
    free(ed->git.top);
    ed->git.top = NULL;
    git_status_free(&ed->git.st);
    ed->git.ok = ed->git.show_changes = 0;
}

int git_panel_start(SoapEditor *ed)
{
    GitPanel *g = &ed->git;
    /* No locks: never get in the way of git in a terminal. No fsmonitor: a
     * repository's config could name any program there. */
    char *argv[] = { "git", "--no-optional-locks", "-c", "core.fsmonitor=false", "status",
                     "--porcelain=v2", "--branch", "-z", "--ignored",
                     "--untracked-files=normal", NULL };
    if (g->job.pid) {
        g->again = 1;
        return 0;
    }
    char *top = find_top(ed->tree.root.path); /* each time: after git init too */
    if (!top) {
        int had = g->top != NULL;
        forget(ed);
        return had;
    }
    if (g->top && strcmp(g->top, top) != 0)
        forget(ed);
    free(g->top);
    g->top = top;
    g->again = 0;
    runner_start(&g->job, argv, top[0] ? top : "/"); /* on failure: no marks */
    return 0;
}

/* Swap in a new status, keeping the same file selected in the list. */
static void show_status(GitPanel *g, GitStatus *fresh)
{
    size_t sel = g->sel;
    const char *keep = sel < g->st.changes.n ? g->st.changes.items[sel].path : NULL;
    for (size_t i = 0; keep && i < fresh->changes.n; i++)
        if (strcmp(fresh->changes.items[i].path, keep) == 0)
            sel = i;
    git_status_free(&g->st);
    g->st = *fresh;
    g->sel = sel < g->st.changes.n ? sel : g->st.changes.n ? g->st.changes.n - 1 : 0;
}

int git_panel_pump(SoapEditor *ed)
{
    GitPanel *g = &ed->git;
    GitStatus fresh = { 0 };
    if (!g->job.pid || !runner_job_pump(&g->job))
        return 0;
    g->ok = g->job.exit_code == 0 && g->job.out;
    if (g->ok) {
        g->ok = git_parse_status(&fresh, g->job.out, g->job.len) == 0;
        g->job.out = NULL; /* owned by `fresh` now */
    }
    runner_job_stop(&g->job);
    show_status(g, &fresh);
    if (g->again)
        git_panel_start(ed);
    return 1;
}

void git_panel_free(SoapEditor *ed)
{
    runner_job_stop(&ed->git.job);
    forget(ed);
}

/* ---- paths and the selection ----------------------------------------------------------- */

/* `path` relative to the repository, or NULL if it is not inside it. */
static const char *rel_path(const SoapEditor *ed, const char *path)
{
    const char *top = ed->git.top;
    size_t n = top ? strlen(top) : 0;
    return top && strncmp(path, top, n) == 0 && path[n] == '/' && path[n + 1]
               ? path + n + 1 : NULL;
}

GitMark git_panel_mark(const SoapEditor *ed, const char *path, int is_dir)
{
    const char *rel = ed->git.ok ? rel_path(ed, path) : NULL;
    return rel ? git_mark(&ed->git.st, rel, is_dir) : GIT_CLEAN;
}

const GitEntry *git_panel_selected(const SoapEditor *ed)
{
    const GitPanel *g = &ed->git;
    return g->sel < g->st.changes.n ? &g->st.changes.items[g->sel] : NULL;
}

void git_panel_move(SoapEditor *ed, long delta)
{
    GitPanel *g = &ed->git;
    if (delta < 0)
        g->sel = (size_t)-delta > g->sel ? 0 : g->sel - (size_t)-delta;
    else if (g->st.changes.n)
        g->sel = g->sel + (size_t)delta < g->st.changes.n ? g->sel + (size_t)delta
                                                          : g->st.changes.n - 1;
}

int sidebar_selection(const SoapEditor *ed, char *out, size_t cap, int *is_dir)
{
    const TreeNode *n = tree_selected(&ed->tree);
    const GitEntry *e = git_panel_selected(ed);
    struct stat st;
    int len, dir = 0;
    if (ed->git.show_changes) {
        if (!e)
            return 0;
        len = snprintf(out, cap, "%s/%s", ed->git.top, e->path);
        if (len > 0 && (size_t)len < cap && out[len - 1] == '/')
            out[len - 1] = '\0'; /* a new folder */
        dir = stat(out, &st) == 0 && S_ISDIR(st.st_mode);
    } else {
        if (!n)
            return 0;
        len = snprintf(out, cap, "%s", n->path);
        dir = n->is_dir;
    }
    if (is_dir)
        *is_dir = dir;
    return len > 0 && (size_t)len < cap;
}

/* ---- sidebar keys: c, s, v ------------------------------------------------------------- */

/* 1 if git can be used here; says why not otherwise. */
static int usable(SoapEditor *ed)
{
    if (ed->git.ok)
        return 1;
    if (!ed->git.top)
        editor_error(ed, "Not in a git repository");
    else if (ed->git.job.pid)
        editor_msg(ed, "Still waiting for git status");
    else
        editor_error(ed, "git status failed here (:run git status shows why)");
    return 0;
}

/* c: the file tree <-> the list of changes. */
void act_git_changes(SoapEditor *ed)
{
    if (!ed->git.show_changes && !usable(ed))
        return;
    ed->git.show_changes = !ed->git.show_changes;
    if (ed->git.show_changes)
        editor_msg(ed, "Changes  ·  s stages / unstages, v shows the diff, c goes back");
}

/* Run git at the top of the repository and wait. Output in *out (free it);
 * returns the exit code, or -1 + message if it could not run. */
static int run_git(SoapEditor *ed, char *const argv[], char **out, size_t *len)
{
    int code;
    if (runner_capture(argv, ed->git.top[0] ? ed->git.top : "/", NULL, NULL, NULL, out, len,
                       &code) == 0)
        return code;
    editor_error(ed, "Cannot run git: %s", strerror(errno));
    return -1;
}

/* The old name of a renamed file: git needs both to see one change. */
static char *old_name(const SoapEditor *ed, const char *rel)
{
    const GitList *l = &ed->git.st.changes;
    for (size_t i = 0; i < l->n; i++)
        if (l->items[i].orig && strcmp(l->items[i].path, rel) == 0)
            return (char *)l->items[i].orig; /* argv wants char *; git only reads it */
    return NULL;
}

static int has_conflict_markers(const char *path)
{
    FILE *f = fopen(path, "r");
    char *line = NULL; /* freed below */
    size_t cap = 0;
    int found = 0;
    while (f && !found && getline(&line, &cap, f) != -1)
        found = strncmp(line, "<<<<<<< ", 8) == 0;
    free(line);
    if (f)
        fclose(f);
    return found;
}

/* s: stage the selection, or unstage it when everything in it is staged. */
void act_git_stage(SoapEditor *ed)
{
    char path[4096];
    int is_dir;
    if (!usable(ed) || !sidebar_selection(ed, path, sizeof path, &is_dir))
        return;
    char *rel = (char *)rel_path(ed, path);
    GitMark m = git_panel_mark(ed, path, is_dir);
    if (!rel || m == GIT_CLEAN || m == GIT_IGNORED) {
        editor_msg(ed, m == GIT_IGNORED ? "git ignores %s" : "No changes in %s",
                   editor_display_path(ed, path));
        return;
    }
    if (m == GIT_CONFLICT && (is_dir || has_conflict_markers(path))) {
        editor_error(ed, is_dir ? "%s has conflicts: stage its files one by one"
                                : "%s still has <<<<<<< conflict markers: fix them first", rel);
        return;
    }
    int stage = m != GIT_STAGED;
    char *add[] = { "git", "--literal-pathspecs", "add", "-A", "--", rel, NULL };
    char *reset[] = { "git", "--literal-pathspecs", "reset", "-q", "--", rel,
                      old_name(ed, rel), NULL };
    char *out;
    size_t len;
    int code = run_git(ed, stage ? add : reset, &out, &len);
    if (code < 0)
        return;
    const Buffer *b = layout_find_buffer(&ed->layout, path);
    if (code)
        editor_error(ed, "git: %.*s", (int)strcspn(out, "\n"), out);
    else if (stage && b && b->dirty)
        editor_msg(ed, "Staged %s as saved; its window has unsaved edits", rel);
    else
        editor_msg(ed, "%s %s", stage ? "Staged" : "Unstaged", rel);
    free(out);
    editor_refresh_soon(ed);
}

/* Show `text` in the diff window. Focus stays in the sidebar, so you can go
 * on to the next file; asking again for the same diff moves into it. */
static void show_diff(SoapEditor *ed, const char *rel, const char *text, size_t len)
{
    char name[300];
    snprintf(name, sizeof name, "*diff: %.280s*", rel);
    const Workspace *w = layout_ws(&ed->layout);
    int shown = 0;
    for (size_t i = 0; i < w->npanes; i++) {
        const Buffer *b = w->panes[i].view.buf;
        shown |= b && b->kind == BUF_DIFF && strcmp(b->path, name) == 0;
    }
    Buffer *b = editor_scratch(ed, BUF_DIFF, name, text, len, ed->git.top);
    if (!b)
        return;
    b->syntax = syntax_named("diff");
    if (shown)
        editor_set_mode(ed, MODE_NORMAL);
    editor_msg(ed, shown ? "Enter opens the file at this line  ·  q closes the diff"
                         : "v again moves into the diff  ·  s stages / unstages");
}

/* v: everything that changed in the selection since the last commit. */
void act_git_diff(SoapEditor *ed)
{
    char path[4096], *out;
    int is_dir;
    size_t len;
    if (!usable(ed) || !sidebar_selection(ed, path, sizeof path, &is_dir))
        return;
    char *rel = (char *)rel_path(ed, path), *orig = rel ? old_name(ed, rel) : NULL;
    GitMark m = git_panel_mark(ed, path, is_dir);
    if (!rel || m == GIT_CLEAN || m == GIT_IGNORED || (m == GIT_UNTRACKED && is_dir)) {
        editor_msg(ed, m == GIT_IGNORED     ? "git ignores %s"
                       : m == GIT_UNTRACKED ? "%s has only new files: press v on one of them"
                                            : "No changes in %s", editor_display_path(ed, path));
        return;
    }
    char *since = ed->git.st.unborn ? "--cached" : "HEAD";
    char *tracked[] = { "git", "--literal-pathspecs", "-c", "core.quotepath=false", "diff",
                        "--no-color", "--no-ext-diff", "-M", "--src-prefix=a/",
                        "--dst-prefix=b/", since, "--", rel, orig, NULL };
    char *fresh[] = { "git", "-c", "core.quotepath=false", "diff", "--no-color",
                      "--no-ext-diff", "--src-prefix=a/", "--dst-prefix=b/", "--no-index",
                      "--", "/dev/null", rel, NULL };
    int code = run_git(ed, m == GIT_UNTRACKED ? fresh : tracked, &out, &len);
    if (code < 0)
        return;
    if (code > (m == GIT_UNTRACKED)) /* --no-index exits 1 for "they differ" */
        editor_error(ed, "git: %.*s", (int)strcspn(out, "\n"), out);
    else if (len == 0)
        editor_msg(ed, "%s is the same as in the last commit", rel);
    else
        show_diff(ed, rel, out, len);
    free(out);
}
