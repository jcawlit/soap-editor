/* actions_ui.c — key actions for the ':'/'/' prompt, focus, tabs,
 * workspaces and the sidebar tree. */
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
    ed->prompt_return = ed->mode == MODE_TREE ? MODE_TREE : MODE_NORMAL;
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

/* ---- focus, tabs, workspaces -------------------------------------------------------- */

/* A window on screen: the sidebar (pane -1) or a pane. */
typedef struct {
    int x, y, w, h, pane;
} Window;

static size_t windows(const SoapEditor *ed, Window *out)
{
    Geometry g;
    size_t n = 0;
    editor_geometry(ed, &g);
    if (g.sidebar_w)
        out[n++] = (Window){ 1, g.body_top, g.sidebar_w, g.body_rows, -1 };
    for (int p = 0; p < g.npanes; p++)
        out[n++] = (Window){ g.pane_x[p], g.pane_y[p], g.pane_w[p], g.pane_h[p], p };
    return n;
}

/* Nearest window wholly on the (dx, dy) side of `from` that overlaps it on
 * the other axis; -1 if there is none. Works for any tiling of rectangles. */
static int neighbor(const Window *w, size_t n, size_t from, int dx, int dy)
{
    const Window *f = &w[from];
    int best = -1, best_gap = 0;
    for (size_t i = 0; i < n; i++) {
        const Window *c = &w[i];
        int gap = dx < 0 ? f->x - (c->x + c->w) : dx > 0 ? c->x - (f->x + f->w)
                : dy < 0 ? f->y - (c->y + c->h) : c->y - (f->y + f->h);
        int overlap = dx ? c->y < f->y + f->h && f->y < c->y + c->h
                         : c->x < f->x + f->w && f->x < c->x + c->w;
        if (i != from && gap >= 0 && overlap && (best < 0 || gap < best_gap)) {
            best = (int)i;
            best_gap = gap;
        }
    }
    return best;
}

/* Ctrl+h/j/k/l: move focus to the window in that direction. The sidebar is
 * a window too; landing on a terminal tab types into it (editor_term_sync). */
static void focus_dir(SoapEditor *ed, int dx, int dy)
{
    Window w[1 + LAYOUT_MAX_PANES];
    size_t n = windows(ed, w), from = n;
    const Workspace *ws = layout_ws(&ed->layout);
    for (size_t i = 0; i < n; i++)
        if (w[i].pane == (ed->mode == MODE_TREE ? -1 : (int)(ws ? ws->active : 0)))
            from = i;
    int to = from < n ? neighbor(w, n, from, dx, dy) : -1;
    if (to < 0)
        return;
    if (w[to].pane < 0) {
        editor_set_mode(ed, MODE_TREE);
        return;
    }
    layout_focus_pane(&ed->layout, (size_t)w[to].pane);
    editor_set_mode(ed, MODE_NORMAL);
}

/* Alt+h/j/k/l: move the focused window; the others close up around it. */
static void move_window(SoapEditor *ed, int dx, int dy)
{
    Workspace *w = layout_ws(&ed->layout);
    if (ed->mode == MODE_TREE || !w || w->npanes < 2)
        return;
    layout_sync(&ed->layout);
    if (tile_move(w, dx, dy) < 0)
        editor_msg(ed, "The window cannot go further that way");
}

/* < > + - : resize the focused window; g= makes them all equal. */
static void resize_window(SoapEditor *ed, int dx, int dy)
{
    Workspace *w = layout_ws(&ed->layout);
    if (ed->mode == MODE_TREE || !w)
        return;
    if (tile_resize(w, dx, dy) < 0)
        editor_msg(ed, dx ? "No window beside this one to trade width with, or at the limit"
                          : "No window above or below to trade height with, or at the limit");
}

void act_move_left(SoapEditor *ed)  { move_window(ed, -1, 0); }
void act_move_right(SoapEditor *ed) { move_window(ed, 1, 0); }
void act_move_up(SoapEditor *ed)    { move_window(ed, 0, -1); }
void act_move_down(SoapEditor *ed)  { move_window(ed, 0, 1); }
void act_wider(SoapEditor *ed)      { resize_window(ed, 1, 0); }
void act_narrower(SoapEditor *ed)   { resize_window(ed, -1, 0); }
void act_taller(SoapEditor *ed)     { resize_window(ed, 0, 1); }
void act_shorter(SoapEditor *ed)    { resize_window(ed, 0, -1); }

void act_equalize(SoapEditor *ed)
{
    Workspace *w = layout_ws(&ed->layout);
    if (w)
        tile_equalize(w);
}

void act_focus_left(SoapEditor *ed)  { focus_dir(ed, -1, 0); }
void act_focus_right(SoapEditor *ed) { focus_dir(ed, 1, 0); }
void act_focus_up(SoapEditor *ed)    { focus_dir(ed, 0, -1); }
void act_focus_down(SoapEditor *ed)  { focus_dir(ed, 0, 1); }

void act_toggle_sidebar(SoapEditor *ed)
{
    ed->sidebar_visible = !ed->sidebar_visible;
    if (ed->sidebar_visible)
        editor_refresh_soon(ed); /* git is not asked while it is hidden */
    if (!ed->sidebar_visible && ed->mode == MODE_TREE)
        editor_set_mode(ed, MODE_NORMAL);
}

/* Tab / S-Tab: the next / previous window, in reading order. */
static void cycle_window(SoapEditor *ed, int dir)
{
    if (ed->mode == MODE_TREE)
        editor_set_mode(ed, MODE_NORMAL); /* from the sidebar: into the windows */
    else
        layout_cycle_pane(&ed->layout, dir);
}

void act_window_next(SoapEditor *ed) { cycle_window(ed, 1); }
void act_window_prev(SoapEditor *ed) { cycle_window(ed, -1); }

static void cycle_ws(SoapEditor *ed, int dir)
{
    layout_cycle_ws(&ed->layout, dir);
    if (ed->mode != MODE_TREE)
        editor_set_mode(ed, MODE_NORMAL);
    editor_msg(ed, "Workspace %zu of %zu", ed->layout.active + 1, ed->layout.nws);
}

void act_ws_next(SoapEditor *ed) { cycle_ws(ed, 1); }
void act_ws_prev(SoapEditor *ed) { cycle_ws(ed, -1); }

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
