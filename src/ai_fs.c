/* ai_fs.c — finding and reading files inside the project. See ai_fs.h. */
#define _XOPEN_SOURCE 700 /* realpath() is an XSI part of POSIX.1-2008 */

#include "ai_fs.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define IGNORE_FILE_MAX (256u << 10)

/* O_NONBLOCK: opening a FIFO must not hang soap. */
#define OPEN_FILE (O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK)

/* ---- reading ------------------------------------------------------------------------- */

/* All of a regular file of at most `max` bytes; closes fd. 0, or -1 with a
 * static reason. */
static int slurp(int fd, size_t max, AiStrBuf *out, const char **why)
{
    char buf[16384];
    struct stat st;
    ssize_t n = 0;
    *why = NULL;
    if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode))
        *why = "not a regular file";
    while (!*why && (n = read(fd, buf, sizeof buf)) != 0) {
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0)
            *why = "cannot be read";
        else if (out->len + (size_t)n > max)
            *why = "too large";
        else if (memchr(buf, '\0', (size_t)n))
            *why = "a binary file";
        else
            ai_strbuf_add(out, buf, (size_t)n);
    }
    if (!*why && out->oom)
        *why = "out of memory";
    close(fd);
    return *why ? -1 : 0;
}

int ai_fs_read_at(int dir, const char *name, AiStrBuf *out)
{
    const char *why;
    int fd = openat(dir, name, OPEN_FILE);
    return fd < 0 ? -1 : slurp(fd, AI_FS_FILE_MAX, out, &why);
}

/* A folder may have become a link since it was checked: ask the kernel what
 * was really opened. */
int ai_fs_opened(int fd, const char *full)
{
    char link[64], now[AI_PATH_MAX];
    snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
    ssize_t n = readlink(link, now, sizeof now);
    return n >= 0 && (size_t)n == strlen(full) && memcmp(now, full, (size_t)n) == 0;
}

int ai_fs_read(const AiPath *p, AiStrBuf *out, AiStrBuf *why)
{
    const char *bad;
    int fd = open(p->full, OPEN_FILE);
    if (fd < 0) {
        ai_strbuf_printf(why, "cannot open it: %s", strerror(errno));
        return -1;
    }
    if (!ai_fs_opened(fd, p->full)) {
        close(fd);
        ai_strbuf_puts(why, "it was moved while it was opened");
        return -1;
    }
    if (slurp(fd, AI_FS_FILE_MAX, out, &bad) == 0)
        return 0;
    ai_strbuf_puts(why, bad);
    return -1;
}

/* ---- ignore files ------------------------------------------------------------------------ */

static int load_one(AiIgnore *ig, int dir, const char *base, const char *name, AiStrBuf *why)
{
    AiStrBuf text = { 0 }; /* freed below */
    const char *bad = NULL;
    int fd = openat(dir, name, OPEN_FILE);
    if (fd < 0 && errno == ENOENT)
        return 0;
    if (fd < 0)
        bad = errno == ELOOP ? "it is a link" : strerror(errno);
    else if (slurp(fd, IGNORE_FILE_MAX, &text, &bad) == 0 &&
             ai_ignore_add(ig, base, name, ai_strbuf_str(&text), text.len) < 0)
        bad = "out of memory";
    ai_strbuf_free(&text);
    if (!bad)
        return 0;
    /* Without its rules we cannot know what is secret here: show nothing. */
    ai_strbuf_printf(why, "blocked: cannot use %s%s (%s)", base, name, bad);
    return -1;
}

int ai_fs_load_dir(AiFs *fs, int dir, const char *base, AiStrBuf *why)
{
    int own = -1; /* the same folder in the user's tree; closed below */
    if (fs->rules_top) {
        char path[2 * AI_PATH_MAX];
        int n = snprintf(path, sizeof path, "%s/%s", fs->rules_top, base);
        path[n > 1 && (size_t)n < sizeof path ? n - 1 : 0] = '\0'; /* not "src/": it follows a link */
        own = open(path, AI_OPEN_DIR);
        if (own < 0 && (errno == ENOENT || errno == ENOTDIR))
            return 0; /* a folder the AI has made */
        if (own < 0) {
            ai_strbuf_printf(why, "blocked: cannot use %s (%s)", path, strerror(errno));
            return -1;
        }
        dir = own;
    }
    int rc = load_one(&fs->rules.git, dir, base, ".gitignore", why);
    if (rc == 0)
        rc = load_one(&fs->rules.ai, dir, base, ".aiignore", why);
    if (own >= 0)
        close(own);
    return rc;
}

