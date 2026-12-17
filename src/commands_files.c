/* commands_files.c — file management without a terminal: :create, :rename,
 * :delete, and the sidebar keys that fill them in (a, r, d; R rescans).
 *
 * The sidebar keys only type the command into the ':' prompt, with the
 * selected path filled in, so you can read and edit it before Enter.
 */
#include "commands.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "actions.h"
#include "editor.h"
#include "editor_find.h"
#include "editor_git.h"
#include "editor_paths.h"
#include "editor_refresh.h"
#include "runner.h"

/* "a/b/c": make a, a/b and a/b/c (it is fine if they exist). */
static int make_dirs(const char *path)
{
    char p[4096];
    size_t n = (size_t)snprintf(p, sizeof p, "%s", path);
    if (n >= sizeof p) {
        errno = ENAMETOOLONG;
        return -1;
    }
    for (size_t i = 1; i <= n; i++) {
        if (p[i] != '/' && p[i] != '\0')
            continue;
        char c = p[i];
        p[i] = '\0';
        if (mkdir(p, 0755) < 0 && errno != EEXIST)
            return -1;
        p[i] = c;
    }
    return 0;
}

/* Show the change in the sidebar and select `path` there. */
static void refresh_tree(SoapEditor *ed, const char *path)
{
    editor_refresh_soon(ed);
    tree_rescan(&ed->tree);
    char *full = path ? layout_normalize_path(path) : NULL; /* owned here */
    if (full)
        tree_reveal(&ed->tree, full);
    free(full);
}

/* The one argument as a full path, with trailing spaces dropped. */
static int one_arg(SoapEditor *ed, const CmdArgs *a, const char *usage, PathUse use, char *out,
                   size_t cap)
{
    char typed[SOAP_PROMPT_MAX];
    size_t n = strlen(a->args);
    while (n && a->args[n - 1] == ' ')
        n--;
    if (n == 0 || n >= sizeof typed) {
        editor_error(ed, "Usage: %s", usage);
        return -1;
    }
    snprintf(typed, sizeof typed, "%.*s", (int)n, a->args);
    return path_resolve(ed, typed, use, out, cap);
}

/* :create path — a new empty file (folders on the way are made too);
 * a path ending in / makes a folder. */
int cmd_create(SoapEditor *ed, const CmdArgs *a)
{
    char path[4096];
    if (one_arg(ed, a, ":create path/file  or  :create path/folder/", PATH_NEW, path,
                sizeof path) < 0)
        return -1;
    size_t n = strlen(path);
    int dir = path[n - 1] == '/';
    char *slash = strrchr(path, '/');
    int rc = 0;
    if (dir) {
        rc = make_dirs(path);
    } else {
        if (slash && slash != path) {
            *slash = '\0';
            rc = make_dirs(path);
            *slash = '/';
        }
        int fd = rc == 0 ? open(path, O_WRONLY | O_CREAT | O_EXCL, 0644) : -1;
        if (fd < 0)
            rc = -1;
        else
            close(fd);
    }
    if (rc < 0) {
        editor_error(ed, "Cannot create %s: %s", editor_display_path(ed, path), strerror(errno));
        return -1;
    }
    refresh_tree(ed, path);
    editor_msg(ed, "Created %s", editor_display_path(ed, path));
    return 0;
}

/* After a rename, open windows and parked buffers follow the file (or every file in a folder). */
static void rename_buffers(SoapEditor *ed, const char *from, const char *to)
{
    size_t flen = strlen(from);
    size_t it = 0;
    for (Buffer *b; (b = layout_next_buffer(&ed->layout, &it));) {
        if (b->kind != BUF_FILE || strncmp(b->path, from, flen) != 0 ||
            (b->path[flen] != '\0' && b->path[flen] != '/'))
            continue;
        size_t n = strlen(to) + strlen(b->path + flen) + 1;
        char *np = malloc(n);
        if (np) {
            snprintf(np, n, "%s%s", to, b->path + flen);
            buffer_set_path(b, np);
        }
        free(np);
    }
}

/* The new name is relative to the same folder the old one was found in. */
static int rename_target(SoapEditor *ed, const char *typed_old, const char *old,
                         const char *typed_new, char *out, size_t cap)
{
    size_t on = strlen(old), tn = strlen(typed_old);
    if (typed_old[0] == '/' || typed_old[0] == '~' || typed_new[0] == '/' ||
        typed_new[0] == '~' || on < tn)
        return path_resolve(ed, typed_new, PATH_NEW, out, cap);
    if ((size_t)snprintf(out, cap, "%.*s%s", (int)(on - tn), old, typed_new) < cap)
        return 0;
    editor_error(ed, "That path is too long");
    return -1;
}

