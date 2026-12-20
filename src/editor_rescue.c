/* editor_rescue.c — see editor_rescue.h. A rescue file holds the path of the
 * file it belongs to on its first line; the rest is the text. */
#include "editor_rescue.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "editor.h"
#include "keymap.h"

#define PATH_CAP 4096

/* "<state>/soap/rescue/<name>" */
static int rescue_path(char *out, size_t cap, const char *name)
{
    const char *state = getenv("XDG_STATE_HOME"), *home = getenv("HOME");
    int n;
    if (state && state[0] == '/')
        n = snprintf(out, cap, "%s/soap/rescue/%s", state, name);
    else if (home && *home)
        n = snprintf(out, cap, "%s/.local/state/soap/rescue/%s", home, name);
    else
        return -1;
    return n > 0 && (size_t)n < cap ? 0 : -1;
}

/* ---- writing ---------------------------------------------------------------------- */

static int write_all(int fd, const char *s, size_t len)
{
    while (len) {
        ssize_t n = write(fd, s, len);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return -1;
        s += n;
        len -= (size_t)n;
    }
    return 0;
}

static int save_one(const Buffer *b, int nth)
{
    char name[80], path[PATH_CAP];
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    snprintf(name, sizeof name, "%lld.%09ld-%ld-%d", (long long)t.tv_sec, t.tv_nsec, (long)getpid(),
             nth);
    if (rescue_path(path, sizeof path, name) < 0 || conf_make_parent_dirs(path) < 0)
        return -1;
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600); /* for your eyes only */
    if (fd < 0)
        return -1;
    int rc = write_all(fd, b->path, strlen(b->path));
    for (size_t i = 0; rc == 0 && i < b->nlines; i++) {
        rc = write_all(fd, "\n", 1);
        if (rc == 0)
            rc = write_all(fd, b->lines[i].s, b->lines[i].len);
    }
    if (close(fd) < 0)
        rc = -1;
    if (rc < 0)
        unlink(path);
    return rc;
}

int rescue_save_all(const SoapEditor *ed)
{
    size_t it = 0, seen = 0;
    int saved = 0;
    for (const Buffer *b; (b = layout_next_buffer(&ed->layout, &it));) {
        size_t before = 0, again = 0;
        for (const Buffer *o; before < it - 1 && (o = layout_next_buffer(&ed->layout, &before));)
            again |= o == b; /* it is in two windows */
        if (buffer_unsaved(b) && !again && save_one(b, (int)seen++) == 0)
            saved++;
    }
    return saved;
}

/* ---- finding ---------------------------------------------------------------------- */

typedef struct {
    char name[256];
    char path[PATH_CAP]; /* the file the text belongs to */
    size_t count;        /* all rescue files */
} Rescue;

/* The oldest rescue of `want`; without one (or NULL), the oldest of all. */
static int find_rescue(const char *want, Rescue *r)
{
    char dir[PATH_CAP], file[PATH_CAP];
    int exact = 0;
    memset(r, 0, sizeof *r);
    DIR *d = rescue_path(dir, sizeof dir, "") == 0 ? opendir(dir) : NULL;
    for (struct dirent *e; d && (e = readdir(d));) {
        char first[PATH_CAP];
        if (e->d_name[0] == '.' || rescue_path(file, sizeof file, e->d_name) < 0)
            continue;
        FILE *f = fopen(file, "r");
        int ok = f && fgets(first, sizeof first, f) && first[0] == '/';
        if (f)
            fclose(f);
        if (!ok)
            continue;
        r->count++;
        first[strcspn(first, "\n")] = '\0';
        int match = want && strcmp(first, want) == 0;
        if (match < exact || (match == exact && r->name[0] && strcmp(e->d_name, r->name) >= 0))
            continue;
        exact = match;
        snprintf(r->name, sizeof r->name, "%s", e->d_name);
        memcpy(r->path, first, sizeof first);
    }
    if (d)
        closedir(d);
    return !r->count ? 0 : exact ? 2 : 1;
}

static const char *current_path(const SoapEditor *ed)
{
    const Buffer *b = editor_buf(ed);
    return b && b->kind == BUF_FILE ? b->path : NULL;
}

void rescue_hint(SoapEditor *ed)
{
    Rescue r;
    int found = find_rescue(current_path(ed), &r);
    if (found == 2)
        editor_error(ed, "Unsaved edits to this file were rescued  ·  :recover loads them, "
                     ":recover! throws them away");
    else if (found && !current_path(ed))
        editor_error(ed, "Unsaved edits to %s were rescued  ·  :recover loads them",
                     editor_display_path(ed, r.path));
}

/* ---- :recover --------------------------------------------------------------------- */

static int load_into(SoapEditor *ed, Buffer *b, const char *file)
{
    char *text = conf_read_text(file); /* freed below */
    if (!text) {
        editor_error(ed, "Cannot read %s: %s", file, strerror(errno));
        return -1;
    }
    const char *body = strchr(text, '\n');
    Pos end = { b->nlines - 1, b->lines[b->nlines - 1].len };
    int rc = body && buffer_snapshot(b) == 0 &&
             buffer_delete_range(b, (Pos){ 0, 0 }, end) == 0 &&
             buffer_insert_text(b, (Pos){ 0, 0 }, body + 1, strlen(body + 1), NULL) == 0 ? 0 : -1;
    free(text);
    buffer_clamp(b, 0);
    if (rc < 0)
        editor_error(ed, "Cannot load the rescued text: out of memory");
    return rc;
}

int rescue_recover(SoapEditor *ed, int discard)
{
    Rescue r;
    char file[PATH_CAP];
    int found = find_rescue(current_path(ed), &r);
    if (!found || rescue_path(file, sizeof file, r.name) < 0) {
        editor_msg(ed, "Nothing to recover");
        return 0;
    }
    if (!discard) {
        if (found == 1 && editor_open(ed, r.path, 0) < 0)
            return -1;
        if (!editor_buf(ed) || load_into(ed, editor_buf(ed), file) < 0)
            return -1; /* the rescue file stays */
    }
    unlink(file);
    char more[64] = "";
    if (r.count > 1)
        snprintf(more, sizeof more, "  ·  %zu more: :recover again", r.count - 1);
    editor_msg(ed, "%s %s%s", editor_display_path(ed, r.path),
               discard ? "stays as it is: the rescued edits are gone"
                       : "has its unsaved edits back: :w keeps them, u undoes", more);
    return 0;
}