/* Those of every folder on the way to full[0..len): full[0..from) and below
 * have been read. `full` starts with fs->top. */
static int load_chain(AiFs *fs, const char *full, size_t from, AiStrBuf *why)
{
    char dir[AI_PATH_MAX], base[AI_PATH_MAX];
    size_t top = strlen(fs->top), len = strlen(full);
    for (size_t i = from + 1; i <= len; i++) {
        if (i < len && full[i] != '/')
            continue;
        snprintf(dir, sizeof dir, "%.*s", (int)i, full);
        snprintf(base, sizeof base, "%.*s/", (int)(i - top - 1), full + top + 1);
        int fd = open(dir, AI_OPEN_DIR);
        if (fd < 0 && (errno == ENOENT || errno == ENOTDIR))
            return 0; /* the file itself, or a folder still to be made */
        int rc = fd < 0 ? -1 : ai_fs_load_dir(fs, fd, base, why);
        if (fd < 0)
            ai_strbuf_printf(why, "cannot open its folder: %s", strerror(errno));
        else
            close(fd);
        if (rc < 0)
            return -1;
    }
    return 0;
}

/* The git repository that root is in, else root. A project opened at a
 * folder of a repository still has the .gitignore files above it. */
static char *find_top(const char *root)
{
    char dir[AI_PATH_MAX], git[AI_PATH_MAX + 8];
    struct stat st;
    snprintf(dir, sizeof dir, "%s", root);
    for (;;) {
        snprintf(git, sizeof git, "%s/.git", dir);
        if (lstat(git, &st) == 0)
            return strdup(dir);
        char *slash = strrchr(dir, '/');
        if (!slash || slash == dir)
            return strdup(root);
        *slash = '\0';
    }
}

int ai_fs_init(AiFs *fs, const char *root, AiStrBuf *why)
{
    return ai_fs_init_copy(fs, root, NULL, why);
}

int ai_fs_init_copy(AiFs *fs, const char *root, const char *rules, AiStrBuf *why)
{
    *fs = (AiFs){ .root = strcmp(root, "/") == 0 ? "" : root }; /* "" + "/etc" */
    AiStrBuf prefix = { 0 }; /* fs->prefix takes it */
    fs->top = strlen(root) < AI_PATH_MAX ? find_top(fs->root) : NULL;
    if (fs->top && strlen(fs->root) > strlen(fs->top))
        ai_strbuf_printf(&prefix, "%s/", fs->root + strlen(fs->top) + 1);
    fs->prefix = prefix.s ? prefix.s : strdup("");
    if (rules) /* root is top/prefix, so rules is rules_top/prefix */
        fs->rules_top = strndup(rules, strlen(rules) - (prefix.len ? prefix.len : 0));
    if ((rules && !fs->rules_top) || ai_rules_init(&fs->rules) < 0 || !fs->top || !fs->prefix || prefix.oom) {
        ai_strbuf_puts(why, "out of memory");
        return -1;
    }
    int fd = open(fs->top[0] ? fs->top : "/", AI_OPEN_DIR);
    int rc = fd < 0 ? -1 : ai_fs_load_dir(fs, fd, "", why);
    if (fd < 0)
        ai_strbuf_printf(why, "cannot open the project: %s", strerror(errno));
    else
        close(fd);
    return rc < 0 ? -1 : load_chain(fs, fs->root, strlen(fs->top), why);
}

void ai_fs_free(AiFs *fs)
{
    free(fs->top);
    free(fs->prefix);
    free(fs->rules_top);
    ai_rules_free(&fs->rules);
    ai_strbuf_free(&fs->secrets);
    *fs = (AiFs){ 0 };
}

/* ---- the jail -------------------------------------------------------------------------------- */

