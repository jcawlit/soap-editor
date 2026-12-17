/* ai_write.c — changing files for the AI's tools. See ai_fs.h. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ai_fs.h"

/* The folders of `full` below `root` that are not there yet. 0 or -1. */
static int make_parents(const char *root, const char *full)
{
    char dir[AI_PATH_MAX];
    for (size_t i = strlen(root) + 1; full[i]; i++) {
        if (full[i] != '/')
            continue;
        snprintf(dir, sizeof dir, "%.*s", (int)i, full);
        if (mkdir(dir, 0777) < 0 && errno != EEXIST)
            return -1;
    }
    return 0;
}

static int write_all(int fd, const char *s, size_t len)
{
    while (len) {
        ssize_t n = write(fd, s, len);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0)
            return -1;
        s += n;
        len -= (size_t)n;
    }
    return 0;
}

int ai_fs_write(const AiFs *fs, const AiPath *p, const char *s, size_t len, AiStrBuf *why)
{
    struct stat st;
    int fd = -1;
    if (p->exists || make_parents(fs->root, p->full) == 0)
        fd = open(p->full, O_WRONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK |
                               (p->exists ? 0 : O_CREAT | O_EXCL), 0666);
    if (fd < 0) {
        ai_strbuf_printf(why, "cannot write it: %s", strerror(errno));
        return -1;
    }
    if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode) || !ai_fs_opened(fd, p->full)) {
        close(fd); /* nothing was written yet */
        ai_strbuf_puts(why, "it was moved, or is not a regular file");
        return -1;
    }
    int bad = ftruncate(fd, 0) < 0 || write_all(fd, s, len) < 0 ? errno : 0;
    if (close(fd) < 0 && !bad)
        bad = errno;
    if (bad)
        ai_strbuf_printf(why, "writing it failed: %s", strerror(bad));
    return bad ? -1 : 0;
}

int ai_fs_remove(const AiPath *p, AiStrBuf *why)
{
    if (unlink(p->full) == 0)
        return 0;
    ai_strbuf_printf(why, "cannot delete it: %s", strerror(errno));
    return -1;
}
