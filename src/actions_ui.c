/* actions_ui.c — key actions for the ':'/'/' prompt and the sidebar tree.
 * (Windows and workspaces: actions_focus.c.) */
#include "actions.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "ai.h"
#include "commands.h"
#include "complete.h"
#include "editor.h"
#include "editor_grep.h"
#include "editor_find.h"
#include "editor_git.h"
#include "editor_refresh.h"
#include "editor_root.h"
#include "history.h"

/* ---- the ':' and '/' prompt --------------------------------------------------------- */

void act_open_prompt(SoapEditor *ed, Mode kind)
{
    if (ed->mode == MODE_INSERT)
        act_insert_escape(ed);
    /* after a command given while typing into a terminal, typing goes on */
    ed->prompt_return = ed->mode == MODE_TREE || ed->mode == MODE_TERM ? ed->mode : MODE_NORMAL;
    ed->prompt_sel.on = kind == MODE_COMMAND &&
                        (ed->mode == MODE_VISUAL || ed->mode == MODE_VLINE);
    ed->prompt_sel.linewise = ed->mode == MODE_VLINE && ed->prompt_sel.on;
    complete_reset(ed);
    history_reset(ed);
    ed->prompt_len = 0;
    ed->prompt[0] = '\0';
    ed->msg[0] = '\0';
    editor_set_mode(ed, kind);
}

void act_command_prompt(SoapEditor *ed) { act_open_prompt(ed, MODE_COMMAND); }

void act_prompt_cancel(SoapEditor *ed)
{
    complete_reset(ed);
    if (ed->mode == MODE_SEARCH)
        search_cancel(ed);
    find_close(ed);
    ed->prompt_sel.on = 0;
    editor_set_mode(ed, ed->prompt_return);
}

void act_prompt_complete(SoapEditor *ed) { complete_prompt(ed, 1); }
void act_prompt_complete_back(SoapEditor *ed) { complete_prompt(ed, -1); }

void act_prompt_submit(SoapEditor *ed)
{
    Mode kind = ed->mode;
    complete_reset(ed);
    if (kind == MODE_SEARCH)
        search_cancel(ed); /* the search starts from there */
    history_add(&ed->hist[kind == MODE_COMMAND ? 0 : 1], ed->prompt);
    editor_set_mode(ed, ed->prompt_return); /* the command may change it again */
    if (kind == MODE_COMMAND) {
        View *v = layout_view(&ed->layout);
        if (v && ed->prompt_return == MODE_TERM)
            v->typing = 1; /* also if the command goes elsewhere: on the way back */
        commands_execute(ed, ed->prompt);
        ed->prompt_sel.on = 0;
        return;
    }
    if (ed->prompt_len)
        memcpy(ed->last_search, ed->prompt, ed->prompt_len + 1);
    act_search_next(ed);
}

/* The finder and the search follow what is typed. */
static void prompt_changed(SoapEditor *ed)
{
    search_preview(ed);
    if (ed->mode == MODE_FIND)
        find_update(ed);
}

void act_prompt_backspace(SoapEditor *ed)
{
    complete_reset(ed);
    if (ed->prompt_len == 0) {
        act_prompt_cancel(ed);
        return;
    }
    do /* drop a whole UTF-8 sequence */
        ed->prompt_len--;
    while (ed->prompt_len > 0 && utf8_cont(ed->prompt[ed->prompt_len]));
    ed->prompt[ed->prompt_len] = '\0';
    prompt_changed(ed);
}

void act_prompt_key(SoapEditor *ed, int key)
{
    if (key < 32 || key == 127 || key > 255 || ed->prompt_len + 1 >= sizeof ed->prompt)
        return;
    complete_reset(ed);
    ed->prompt[ed->prompt_len++] = (char)key;
    ed->prompt[ed->prompt_len] = '\0';
    prompt_changed(ed);
}

void act_quit_hint(SoapEditor *ed)
{
    if (ai_interrupt(ed) || grep_stop(ed))
        return;
    editor_msg(ed, "Type :q to close a window, :qa to quit soap (add ! to discard changes)");
}

/* ---- sidebar tree --------------------------------------------------------------------- */

static void sidebar_move(SoapEditor *ed, long delta)
{
    if (ed->git.show_changes)
        git_panel_move(ed, delta);
    else
        tree_move(&ed->tree, delta);
}

void act_tree_down(SoapEditor *ed) { sidebar_move(ed, 1); }
void act_tree_up(SoapEditor *ed) { sidebar_move(ed, -1); }

/* Enter in the list of changes: open the file. A deleted one has only a
 * diff to show; a folder is shown in the file tree. */
static void open_change(SoapEditor *ed)
{
    char path[4096];
    int is_dir;
    if (!sidebar_selection(ed, path, sizeof path, &is_dir))
        return;
    if (is_dir) {
        ed->git.show_changes = 0;
        tree_reveal(&ed->tree, path);
    } else if (access(path, F_OK) < 0) {
        act_git_diff(ed);
    } else if (editor_open(ed, path, 0) == 0) {
        editor_set_mode(ed, MODE_NORMAL);
    }
}

/* Enter: expand/collapse a directory, or open a file and focus it. */
void act_tree_open(SoapEditor *ed)
{
    if (ed->git.show_changes) {
        open_change(ed);
        return;
    }
    TreeNode *n = tree_selected(&ed->tree);
    if (!n)
        return;
    if (n->is_dir) {
        if (tree_toggle(&ed->tree) < 0)
            editor_error(ed, "Cannot open %s: %s", n->name, strerror(errno));
        return;
    }
    if (editor_open(ed, n->path, 0) == 0)
        editor_set_mode(ed, MODE_NORMAL);
}

void act_tree_toggle_hidden(SoapEditor *ed)
{
    if (ed->git.show_changes) {
        editor_msg(ed, "The list of changes always shows dotfiles");
        return;
    }
    tree_toggle_hidden(&ed->tree);
    editor_msg(ed, "Hidden files %s", ed->tree.show_hidden ? "shown" : "hidden");
}

/* ---- the workspace's folder (editor_root.c) ------------------------------------- */

/* C: the selected folder (a file's own folder) becomes this workspace's root. */
void act_tree_root(SoapEditor *ed)
{
    const TreeNode *n = tree_selected(&ed->tree);
    char dir[4096];
    if (!n || (size_t)snprintf(dir, sizeof dir, "%s", n->path) >= sizeof dir)
        return; /* copied: reopening the tree frees n */
    char *slash = n->is_dir ? NULL : strrchr(dir, '/');
    if (slash)
        slash[slash == dir ? 1 : 0] = '\0';
    editor_root_set(ed, dir);
}

/* -: one folder up, with the folder you came from selected. */
void act_tree_root_up(SoapEditor *ed)
{
    char was[4096], up[4100];
    if (!ed->tree.root.path ||
        (size_t)snprintf(was, sizeof was, "%s", ed->tree.root.path) >= sizeof was)
        return;
    snprintf(up, sizeof up, "%s/..", was);
    if (editor_root_set(ed, up) == 0)
        tree_select_path(&ed->tree, was);
}
