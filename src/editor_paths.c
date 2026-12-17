/* editor_paths.c — typed paths are relative to the window. See editor_paths.h. */
#include "editor_paths.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "editor.h"
#include "editor_term.h"

static int is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* Cut "/a/b" to "/a" (and "/a" to "/"). */
static void to_parent(char *path)
{
    char *slash = strrchr(path, '/');
    if (slash)
        slash[slash == path ? 1 : 0] = '\0';
}

int window_dir(const SoapEditor *ed, char *out, size_t cap)
{
    const View *v = layout_view(&ed->layout);
    if (editor_sidebar_focused(ed) || !v)
        return 0;
    if (v->term) { /* Linux: the shell's current folder */
        char link[64];
        snprintf(link, sizeof link, "/proc/%ld/cwd", (long)v->term->pid);
        ssize_t n = v->term->pid > 0 ? readlink(link, out, cap - 1) : -1;
        out[n > 0 ? n : 0] = '\0';
    } else if (v->buf->kind == BUF_FILE) {
        if ((size_t)snprintf(out, cap, "%s", v->buf->path) >= cap)
            return 0;
        to_parent(out);
    } else {
        return 0;
    }
    return is_dir(out);
}

int path_base(const SoapEditor *ed, int second, char *out, size_t cap)
{
    int has = window_dir(ed, out, cap);
    if (has && !second)
        return 1;
    if (!has && second)
        return 0;
    const Workspace *w = layout_ws(&ed->layout); /* its own root, else where soap started */
    const char *base = w && w->root ? w->root : ed->cwd ? ed->cwd : ".";
    return (size_t)snprintf(out, cap, "%s", base) < cap;
}

/* Is dir/typed a good place for this use? */
static int fits(const char *full, PathUse use)
{
    char dir[4096];
    struct stat st;
    if (use == PATH_EXISTING)
        return lstat(full, &st) == 0;
    snprintf(dir, sizeof dir, "%s", full);
    size_t n = strlen(dir);
    while (n > 1 && dir[n - 1] == '/')
        dir[--n] = '\0';
    to_parent(dir);
    return is_dir(dir);
}

int path_resolve(SoapEditor *ed, const char *typed, PathUse use, char *out, size_t cap)
{
    char base[2][4096];
    int n = path_base(ed, 0, base[0], sizeof base[0]);
    n += path_base(ed, 1, base[n], sizeof base[0]);
    const char *home = getenv("HOME");
    int len = -1;
    if (typed[0] == '/')
        len = snprintf(out, cap, "%s", typed);
    else if (home && typed[0] == '~' && (typed[1] == '/' || !typed[1]))
        len = snprintf(out, cap, "%s%s", home, typed + 1);
    /* First where it exists; a new file goes where its folder exists. */
    for (int pass = use == PATH_NEW; len < 0 && pass < 2; pass++)
        for (int i = 0; i < n; i++) {
            len = snprintf(out, cap, "%s/%s", base[i], typed);
            if (len > 0 && (size_t)len < cap && fits(out, pass ? PATH_NEW : PATH_EXISTING))
                return 0;
            len = -1;
        }
    if (len < 0 && n)
        len = snprintf(out, cap, "%s/%s", base[0], typed);
    if (len > 0 && (size_t)len < cap)
        return 0;
    editor_error(ed, "That path is too long");
    return -1;
}
