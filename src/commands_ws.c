/* commands_ws.c — :workspace (:ws) and its subcommands:
 *
 *   :ws                 where am I, and the subcommands
 *   :ws rename NAME     name this workspace (shown in the top bar); :ws rn
 *   :ws new [NAME]      a new workspace
 *   :ws N               go to workspace N
 *   :ws close           close this workspace and everything in it
 *   :cd [DIR | -]       the folder this workspace works in (editor_root.c)
 */
#include "commands.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "editor.h"
#include "editor_paths.h"
#include "editor_root.h"

static void set_name(Workspace *w, const char *name)
{
    snprintf(w->name, sizeof w->name, "%s", name);
    size_t n = strlen(w->name);
    while (n && w->name[n - 1] == ' ')
        w->name[--n] = '\0';
}

/* Unsaved buffer that would be lost with workspace w (shown nowhere else). */
static const Buffer *unsaved_only_here(const Workspace *w)
{
    for (size_t p = 0; p < w->npanes; p++) {
        const Buffer *b = w->panes[p].view.buf;
        int here = 0;
        if (!b || !b->dirty)
            continue;
        for (size_t q = 0; q < w->npanes; q++)
            here += w->panes[q].view.buf == b;
        if (here >= b->refs)
            return b;
    }
    return NULL;
}

static int ws_close(SoapEditor *ed)
{
    Layout *L = &ed->layout;
    const Buffer *b = unsaved_only_here(layout_ws(L));
    if (L->nws < 2) {
        editor_error(ed, "This is the only workspace (:qa quits soap)");
        return -1;
    }
    if (b) {
        editor_error(ed, "Unsaved changes in %s (:w it, or :q! that window first)",
                     editor_display_path(ed, b->path));
        return -1;
    }
    size_t before = L->nws;
    while (L->nws == before)
        if (layout_close_view(L, 1) != CLOSE_OK)
            break;
    editor_set_mode(ed, MODE_NORMAL);
    editor_msg(ed, "Workspace closed");
    return 0;
}

static int ws_new(SoapEditor *ed, const char *name)
{
    if (layout_tabnew(&ed->layout) < 0) {
        editor_error(ed, "At most %d workspaces", LAYOUT_MAX_WORKSPACES);
        return -1;
    }
    set_name(layout_ws(&ed->layout), name);
    editor_set_mode(ed, MODE_NORMAL);
    editor_msg(ed, "Workspace %zu  ·  :e <path> or pick a file in the sidebar",
               ed->layout.active + 1);
    return 0;
}

static int ws_goto(SoapEditor *ed, const char *num)
{
    Layout *L = &ed->layout;
    size_t n = strtoul(num, NULL, 10);
    if (n < 1 || n > L->nws) {
        editor_error(ed, "No workspace %s (there are %zu)", num, L->nws);
        return -1;
    }
    while (L->active != n - 1)
        layout_cycle_ws(L, 1);
    editor_set_mode(ed, MODE_NORMAL);
    return 0;
}

/* Split "word rest" into the subcommand and its argument. */
static void split_word(const char *args, char *word, size_t cap, const char **rest)
{
    size_t n = 0;
    while (*args && *args != ' ' && n + 1 < cap)
        word[n++] = *args++;
    word[n] = '\0';
    while (*args == ' ')
        args++;
    *rest = args;
}

int cmd_workspace(SoapEditor *ed, const CmdArgs *a)
{
    char sub[16];
    const char *rest;
    split_word(a->args, sub, sizeof sub, &rest);
    Workspace *w = layout_ws(&ed->layout);
    if (!sub[0]) {
        const char *root = editor_root(ed);
        editor_msg(ed, "Workspace %zu of %zu%s%s%s, in %s  ·  :ws rename NAME, new [NAME], N, "
                   "close  ·  :cd DIR", ed->layout.active + 1, ed->layout.nws,
                   w->name[0] ? " \"" : "", w->name, w->name[0] ? "\"" : "", root ? root : ".");
        return 0;
    }
    if (strcmp(sub, "rename") == 0 || strcmp(sub, "rn") == 0) {
        set_name(w, rest);
        editor_msg(ed, rest[0] ? "Workspace renamed" : "Workspace name cleared");
        return 0;
    }
    if (strcmp(sub, "new") == 0)
        return ws_new(ed, rest);
    if (strcmp(sub, "close") == 0)
        return ws_close(ed);
    if (isdigit((unsigned char)sub[0]))
        return ws_goto(ed, sub);
    editor_error(ed, "Unknown :ws %s  ·  try rename NAME, new [NAME], N, close", sub);
    return -1;
}

/* :cd DIR: this workspace works in DIR (relative to the focused window's
 * folder). :cd alone: where the focused terminal's shell is, or the focused
 * file's folder. :cd -: back to the folder soap started in. */
int cmd_cd(SoapEditor *ed, const CmdArgs *a)
{
    char dir[4096];
    if (strcmp(a->args, "-") == 0)
        return editor_root_set(ed, NULL);
    if (a->args[0])
        return path_resolve(ed, a->args, PATH_EXISTING, dir, sizeof dir) < 0
                   ? -1 : editor_root_set(ed, dir);
    if (!window_dir(ed, dir, sizeof dir)) {
        editor_error(ed, ":cd alone works on a terminal or a file  ·  :cd DIR, :cd - goes back");
        return -1;
    }
    return editor_root_set(ed, dir);
}
