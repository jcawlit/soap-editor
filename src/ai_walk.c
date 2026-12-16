/* ai_walk.c — go through the project's files, as far as the AI may see them.
 * See ai_fs.h. */
#include "ai_fs.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define WALK_MS 1000
#define WALK_DEPTH 32

/* Folders are opened one below the other (openat), never by a path that
 * could change meanwhile. */
typedef struct {
    AiFs *fs;
    AiWalkFn fn;
    void *ctx;
    long long until;  /* ms */
    int stop, gave_up;
    char path[AI_PATH_MAX]; /* below fs->top: the prefix, then where we are */
} Walk;

static long long clock_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int by_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* The names in an open folder, sorted. Takes `fd`. */
static char **list_dir(int fd, size_t *n)
{
    char **names = NULL; /* the caller frees it and each name */
    size_t cap = 0;
    DIR *d = fdopendir(fd);
    *n = 0;
    if (!d) {
        close(fd);
        return NULL;
    }
    for (struct dirent *e; (e = readdir(d));) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        if (*n == cap) {
            cap = cap ? cap * 2 : 32;
            char **p = realloc(names, cap * sizeof *p);
            if (!p)
                break;
            names = p;
        }
        if (!(names[*n] = strdup(e->d_name)))
            break;
        ++*n;
    }
    closedir(d);
    if (*n)
        qsort(names, *n, sizeof *names, by_name);
    return names;
}

static void walk_dir(Walk *w, int dir, size_t len, int depth);

/* One name in the folder w->path[0..len). */
static void walk_entry(Walk *w, int dir, size_t len, const char *name, int depth)
{
    struct stat st;
    size_t n = strlen(name);
    if (clock_ms() > w->until || w->fs->secrets.oom) {
        w->stop = w->gave_up = 1;
        return;
    }
    if (len + n + 2 > sizeof w->path || fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) < 0 ||
        !(S_ISDIR(st.st_mode) || S_ISREG(st.st_mode)))
        return;
    memcpy(w->path + len, name, n + 1);
    AiVerdict v = ai_policy_entry(&w->fs->rules, w->path, len + n, S_ISDIR(st.st_mode));
    if (v.blocked)
        return;
    const char *rel = w->path + strlen(w->fs->prefix);
    if (S_ISREG(st.st_mode)) {
        AiWalk did = w->fn(w->ctx, rel, dir, name);
        if (v.secret && did != AI_WALK_UNUSED)
            ai_strbuf_printf(&w->fs->secrets, "%s\n", rel);
        w->stop = did == AI_WALK_STOP;
        return;
    }
    int sub = depth < WALK_DEPTH ? openat(dir, name, AI_OPEN_DIR) : -1;
    if (sub < 0)
        return;
    memcpy(w->path + len + n, "/", 2);
    walk_dir(w, sub, len + n + 1, depth + 1);
}

/* Everything in the folder w->path[0..len), open as `dir`; closes it. */
static void walk_dir(Walk *w, int dir, size_t len, int depth)
{
    AiRules *r = &w->fs->rules;
    AiStrBuf why = { 0 }; /* a folder with a broken ignore file is left out */
    size_t git = r->git.n, ai = r->ai.n, n = 0;
    int again = -1;
    if ((depth == 0 || ai_fs_load_dir(w->fs, dir, w->path, &why) == 0) && /* root's are loaded */
        (again = dup(dir)) >= 0) {
        char **names = list_dir(again, &n);
        for (size_t i = 0; i < n; i++) {
            if (!w->stop)
                walk_entry(w, dir, len, names[i], depth);
            free(names[i]);
        }
        free(names);
    }
    ai_strbuf_free(&why);
    ai_ignore_truncate(&r->git, git);
    ai_ignore_truncate(&r->ai, ai);
    close(dir);
}

int ai_fs_walk(AiFs *fs, AiWalkFn fn, void *ctx)
{
    Walk w = { .fs = fs, .fn = fn, .ctx = ctx, .until = clock_ms() + WALK_MS };
    size_t len = strlen(fs->prefix);
    int dir = len < sizeof w.path ? open(fs->root[0] ? fs->root : "/", AI_OPEN_DIR) : -1;
    if (dir < 0)
        return 1;
    memcpy(w.path, fs->prefix, len + 1);
    walk_dir(&w, dir, len, 0);
    return w.gave_up;
}
