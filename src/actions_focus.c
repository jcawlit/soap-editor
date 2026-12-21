/* actions_focus.c — key actions for windows and workspaces: going to one,
 * moving, resizing and zooming it, the sidebar. Going to a window always ends
 * in NORMAL, on a terminal too: i types. */
#include "actions.h"

#include "editor.h"
#include "editor_refresh.h"
#include "editor_term.h"

/* ---- leaving a window and coming back ---------------------------------------------- */

/* Call before the focus moves; from the sidebar the window was left already. */
void focus_leave(SoapEditor *ed)
{
    ed->repeat.off = 1; /* a change that wanders off is not one for "." */
    if (ed->mode == MODE_INSERT)
        act_insert_escape(ed);
    layout_sync(&ed->layout);
    ed->snap_pending = 0;
}

/* Call once the focus is there. */
void focus_arrive(SoapEditor *ed) { editor_set_mode(ed, MODE_NORMAL); }

void focus_track(SoapEditor *ed)
{
    Pane *p = layout_pane(&ed->layout);
    if (!p)
        return;
    if (!p->id)
        p->id = ++ed->win_ids;
    if (p->id != ed->win_now) {
        ed->win_last = ed->win_now;
        ed->win_now = p->id;
    }
}

void focus_close(SoapEditor *ed)
{
    unsigned long back = ed->win_last;
    if (editor_close_view(ed, 1) < 0 || ed->quit)
        return;
    const Workspace *w = layout_ws(&ed->layout);
    for (size_t i = 0; w && back && i < w->npanes; i++) {
        if (w->panes[i].id != back)
            continue;
        layout_focus_pane(&ed->layout, i);
        focus_arrive(ed);
        return;
    }
}

/* ---- focus ----------------------------------------------------------------------------- */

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

/* Alt+h/j/k/l, Ctrl+h/j/k/l: go to the window in that direction. The sidebar is
 * a window too. Going anywhere from a zoomed window shows all of them again. */
static void focus_dir(SoapEditor *ed, int dx, int dy)
{
    Window w[1 + LAYOUT_MAX_PANES];
    Workspace *ws = layout_ws(&ed->layout);
    int zoom = ws && ws->zoom;
    if (zoom)
        ws->zoom = 0;
    size_t n = windows(ed, w), from = n;
    for (size_t i = 0; i < n; i++)
        if (w[i].pane == (ed->mode == MODE_TREE ? -1 : (int)(ws ? ws->active : 0)))
            from = i;
    int to = from < n ? neighbor(w, n, from, dx, dy) : -1;
    if (to < 0) {
        if (zoom)
            ws->zoom = 1;
        return;
    }
    focus_leave(ed);
    if (w[to].pane < 0) {
        editor_set_mode(ed, MODE_TREE);
        return;
    }
    layout_focus_pane(&ed->layout, (size_t)w[to].pane);
    focus_arrive(ed);
}

/* Alt+Shift+h/j/k/l: move the focused window; the others close up around it. */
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
    Workspace *w = layout_ws(&ed->layout);
    ed->sidebar_visible = (w && w->zoom) || !ed->sidebar_visible; /* zoom had hidden it */
    if (w)
        w->zoom = 0;
    if (ed->sidebar_visible)
        editor_refresh_soon(ed); /* git is not asked while it is hidden */
    if (!ed->sidebar_visible && ed->mode == MODE_TREE)
        editor_set_mode(ed, MODE_NORMAL);
}

/* window_next / window_prev: in reading order. */
static void cycle_window(SoapEditor *ed, int dir)
{
    const Workspace *w = layout_ws(&ed->layout);
    if (ed->mode != MODE_TREE && (!w || w->npanes < 2))
        return; /* nowhere to go: the mode stays */
    focus_leave(ed);
    if (ed->mode != MODE_TREE) /* from the sidebar: into the windows */
        layout_cycle_pane(&ed->layout, dir);
    focus_arrive(ed);
}