/* :rename old new — rename or move a file or folder. */
int cmd_rename(SoapEditor *ed, const CmdArgs *a)
{
    char **argv;
    size_t argc;
    if (runner_split_args(a->args, &argv, &argc) < 0 || argc != 2) {
        if (argv)
            runner_free_args(argv);
        editor_error(ed, "Usage: :rename old new  (quote names with spaces)");
        return -1;
    }
    struct stat st;
    char old[4096], new[4096];
    int rc = -1, ok = path_resolve(ed, argv[0], PATH_EXISTING, old, sizeof old) == 0 &&
                      rename_target(ed, argv[0], old, argv[1], new, sizeof new) == 0;
    runner_free_args(argv);
    if (!ok)
        return -1;
    char *from = layout_normalize_path(old); /* owned here */
    if (stat(new, &st) == 0)
        editor_error(ed, "%s already exists", editor_display_path(ed, new));
    else if (rename(old, new) < 0)
        editor_error(ed, "Cannot rename %s: %s", editor_display_path(ed, old), strerror(errno));
    else
        rc = 0;
    char *to = rc == 0 ? layout_normalize_path(new) : NULL; /* owned here */
    if (from && to)
        rename_buffers(ed, from, to);
    if (rc == 0) {
        refresh_tree(ed, new);
        editor_msg(ed, "Renamed %s -> %s", editor_display_path(ed, old),
                   editor_display_path(ed, new));
    }
    free(from);
    free(to);
    return rc;
}

/* :delete path — a file, or an empty folder (never a whole tree). */
int cmd_delete(SoapEditor *ed, const CmdArgs *a)
{
    char path[4096];
    struct stat st;
    if (one_arg(ed, a, ":delete path", PATH_EXISTING, path, sizeof path) < 0)
        return -1;
    size_t n = strlen(path);
    while (n > 1 && path[n - 1] == '/')
        path[--n] = '\0';
    if (lstat(path, &st) < 0 || (S_ISDIR(st.st_mode) ? rmdir(path) : unlink(path)) < 0) {
        if (errno == ENOTEMPTY || errno == EEXIST)
            editor_error(ed, "%s is not empty: delete what is inside first",
                         editor_display_path(ed, path));
        else
            editor_error(ed, "Cannot delete %s: %s", editor_display_path(ed, path), strerror(errno));
        return -1;
    }
    char *full = layout_normalize_path(path); /* owned here */
    Buffer *open_buf = full ? layout_find_buffer(&ed->layout, full) : NULL;
    free(full);
    const char *kept = !open_buf ? "" : layout_is_parked(&ed->layout, open_buf)
                           ? "  ·  accepted edits are kept: :wa writes it again, :e then :q! drops them"
                           : "  ·  still open: :q! closes it";
    if (open_buf)
        open_buf->dirty = open_buf->disk_warned = 1; /* :w would bring it back */
    refresh_tree(ed, NULL);
    editor_msg(ed, "Deleted %s%s", editor_display_path(ed, path), kept);
    return 0;
}

/* ---- sidebar keys -------------------------------------------------------------------- */

/* Open the ':' prompt with "cmd path tail" filled in, ready to edit. */
static void prefill(SoapEditor *ed, const char *cmd, const char *path, const char *tail)
{
    act_command_prompt(ed);
    const char *quote = strchr(path, ' ') ? "\"" : "";
    snprintf(ed->prompt, sizeof ed->prompt, "%s %s%s%s%s", cmd, quote, path, quote, tail);
    ed->prompt_len = strlen(ed->prompt);
}

/* The selection's path as shown to the user, in `buf`; NULL if there is none. */
static const char *selected_path(SoapEditor *ed, char *buf, size_t cap)
{
    return sidebar_selection(ed, buf, cap, NULL) ? editor_display_path(ed, buf) : NULL;
}

/* a: create next to the selection (inside it, for an open folder). */
void act_tree_create(SoapEditor *ed)
{
    const TreeNode *n = ed->git.show_changes ? NULL : tree_selected(&ed->tree);
    char path[4096], dir[4096] = "";
    const char *p = selected_path(ed, path, sizeof path);
    if (p) {
        snprintf(dir, sizeof dir, "%s", p);
        char *slash = strrchr(dir, '/');
        if (n && n->is_dir && n->expanded)
            strncat(dir, "/", sizeof dir - strlen(dir) - 1);
        else if (slash)
            slash[1] = '\0';
        else
            dir[0] = '\0';
    }
    act_command_prompt(ed);
    snprintf(ed->prompt, sizeof ed->prompt, "create %.*s", SOAP_PROMPT_MAX - 8, dir);
    ed->prompt_len = strlen(ed->prompt); /* type a name; end with / for a folder */
}

void act_tree_rename(SoapEditor *ed)
{
    char path[4096], both[SOAP_PROMPT_MAX];
    const char *p = selected_path(ed, path, sizeof path);
    if (!p)
        return;
    const char *quote = strchr(p, ' ') ? "\"" : "";
    snprintf(both, sizeof both, " %s%s%s", quote, p, quote);
    prefill(ed, "rename", p, both);
}

void act_tree_delete(SoapEditor *ed)
{
    char path[4096];
    const char *p = selected_path(ed, path, sizeof path);
    if (p)
        prefill(ed, "delete", p, "");
}

void act_tree_rescan(SoapEditor *ed)
{
    editor_refresh_soon(ed);
    if (tree_rescan(&ed->tree) < 0)
        editor_error(ed, "Cannot read a folder: %s", strerror(errno));
    else
        editor_msg(ed, "Sidebar reread from disk");
}

/* :find [text] — the file finder, with `text` already typed. */
int cmd_find(SoapEditor *ed, const CmdArgs *a) { return find_open(ed, a->args); }
