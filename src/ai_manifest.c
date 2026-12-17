/* ai_manifest.c — the .ini beside each worktree, and finding those that an
 * earlier soap left. See ai_worktree.h. */
#define _XOPEN_SOURCE 700 /* realpath() is an XSI part of POSIX.1-2008 */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ai_git.h"
#include "ai_worktree.h"

#define PATH_BYTES 4096
#define MANIFEST_BYTES 16384

/* ---- the folder -------------------------------------------------------------------------- */

/* Make every folder of the path. What is ours is for the user alone. */
static int make_folders(char *path)
{
    for (char *c = path + 1; (c = strchr(c, '/')); c++) {
        *c = '\0';
        int rc = mkdir(path, 0700);
        *c = '/';
        if (rc < 0 && errno != EEXIST)
            return -1;
    }
    return mkdir(path, 0700) < 0 && errno != EEXIST ? -1 : 0;
}

/* In /tmp somebody else could have made it first. */
static int is_ours(const char *path)
{
    struct stat st;
    return lstat(path, &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == geteuid() &&
           (st.st_mode & (S_IWGRP | S_IWOTH)) == 0;
}

static void folder_name(const char *top, AiStrBuf *out)
{
    const char *cache = getenv("XDG_CACHE_HOME"), *home = getenv("HOME");
    if (cache && cache[0] == '/')
        ai_strbuf_printf(out, "%s/soap/wt", cache);
    else if (home && home[0] == '/')
        ai_strbuf_printf(out, "%s/.cache/soap/wt", home);
    else
        ai_strbuf_printf(out, "/tmp/soap-wt-%lu", (unsigned long)geteuid());
    ai_strbuf_printf(out, "/%016llx", ai_hash(AI_HASH_START, top, strlen(top)));
}

int ai_worktree_folder(const char *top, AiStrBuf *out, AiStrBuf *why)
{
    AiStrBuf s = { 0 }; /* freed below */
    folder_name(top, &s);
    char *slash = s.oom ? NULL : strrchr(s.s, '/'), *real = NULL; /* real: freed below */
    if (!slash) {
        ai_strbuf_puts(why, "out of memory");
    } else if (make_folders(s.s) < 0) {
        ai_strbuf_printf(why, "cannot make %s: %s", s.s, strerror(errno));
    } else {
        int ours = is_ours(s.s);
        *slash = '\0';
        ours = ours && is_ours(s.s);
        *slash = '/';
        real = ours ? realpath(s.s, NULL) : NULL; /* as git and the tools see it */
        if (!real)
            ai_strbuf_printf(why, "%s is not a folder that only you can write to", s.s);
    }
    ai_strbuf_puts(out, real ? real : "");
    int rc = real ? 0 : -1;
    free(real);
    ai_strbuf_free(&s);
    return rc;
}

/* ---- one manifest -------------------------------------------------------------------------- */

/* fcntl() locks end with the process, however it ends. They do not hold
 * against the process itself, and go when it closes the file anywhere: so
 * nobody here opens a manifest that is in use. */
static int take_lock(int fd)
{
    struct flock l = { .l_type = F_WRLCK, .l_whence = SEEK_SET };
    return fcntl(fd, F_SETLK, &l);
}

int ai_manifest_write(AiWorktree *w, AiStrBuf *why)
{
    AiStrBuf s = { 0 }; /* freed below */
    ai_strbuf_printf(&s, "repo     = %s\nagent    = %s\nbase_sha = %s\ndirty    = %d\n"
                         "created  = %lld\ntitle    = %s\n", w->top,
                     strrchr(w->path, '-') + 1, ai_strbuf_str(&w->base), w->dirty, w->created,
                     ai_strbuf_str(&w->title));
    if (w->lock < 0)
        w->lock = open(w->manifest, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    int ok = !s.oom && w->lock >= 0 && take_lock(w->lock) == 0 && ftruncate(w->lock, 0) == 0 &&
             pwrite(w->lock, s.s, s.len, 0) == (ssize_t)s.len;
    if (!ok)
        ai_strbuf_printf(why, "cannot write %s: %s", w->manifest, strerror(errno));
    ai_strbuf_free(&s);
    return ok ? 0 : -1;
}

/* The value of `key` in "key = value" lines. */
static void value(const char *text, const char *key, AiStrBuf *out)
{
    size_t n = strlen(key);
    for (const char *s = text; s && *s; s = strchr(s, '\n'), s = s ? s + 1 : NULL) {
        if (strncmp(s, key, n) != 0 || !strchr(" =", s[n]))
            continue;
        const char *eq = s + n + strspn(s + n, " ");
        if (*eq != '=')
            continue;
        eq += 1 + strspn(eq + 1, " ");
        ai_strbuf_add(out, eq, strcspn(eq, "\n"));
        return;
    }
}

/* Open it, if no other soap has it. Its text; the descriptor, locked, or -1. */
static int open_manifest(const char *path, char text[MANIFEST_BYTES])
{
    int fd = open(path, O_RDWR | O_NOFOLLOW | O_CLOEXEC);
    ssize_t n = fd >= 0 && take_lock(fd) == 0 ? pread(fd, text, MANIFEST_BYTES - 1, 0) : -1;
    if (n < 0) {
        if (fd >= 0)
            close(fd);
        return -1;
    }
    text[n] = '\0';
    return fd;
}

/* "/x/1-builder.ini" is about "/x/1-builder": is that there? */
static int has_worktree(const char *manifest)
{
    char path[PATH_BYTES];
    struct stat st;
    int n = snprintf(path, sizeof path, "%s", manifest);
    if (n < 5 || (size_t)n >= sizeof path || strcmp(path + n - 4, ".ini") != 0)
        return 0;
    path[n - 4] = '\0';
    return lstat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* ---- those that were left ---------------------------------------------------------------------- */

static int by_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b); /* they start with the time */
}

static int belongs(const char *manifest, const char *top)
{
    char text[MANIFEST_BYTES];
    AiStrBuf repo = { 0 }; /* freed below */
    int fd = has_worktree(manifest) ? open_manifest(manifest, text) : -1;
    if (fd < 0)
        return 0;
    close(fd);
    value(text, "repo", &repo);
    int same = strcmp(ai_strbuf_str(&repo), top) == 0;
    ai_strbuf_free(&repo);
    return same;
}

void ai_saved_find(const char *root, const AiWorktree *own, AiSaved *out)
{
    const char *mine = own->manifest ? strrchr(own->manifest, '/') + 1 : "";
    AiStrBuf top = { 0 }, dir = { 0 }; /* both freed below */
    *out = (AiSaved){ 0 };
    if (ai_worktree_top(root, &top))
        folder_name(top.s, &dir); /* it is not made only to look */
    DIR *d = dir.len && !dir.oom ? opendir(dir.s) : NULL;
    for (struct dirent *e; d && (e = readdir(d));) {
        char path[PATH_BYTES], *real;
        if ((size_t)snprintf(path, sizeof path, "%s/%s", dir.s, e->d_name) >= sizeof path ||
            strcmp(e->d_name, mine) == 0 || !belongs(path, top.s) || !(real = realpath(path, NULL)))
            continue;
        char **p = realloc(out->manifests, (out->n + 1) * sizeof *p);
        if (!p) {
            free(real);
            break;
        }
        out->manifests = p;
        out->manifests[out->n++] = real;
    }
    if (d)
        closedir(d);
    if (out->n)
        qsort(out->manifests, out->n, sizeof *out->manifests, by_name);
    ai_strbuf_free(&top);
    ai_strbuf_free(&dir);
}

void ai_saved_free(AiSaved *s)
{
    for (size_t i = 0; i < s->n; i++)
        free(s->manifests[i]);
    free(s->manifests);
    *s = (AiSaved){ 0 };
}

int ai_saved_resume(AiWorktree *w, const char *root, const char *manifest, AiStrBuf *why)
{
    char text[MANIFEST_BYTES];
    AiStrBuf v = { 0 }, commit = { 0 }; /* both freed below */
    int fd = open_manifest(manifest, text);
    *w = (AiWorktree){ .lock = fd };
    if (fd < 0) {
        ai_strbuf_puts(why, "another soap works in it");
        return -1;
    }
    w->manifest = strdup(manifest);
    w->path = strndup(manifest, strlen(manifest) - 4);
    value(text, "repo", &v);
    w->top = strdup(ai_strbuf_str(&v));
    value(text, "base_sha", &w->base);
    value(text, "title", &w->title);
    ai_strbuf_clear(&v);
    value(text, "dirty", &v);
    w->dirty = strcmp(ai_strbuf_str(&v), "1") == 0;
    ai_strbuf_clear(&v);
    value(text, "created", &v);
    w->created = strtoll(ai_strbuf_str(&v), NULL, 10);
    AiGit g = { .cwd = w->path };
    ai_strbuf_printf(&commit, "%s^{commit}", ai_strbuf_str(&w->base));
    int rc = w->manifest && w->path && w->top && ai_worktree_set_root(w, root) == 0 ? 0 : -1;
    if (rc < 0)
        ai_strbuf_puts(why, "out of memory");
    else if (ai_git_line(&g, NULL, why, "rev-parse", "--verify", "--quiet", commit.s, NULL) != 0)
        rc = -1; /* its commit is gone */
    ai_strbuf_free(&v);
    ai_strbuf_free(&commit);
    if (rc < 0)
        ai_worktree_free(w);
    else
        w->kind = AI_WT_GIT;
    return rc;
}