void act_window_next(SoapEditor *ed) { cycle_window(ed, 1); }
void act_window_prev(SoapEditor *ed) { cycle_window(ed, -1); }

/* Alt+o: the window before this one, wherever it is now. */
void act_window_last(SoapEditor *ed)
{
    Layout *L = &ed->layout;
    if (ed->mode == MODE_TREE) { /* the sidebar is no window to come back to */
        focus_arrive(ed);
        return;
    }
    for (size_t w = 0; w < L->nws; w++)
        for (size_t p = 0; p < L->ws[w].npanes; p++)
            if (ed->win_last && L->ws[w].panes[p].id == ed->win_last) {
                focus_leave(ed);
                layout_focus_at(L, w, p);
                focus_arrive(ed);
                return;
            }
    editor_msg(ed, "No other window to go back to");
}

/* Alt+z. The arrangement is kept, and comes back with the next Alt+z. */
void act_zoom(SoapEditor *ed)
{
    Workspace *w = layout_ws(&ed->layout);
    if (!w)
        return;
    if (ed->mode == MODE_TREE)
        focus_arrive(ed);
    ed->repeat.off = 1;
    w->zoom = !w->zoom;
    editor_msg(ed, w->zoom ? "Zoomed  ·  the same key shows all windows again" : "All windows");
}

/* ---- workspaces -------------------------------------------------------------------------- */

static void cycle_ws(SoapEditor *ed, int dir)
{
    if (ed->layout.nws < 2) { /* nowhere to go: the mode stays */
        editor_msg(ed, "Workspace 1 of 1");
        return;
    }
    focus_leave(ed);
    layout_cycle_ws(&ed->layout, dir);
    if (ed->mode != MODE_TREE || layout_ws(&ed->layout)->zoom) /* zoom hides the sidebar */
        focus_arrive(ed);
    editor_msg(ed, "Workspace %zu of %zu", ed->layout.active + 1, ed->layout.nws);
}

void act_ws_next(SoapEditor *ed) { cycle_ws(ed, 1); }
void act_ws_prev(SoapEditor *ed) { cycle_ws(ed, -1); }

int focus_workspace(SoapEditor *ed, size_t n)
{
    Layout *L = &ed->layout;
    if (n < 1 || n > L->nws) {
        editor_error(ed, "No workspace %zu (there %s %zu)", n, L->nws == 1 ? "is" : "are", L->nws);
        return -1;
    }
    if (n - 1 == L->active && ed->mode != MODE_TREE)
        return 0; /* here already: the mode stays */
    focus_leave(ed);
    layout_focus_at(L, n - 1, L->ws[n - 1].active);
    focus_arrive(ed);
    return 0;
}

void act_ws_1(SoapEditor *ed) { focus_workspace(ed, 1); }
void act_ws_2(SoapEditor *ed) { focus_workspace(ed, 2); }
void act_ws_3(SoapEditor *ed) { focus_workspace(ed, 3); }
void act_ws_4(SoapEditor *ed) { focus_workspace(ed, 4); }
void act_ws_5(SoapEditor *ed) { focus_workspace(ed, 5); }
void act_ws_6(SoapEditor *ed) { focus_workspace(ed, 6); }
void act_ws_7(SoapEditor *ed) { focus_workspace(ed, 7); }
void act_ws_8(SoapEditor *ed) { focus_workspace(ed, 8); }
void act_ws_9(SoapEditor *ed) { focus_workspace(ed, 9); }

void act_ws_new(SoapEditor *ed)
{
    focus_leave(ed);
    if (layout_tabnew(&ed->layout) < 0) {
        editor_error(ed, "At most %d workspaces", LAYOUT_MAX_WORKSPACES);
        return;
    }
    focus_track(ed);
    focus_arrive(ed);
    editor_msg(ed, "Workspace %zu  ·  Ctrl+f files, Ctrl+t terminal, :vibe agent",
               ed->layout.active + 1);
}
