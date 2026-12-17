/* ai_land.c — the AI's changes go into the user's tree, or are undone. See
 * ai_worktree.h. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ai_fs.h"
#include "ai_git.h"
#include "ai_worktree.h"

#define DIFF "diff", "--binary", "--full-index", "--no-renames", "--no-ext-diff", \
             "--no-textconv", "--no-color", "--src-prefix=a/", "--dst-prefix=b/"

/* ---- an index of our own ------------------------------------------------------------------- */

/* A name beside the manifest, for an index that is not the user's. */
static int own_index(const AiWorktree *w, AiStrBuf *out)
{
    ai_strbuf_printf(out, "%s.index", w->path);
    if (!out->oom)
        unlink(out->s);
    return out->oom ? -1 : 0;
}

static int copy_file(const char *from, const char *to)
{
    char buf[65536];
    int in = open(from, O_RDONLY | O_CLOEXEC), ok = 1;
    if (in < 0)
        return errno == ENOENT ? 0 : -1; /* no index yet */
    int out = open(to, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    for (ssize_t n = 1; ok && n != 0;) {
        n = out < 0 ? -1 : read(in, buf, sizeof buf);
        if (n < 0 && out >= 0 && errno == EINTR)
            continue;
        ok = n >= 0 && write(out, buf, (size_t)n) == n;
    }
    close(in);
    if (out >= 0 && close(out) < 0)
        ok = 0;
    return ok ? 0 : -1;
}

/* A copy of the user's index that knows the files as they are on disk.
 * `git apply --3way` works on an index, and refuses files that differ from
 * it. With this one it takes them, and the user's own stays as it is. */
static int index_of_disk(const AiWorktree *w, const char *index, AiStrBuf *why)
{
    AiGit g = { .cwd = w->top };
    AiStrBuf path = { 0 }, full = { 0 }; /* both freed below */
    int rc = ai_git_line(&g, &path, why, "rev-parse", "--git-path", "index", NULL);
    ai_strbuf_printf(&full, "%s%s%s", path.len && path.s[0] == '/' ? "" : w->top,
                     path.len && path.s[0] == '/' ? "" : "/", ai_strbuf_str(&path));
    if (rc == 0 && (full.oom || copy_file(full.s, index) < 0)) {
        ai_strbuf_printf(why, "cannot copy git's index: %s", strerror(errno));
        rc = -1;
    }
    g.index = index;
    if (rc == 0)
        rc = ai_git_line(&g, NULL, why, "add", "-u", NULL);
    ai_strbuf_free(&path);
    ai_strbuf_free(&full);
    return rc == 0 ? 0 : -1;
}

/* Files with conflict markers: those the index has in several versions. */
static void list_conflicts(const AiGit *g, AiStrBuf *names)
{
    AiStrBuf list = { 0 }; /* freed below */
    const char *last = "";
    ai_git_line(g, &list, NULL, "ls-files", "--unmerged", "-z", NULL);
    for (size_t i = 0; i < list.len; i += strlen(list.s + i) + 1) {
        const char *tab = strchr(list.s + i, '\t'); /* "100644 <sha> 2\tpath" */
        if (!tab || strcmp(tab + 1, last) == 0)
            continue;
        last = tab + 1;
        ai_strbuf_puts(names, names->len ? ", " : "");
        ai_strbuf_add_line(names, last, strlen(last), 200);
    }
    ai_strbuf_free(&list);
}

/* Put a patch into the user's files. 0, 1 = with conflicts, -1 = not at all. */
static int apply(const AiWorktree *w, const AiStrBuf *patch, AiStrBuf *names, AiStrBuf *why)
{
    AiStrBuf index = { 0 }, said = { 0 }; /* both freed below */
    if (!patch->len)
        return 0;
    if (own_index(w, &index) < 0 || index_of_disk(w, index.s, why) < 0) {
        if (index.s)
            unlink(index.s);
        ai_strbuf_free(&index);
        return -1;
    }
    AiGit g = { .cwd = w->top, .index = index.s, .input = patch };
    int rc = ai_git_line(&g, NULL, &said, "apply", "--3way", "--whitespace=nowarn", "-", NULL);
    if (rc != 0) {
        g.input = NULL;
        list_conflicts(&g, names);
        rc = names->len ? 1 : -1;
        if (rc < 0)
            ai_strbuf_add(why, ai_strbuf_str(&said), said.len);
    }
    unlink(index.s);
    ai_strbuf_free(&index);
    ai_strbuf_free(&said);
    return rc;
}

/* ---- a new base ---------------------------------------------------------------------------------- */

/* The mode of a file in the base: "100644". */
static int mode_of(const AiGit *g, const char *base, const char *path, char mode[8])
{
    AiStrBuf line = { 0 }; /* freed below */
    int rc = ai_git_line(g, &line, NULL, "ls-tree", base, "--", path, NULL);
    snprintf(mode, 8, "%.6s", rc == 0 && line.len > 6 ? line.s : "100644");
    ai_strbuf_free(&line);
    return 0;
}

/* Put the file into our index: `text`, or as it is in the worktree. */
static int put_in_index(const AiWorktree *w, const AiGit *g, const char *path,
                        const AiStrBuf *text, AiStrBuf *why)
{
    char mode[8];
    AiStrBuf blob = { 0 }; /* freed below */
    if (!text)
        return ai_git_line(g, NULL, why, "update-index", "--add", "--remove", "--", path, NULL);
    AiGit in = { .cwd = g->cwd, .index = g->index, .input = text };
    mode_of(g, ai_strbuf_str(&w->base), path, mode);
    int rc = ai_git_line(&in, &blob, why, "hash-object", "-w", "--stdin",
                         "--path", path, NULL);
    if (rc == 0)
        rc = ai_git_line(g, NULL, why, "update-index", "--add", "--cacheinfo", mode,
                         ai_strbuf_str(&blob), path, NULL);
    ai_strbuf_free(&blob);
    return rc;
}

/* A commit like the base, but with this file. Nobody sees it. */
static int next_base(const AiWorktree *w, const char *path, const AiStrBuf *text, AiStrBuf *out,
                     AiStrBuf *why)
{
    AiStrBuf index = { 0 }, tree = { 0 }; /* both freed below */
    int rc = own_index(w, &index);
    AiGit g = { .cwd = w->path, .index = ai_strbuf_str(&index) };
    const char *base = ai_strbuf_str(&w->base);
    if (rc == 0)
        rc = ai_git_line(&g, NULL, why, "read-tree", base, NULL);
    if (rc == 0)
        rc = put_in_index(w, &g, path, text, why);
    if (rc == 0)
        rc = ai_git_line(&g, &tree, why, "write-tree", NULL);
    if (rc == 0)
        rc = ai_git_line(&g, out, why, "commit-tree", "-p", base, "-m", "soap: landed",
                         ai_strbuf_str(&tree), NULL);
    if (index.s)
        unlink(index.s);
    ai_strbuf_free(&index);
    ai_strbuf_free(&tree);
    return rc == 0 ? 0 : -1;
}

/* The worktree's files stay as they are; they are compared with `base` now.
 * HEAD goes along, so that git keeps the commit. */
static int move_base(AiWorktree *w, AiStrBuf *base, AiStrBuf *why)
{
    AiGit g = { .cwd = w->path };
    if (ai_git_line(&g, NULL, why, "reset", "--mixed", "--quiet", ai_strbuf_str(base), NULL) != 0)
        return -1;
    ai_strbuf_free(&w->base);
    w->base = *base;
    *base = (AiStrBuf){ 0 };
    return ai_manifest_write(w, why);
}

/* ---- landing ---------------------------------------------------------------------------------------- */

int ai_land_all(AiWorktree *w, AiStrBuf *names, AiStrBuf *why)
{
    if (w->kind == AI_WT_SNAPSHOT) { /* they are there already */
        ai_changes_free(&w->snaps);
        return 0;
    }
    AiGit g = { .cwd = w->path };
    AiStrBuf patch = { 0 }; /* freed below */
    const char *const args[] = { DIFF, ai_strbuf_str(&w->base), "--", NULL };
    int rc = ai_git(&g, args, &patch, why); /* (ai_changes_read() has named new files) */
    rc = rc == 0 && !patch.oom ? apply(w, &patch, names, why) : -1;
    if (rc < 0 && !why->len)
        ai_strbuf_puts(why, "out of memory");
    ai_strbuf_free(&patch);
    return rc;
}

int ai_land_file(AiWorktree *w, const AiChange *c, const AiStrBuf *text, AiStrBuf *names,
                 AiStrBuf *why)
{
    if (!ai_change_holds(w, c)) {
        ai_strbuf_puts(why, "it has changed since the diff was made");
        return -1;
    }
    if (w->kind == AI_WT_SNAPSHOT) {
        ai_snapshot_take(w, c->path, text);
        return 0;
    }
    AiGit g = { .cwd = w->path };
    AiStrBuf base = { 0 }, patch = { 0 }; /* both freed below */
    int rc = next_base(w, c->path, text, &base, why);
    const char *const args[] = { DIFF, ai_strbuf_str(&w->base), ai_strbuf_str(&base), "--", NULL };
    if (rc == 0)
        rc = ai_git(&g, args, &patch, why);
    rc = rc == 0 && !patch.oom ? apply(w, &patch, names, why) : -1;
    if (rc == 0 && move_base(w, &base, why) < 0)
        rc = 1; /* it is in the user's files, but is still shown as a change */
    if (rc < 0 && !why->len)
        ai_strbuf_puts(why, "out of memory");
    ai_strbuf_free(&base);
    ai_strbuf_free(&patch);
    return rc;
}

/* ---- undoing ------------------------------------------------------------------------------------------- */

/* The file `path` below the worktree becomes `text`, or goes. */
static int write_file(const AiWorktree *w, const char *path, const AiStrBuf *text, AiStrBuf *why)
{
    AiFs fs;
    AiPath p;
    int rc = ai_fs_init_copy(&fs, w->path, w->kind == AI_WT_GIT ? w->top : NULL, why);
    if (rc == 0)
        rc = ai_fs_find(&fs, path, &p, why);
    if (rc == 0 && text)
        rc = ai_fs_write(&fs, &p, ai_strbuf_str(text), text->len, why);
    else if (rc == 0 && p.exists)
        rc = ai_fs_remove(&p, why);
    ai_fs_free(&fs);
    return rc;
}

int ai_unchange(AiWorktree *w, const AiChange *c, const AiStrBuf *text, AiStrBuf *why)
{
    if (!ai_change_holds(w, c)) {
        ai_strbuf_puts(why, "it has changed since the diff was made");
        return -1;
    }
    const AiStrBuf *to = text ? text : c->is_new ? NULL : &c->base;
    if (w->kind == AI_WT_SNAPSHOT && c->opaque) {
        ai_strbuf_puts(why, "it is no text any more: there is no older version to show");
        return -1;
    }
    if (w->kind == AI_WT_GIT && !text) { /* git knows its mode, and what is no text */
        AiGit g = { .cwd = w->path };
        int rc = c->is_new
            ? ai_git_line(&g, NULL, why, "rm", "--force", "--quiet", "--", c->path, NULL)
            : ai_git_line(&g, NULL, why, "checkout", "--quiet", ai_strbuf_str(&w->base), "--",
                          c->path, NULL);
        return rc == 0 ? 0 : -1;
    }
    int rc = write_file(w, c->path, to, why);
    if (rc == 0 && w->kind == AI_WT_SNAPSHOT && !c->mixed)
        ai_snapshot_after(w, c->path, to);
    return rc;
}