/* `full` does not exist. Resolve the folders of it that do, and add the
 * names that do not. 0, or -1 with the reason. */
static int resolve_new(const char *full, char *out, AiStrBuf *why)
{
    char head[AI_PATH_MAX];
    struct stat st;
    size_t cut = strlen(full);
    char *real = NULL; /* freed below */
    while (!real && cut) {
        while (cut && full[cut - 1] == '/')
            cut--;
        while (cut && full[cut - 1] != '/')
            cut--;
        snprintf(head, sizeof head, "%.*s", (int)cut, full);
        real = realpath(cut ? head : "/", NULL);
        if (!real && errno != ENOENT)
            break;
    }
    size_t n = real ? strlen(real) : 0;
    int ok = real && n < AI_PATH_MAX;
    if (ok)
        memcpy(out, real, n + 1);
    free(real);
    n = n == 1 ? 0 : n; /* "/" */
    for (int first = 1; ok && full[cut]; first = 0) {
        size_t len = strcspn(full + cut, "/");
        if (len && !(len == 1 && full[cut] == '.')) {
            int w = snprintf(out + n, AI_PATH_MAX - n, "/%.*s", (int)len, full + cut);
            ok = w > 0 && (size_t)w < AI_PATH_MAX - n;
            n += (size_t)w;
            if (ok && first && lstat(out, &st) == 0) /* there, yet realpath() failed: */
                ok = 0;                               /* a link to nowhere, or anywhere later */
        }
        cut += len + (full[cut + len] == '/');
    }
    if (!ok)
        ai_strbuf_puts(why, "it cannot be resolved (a broken link?)");
    return ok ? 0 : -1;
}

/* Is it blocked? Reads the ignore files on the way to it. */
static int judge(AiFs *fs, const AiPath *p, AiStrBuf *why)
{
    size_t git = fs->rules.git.n, ai = fs->rules.ai.n;
    AiStrBuf path = { 0 }; /* below fs->top; freed below */
    ai_strbuf_printf(&path, "%s%s", fs->prefix, p->rel);
    int rc = path.oom || load_chain(fs, p->full, strlen(fs->root), why) < 0 ? -1 : 0;
    if (rc == 0) {
        AiVerdict v = ai_policy_path(&fs->rules, path.s, strlen(fs->prefix), p->is_dir);
        if (v.blocked)
            ai_policy_why(&v, why);
        if (v.secret && p->exists && !p->is_dir)
            ai_strbuf_printf(&fs->secrets, "%s\n", p->rel);
        rc = v.blocked ? -1 : 0;
    }
    ai_ignore_truncate(&fs->rules.git, git);
    ai_ignore_truncate(&fs->rules.ai, ai);
    ai_strbuf_free(&path);
    return rc;
}

int ai_fs_find(AiFs *fs, const char *path, AiPath *out, AiStrBuf *why)
{
    char full[2 * AI_PATH_MAX];
    struct stat st;
    const char *bad = ai_policy_spelling(path, strlen(path));
    if (!bad && (size_t)snprintf(full, sizeof full, "%s/%s", fs->root, path) >= AI_PATH_MAX)
        bad = "the path is too long";
    if (bad) {
        ai_strbuf_puts(why, bad);
        return -1;
    }
    *out = (AiPath){ 0 };
    char *real = realpath(full, NULL); /* freed below */
    out->exists = real != NULL;
    int rc = 0;
    if (real && strlen(real) < AI_PATH_MAX) {
        memcpy(out->full, real, strlen(real) + 1);
    } else if (!real && errno == ENOENT) {
        rc = resolve_new(full, out->full, why);
    } else {
        ai_strbuf_printf(why, "cannot open it: %s", strerror(real ? ENAMETOOLONG : errno));
        rc = -1;
    }
    free(real);
    if (rc < 0)
        return -1;
    const char *rel = ai_policy_inside(fs->root, out->full);
    if (!rel) {
        ai_strbuf_puts(why, "it is outside the project");
        return -1;
    }
    memcpy(out->rel, rel, strlen(rel) + 1);
    out->is_dir = out->exists && stat(out->full, &st) == 0 && S_ISDIR(st.st_mode);
    return judge(fs, out, why);
}
