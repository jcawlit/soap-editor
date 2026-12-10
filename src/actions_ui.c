/* actions_ui.c — key actions for the ':'/'/' prompt, search, focus, tabs,
 * workspaces and the sidebar tree. */
#include "actions.h"

#include <errno.h>
#include <string.h>

#include "commands.h"
#include "editor.h"
#include "search.h"

/* ---- search --------------------------------------------------------------------- */

static void search(TrimEditor *ed, int forward)
{
    Buffer *b = editor_buf(ed);
    if (!b)
        return;
    if (!ed->last_search[0]) {
        editor_error(ed, "No previous search");
        return;
    }
    Pos at;
    int r = search_next(b, ed->last_search, b->cur, forward, &at);
    if (r == SEARCH_NOT_FOUND) {
        editor_error(ed, "Pattern not found: %s", ed->last_search);
        return;
    }
    b->cur = at;
    if (r == SEARCH_WRAPPED)
        editor_msg(ed, "search hit %s, continuing at %s", forward ? "BOTTOM" : "TOP",
                   forward ? "TOP" : "BOTTOM");
    else
        editor_msg(ed, "/%s", ed->last_search);
}

void act_search_next(TrimEditor *ed) { search(ed, 1); }
void act_search_prev(TrimEditor *ed) { search(ed, 0); }

/* ---- the ':' and '/' prompt --------------------------------------------------------- */

static void open_prompt(TrimEditor *ed, Mode kind)
{
    ed->prompt_return = ed->mode == MODE_TREE ? MODE_TREE : MODE_NORMAL;
    ed->prompt_len = 0;
    ed->prompt[0] = '\0';
    ed->msg[0] = '\0';
    editor_set_mode(ed, kind);
}

void act_search_prompt(TrimEditor *ed)
{
    if (editor_buf(ed))
        open_prompt(ed, MODE_SEARCH);
}

void act_command_prompt(TrimEditor *ed) { open_prompt(ed, MODE_COMMAND); }

void act_prompt_cancel(TrimEditor *ed) { editor_set_mode(ed, ed->prompt_return); }

void act_prompt_submit(TrimEditor *ed)
{
    Mode kind = ed->mode;
    editor_set_mode(ed, ed->prompt_return); /* the command may change it again */
    if (kind == MODE_COMMAND) {
        commands_execute(ed, ed->prompt);
        return;
    }
    if (ed->prompt_len)
        memcpy(ed->last_search, ed->prompt, ed->prompt_len + 1);
    search(ed, 1);
}

void act_prompt_backspace(TrimEditor *ed)
{
    if (ed->prompt_len == 0) {
        act_prompt_cancel(ed);
        return;
    }
    do /* drop a whole UTF-8 sequence */
        ed->prompt_len--;
    while (ed->prompt_len > 0 && utf8_cont(ed->prompt[ed->prompt_len]));
    ed->prompt[ed->prompt_len] = '\0';
}

void act_prompt_key(TrimEditor *ed, int key)
{
    if (key < 32 || key == 127 || key > 255 || ed->prompt_len + 1 >= sizeof ed->prompt)
        return;
    ed->prompt[ed->prompt_len++] = (char)key;
    ed->prompt[ed->prompt_len] = '\0';
}

void act_quit_hint(TrimEditor *ed)
{
    editor_msg(ed, "Type :q to close a tab, :q! to discard changes");
}

/* ---- focus, tabs, workspaces -------------------------------------------------------- */

/* Ctrl+h: right pane → left pane → sidebar. */
void act_focus_left(TrimEditor *ed)
{
    Workspace *w = layout_ws(&ed->layout);
    if (ed->mode == MODE_TREE || !w)
        return;
    if (w->active > 0)
        layout_focus_pane(&ed->layout, w->active - 1);
    else if (ed->sidebar_visible)
        editor_set_mode(ed, MODE_TREE);
    if (ed->mode != MODE_TREE)
        editor_set_mode(ed, MODE_NORMAL);
}

/* Ctrl+l: sidebar → left pane → right pane. */
void act_focus_right(TrimEditor *ed)
{
    Workspace *w = layout_ws(&ed->layout);
    if (!w)
        return;
    if (ed->mode == MODE_TREE)
        layout_focus_pane(&ed->layout, 0);
    else if (w->active + 1 < w->npanes)
        layout_focus_pane(&ed->layout, w->active + 1);
    editor_set_mode(ed, MODE_NORMAL);
}

void act_toggle_sidebar(TrimEditor *ed)
{
    ed->sidebar_visible = !ed->sidebar_visible;
    if (!ed->sidebar_visible && ed->mode == MODE_TREE)
        editor_set_mode(ed, MODE_NORMAL);
}

void act_tab_next(TrimEditor *ed) { layout_cycle_tab(&ed->layout, 1); }
void act_tab_prev(TrimEditor *ed) { layout_cycle_tab(&ed->layout, -1); }

static void cycle_ws(TrimEditor *ed, int dir)
{
    layout_cycle_ws(&ed->layout, dir);
    if (ed->mode != MODE_TREE)
        editor_set_mode(ed, MODE_NORMAL);
    editor_msg(ed, "Workspace %zu of %zu", ed->layout.active + 1, ed->layout.nws);
}

void act_ws_next(TrimEditor *ed) { cycle_ws(ed, 1); }
void act_ws_prev(TrimEditor *ed) { cycle_ws(ed, -1); }

/* ---- sidebar tree --------------------------------------------------------------------- */

void act_tree_down(TrimEditor *ed) { tree_move(&ed->tree, 1); }
void act_tree_up(TrimEditor *ed) { tree_move(&ed->tree, -1); }

/* Enter: expand/collapse a directory, or open a file and focus it. */
void act_tree_open(TrimEditor *ed)
{
    TreeNode *n = tree_selected(&ed->tree);
    if (!n)
        return;
    if (n->is_dir) {
        if (tree_toggle(&ed->tree) < 0)
            editor_error(ed, "Cannot open %s: %s", n->name, strerror(errno));
        return;
    }
    if (editor_open(ed, n->path) == 0)
        editor_set_mode(ed, MODE_NORMAL);
}

void act_tree_toggle_hidden(TrimEditor *ed)
{
    tree_toggle_hidden(&ed->tree);
    editor_msg(ed, "Hidden files %s", ed->tree.show_hidden ? "shown" : "hidden");
}
