/* editor_root.c — the folder each workspace works in (see editor_root.h). */
#define _XOPEN_SOURCE 700 /* realpath() is an XSI part of POSIX.1-2008 */
#include "editor_root.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "editor.h"
#include "editor_refresh.h"
#include "layout.h"
#include "tree.h"

const char *editor_root(const SoapEditor *ed)
{
    const Workspace *w = layout_ws(&ed->layout);
    return w && w->root ? w->root : ed->start_root;
}

/* Reopen the one Tree at `dir`, keeping dotfiles shown or hidden, and select
 * the focused file if it is in there. 0, or -1 with errno (tree unchanged). */
static int reopen(SoapEditor *ed, const char *dir)
{
    Tree t;
    if (tree_open(&t, dir) < 0)
        return -1;
    if (ed->tree.show_hidden) {
        t.show_hidden = 1;
        tree_refresh(&t);
    }
    tree_free(&ed->tree);
    ed->tree = t;
    const Buffer *b = editor_buf(ed);
    if (b && b->kind == BUF_FILE && b->path)
        tree_reveal(&ed->tree, b->path);
    editor_refresh_soon(ed); /* git's marks for the new folder */
    return 0;
}

int editor_root_sync(SoapEditor *ed)
{
    const char *want = editor_root(ed);
    const char *shown = ed->tree.root.path;
    if (!want || (shown && strcmp(want, shown) == 0))
        return 0;
    if (reopen(ed, want) == 0)
        return 1;
    Workspace *w = layout_ws(&ed->layout); /* gone from disk: back to the start */
    editor_error(ed, "Cannot open %s: %s  ·  back to %s", want, strerror(errno),
                 ed->start_root ? ed->start_root : "the start folder");
    if (w && w->root) {
        free(w->root);
        w->root = NULL;
        if (ed->start_root && (!shown || strcmp(ed->start_root, shown) != 0))
            reopen(ed, ed->start_root);
    }
    return 1;
}

int editor_root_set(SoapEditor *ed, const char *dir)
{
    Workspace *w = layout_ws(&ed->layout);
    if (!w)
        return -1;
    char *full = dir ? realpath(dir, NULL) : NULL; /* owned by the workspace below */
    if (dir && !full) {
        editor_error(ed, "Cannot open %s: %s", dir, strerror(errno));
        return -1;
    }
    if (full && ed->start_root && strcmp(full, ed->start_root) == 0) {
        free(full); /* the start folder is the default: no copy needed */
        full = NULL;
    }
    char *old = w->root;
    w->root = full;
    const char *want = editor_root(ed);
    if (want && reopen(ed, want) < 0) {
        editor_error(ed, "Cannot open %s: %s", want, strerror(errno));
        w->root = old;
        free(full);
        return -1;
    }
    free(old);
    editor_msg(ed, "Workspace %zu works in %s: sidebar, Ctrl+f, :grep, git and new "
               "terminals  ·  :cd - goes back", ed->layout.active + 1, want ? want : ".");
    return 0;
}
