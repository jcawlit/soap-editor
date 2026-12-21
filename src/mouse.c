/* mouse.c — pane-confined mouse selection, clickable workspaces/sidebar and wheel scroll.
 * Pure editor state + geometry maths; terminal decoding lives in term.c. */
#include "mouse.h"

#include <stdint.h>
#include <stdio.h>

#include "actions.h"
#include "editor.h"
#include "editor_alert.h"
#include "editor_term.h"
#include "render.h"
#include "wrap.h"

#define WHEEL_LINES 3

static int clamp_int(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* Pane index whose rectangle holds (row, col), or -1. */
static int pane_at(const Geometry *g, int row, int col)
{
    for (int i = 0; i < g->npanes; i++) {
        if (g->pane_w[i] <= 0 || g->pane_h[i] <= 0)
            continue;
        if (col >= g->pane_x[i] && col < g->pane_x[i] + g->pane_w[i] &&
            row >= g->pane_y[i] && row < g->pane_y[i] + g->pane_h[i])
            return i;
    }
    return -1;
}

/* Byte offset in [from, to) whose display column covers target_x. */
static size_t col_from_x(const Line *l, size_t from, size_t to, size_t x, size_t target_x,
                         size_t tab_width)
{
    size_t last = from;
    for (size_t i = from; i < to;) {
        size_t n = 1;
        while (i + n < to && utf8_cont(l->s[i + n]))
            n++;
        size_t w = l->s[i] == '\t' ? tab_width - x % tab_width : 1;
        if (target_x < x + w)
            return i;
        x += w;
        last = i;
        i += n;
    }
    return last;
}

/* Map (row, col) to a buffer Pos, clamped strictly inside `pane`'s text area. */
static int screen_to_pos(const SoapEditor *ed, const Geometry *g, size_t pane,
                         int row, int col, Pos *out)
{
    const Workspace *w = layout_ws(&ed->layout);
    if (!w || pane >= w->npanes)
        return 0;
    const Pane *p = &w->panes[pane];
    int top = g->pane_y[pane] + 1;
    int bot = g->pane_y[pane] + g->pane_h[pane] - 1;
    if (bot < top)
        return 0;
    int rel_row = clamp_int(row, top, bot) - top;

    if (p->view.term) {
        const Buffer *b = editor_buf(ed);
        if (!b || b->nlines == 0)
            return 0;
        int left = g->pane_x[pane];
        int right = left + g->pane_w[pane] - 1;
        int rel_col = clamp_int(col, left, right) - left;
        long h = (long)p->view.term->vt.sb_count - p->view.term->back + rel_row;
        if (h < 0)
            h = 0;
        if ((size_t)h >= b->nlines)
            h = (long)b->nlines - 1;
        const Line *l = buffer_line(b, (size_t)h);
        *out = (Pos){ (size_t)h, col_from_x(l, 0, l->len, 0, (size_t)rel_col, SOAP_TAB_WIDTH) };
        return 1;
    }

    const Buffer *b = p->view.buf;
    if (!b || b->nlines == 0)
        return 0;
    size_t tw = editor_tab_width(ed, b);
    int gw = editor_gutter_w(ed, b);
    int left = g->pane_x[pane] + gw;
    int right = g->pane_x[pane] + g->pane_w[pane] - 1;
    if (right < left)
        left = g->pane_x[pane];
    int text_w = right - left + 1;
    int rel_col = clamp_int(col, left, right) - left;

    if (editor_wraps_buf(ed, b)) {
        WrapPos wp = { p->view.rowoff, p->view.partoff };
        size_t moved = wrap_move(b, &wp, rel_row, text_w);
        if (moved < (size_t)rel_row) {
            size_t r = b->nlines - 1;
            const Line *l = buffer_line(b, r);
            *out = (Pos){ r, col_from_x(l, 0, l->len, 0, SIZE_MAX, tw) };
            return 1;
        }
        const Line *l = buffer_line(b, wp.row);
        size_t end = wrap_next(l, wp.start, text_w);
        int ind = wrap_indent(l, wp.start, text_w);
        size_t c = col_from_x(l, wp.start, end, (size_t)ind, (size_t)rel_col, tw);
        *out = (Pos){ wp.row, c };
        return 1;
    }

    size_t r = p->view.rowoff + (size_t)rel_row;
    if (r >= b->nlines) {
        r = b->nlines - 1;
        const Line *l = buffer_line(b, r);
        *out = (Pos){ r, col_from_x(l, 0, l->len, 0, SIZE_MAX, tw) };
        return 1;
    }
    const Line *l = buffer_line(b, r);
    *out = (Pos){ r, col_from_x(l, 0, l->len, 0, p->view.coloff + (size_t)rel_col, tw) };
    return 1;
}

/* Click on row 1 workspace bar: switch to the clicked workspace pill. */
static int click_header(SoapEditor *ed, int col)
{
    const Layout *L = &ed->layout;
    int x = 1 + utf8_columns(" soap ");
    for (size_t i = 0; i < L->nws; i++) {
        char tbuf[64], label[128], extra[32] = "";
        const char *name = render_ws_name(&L->ws[i], tbuf, sizeof tbuf);
        int alert = editor_alert_of(&L->ws[i]);
        if (alert && i != L->active) {
            snprintf(label, sizeof label, " [%zu: %s %s] ", i + 1, name,
                     alert == ALERT_DONE ? "✓" : "!");
        } else {
            if (L->ws[i].zoom)
                snprintf(extra, sizeof extra, " (zoom)");
            else if (L->ws[i].npanes > 1)
                snprintf(extra, sizeof extra, " ·%zu", L->ws[i].npanes);
            snprintf(label, sizeof label, " [%zu: %s%s] ", i + 1, name, extra);
        }
        int w = utf8_columns(label);
        if (col >= x && col < x + w) {
            if (i != L->active) {
                focus_leave(ed);
                ed->layout.active = i;
                focus_track(ed);
                focus_arrive(ed);
            }
            return 1;
        }
        x += w;
    }
    return 0;
}

/* Click inside the sidebar: focus it, select that row, or open if already selected. */
static int click_sidebar(SoapEditor *ed, const Geometry *g, int row, int col)
{
    if (g->sidebar_w <= 0 || col < 1 || col > g->sidebar_w ||
        row < g->body_top || row >= g->body_top + g->body_rows)
        return 0;
    int was_tree = ed->mode == MODE_TREE;
    if (!was_tree) {
        focus_leave(ed);
        editor_set_mode(ed, MODE_TREE);
    }
    if (row == g->body_top)
        return 1; /* title bar */
    size_t rel = (size_t)(row - g->body_top - 1);
    if (ed->git.show_changes) {
        size_t idx = ed->git.scroll + rel;
        if (idx < ed->git.st.changes.n) {
            int same = was_tree && ed->git.sel == idx;
            ed->git.sel = idx;
            if (same)
                act_tree_open(ed);
        }
    } else {
        size_t idx = ed->tree.scroll + rel;
        if (idx < ed->tree.nvisible) {
            int same = was_tree && ed->tree.sel == idx;
            ed->tree.sel = idx;
            if (same)
                act_tree_open(ed);
        }
    }
    return 1;
}

static void on_wheel(SoapEditor *ed, const Geometry *g, int row, int col, int delta)
{
    if (g->sidebar_w > 0 && col >= 1 && col <= g->sidebar_w &&
        row >= g->body_top && row < g->body_top + g->body_rows) {
        if (ed->git.show_changes) {
            long s = (long)ed->git.sel + delta;
            if (s < 0)
                s = 0;
            if (ed->git.st.changes.n && (size_t)s >= ed->git.st.changes.n)
                s = (long)ed->git.st.changes.n - 1;
            ed->git.sel = (size_t)s;
        } else {
            tree_move(&ed->tree, delta);
        }
        return;
    }
    int pane = pane_at(g, row, col);
    Workspace *w = layout_ws(&ed->layout);
    if (!w || pane < 0 || (size_t)pane >= w->npanes)
        return;
    Pane *p = &w->panes[pane];
    if (p->view.term) {
        TermPane *tp = p->view.term;
        tp->back = clamp_int(tp->back - delta, 0, tp->vt.sb_count);
        return;
    }
    Buffer *b = p->view.buf;
    if (!b || b->nlines == 0)
        return;
    int rows = g->pane_h[pane] - 1;
    if (rows < 1)
        rows = 1;
    if (editor_wraps_buf(ed, b)) {
        int gw = editor_gutter_w(ed, b);
        int text_w = g->pane_w[pane] - gw;
        if (text_w < 1)
            text_w = 1;
        WrapPos wp = { p->view.rowoff, p->view.partoff };
        wrap_move(b, &wp, delta, text_w);
        p->view.rowoff = wp.row;
        p->view.partoff = wp.start;
        if ((size_t)pane == w->active) {
            if (b->cur.row < wp.row)
                b->cur = (Pos){ wp.row, wp.start };
            else {
                WrapPos bot = wp;
                wrap_move(b, &bot, rows - 1, text_w);
                if (b->cur.row > bot.row)
                    b->cur = (Pos){ bot.row, bot.start };
            }
            buffer_clamp(b, 0);
        }
        return;
    }
    long target = (long)p->view.rowoff + delta;
    if (target < 0)
        target = 0;
    if ((size_t)target >= b->nlines)
        target = (long)b->nlines - 1;
    p->view.rowoff = (size_t)target;
    if ((size_t)pane == w->active) {
        if (b->cur.row < p->view.rowoff)
            b->cur.row = p->view.rowoff;
        else if (b->cur.row >= p->view.rowoff + (size_t)rows)
            b->cur.row = p->view.rowoff + (size_t)rows - 1;
        buffer_clamp(b, 0);
    }
}

static void on_press(SoapEditor *ed, const Geometry *g, const MouseEvent *ev)
{
    ed->mouse.active = 0;
    if (ev->button != 0)
        return;
    if (ev->row == 1) {
        click_header(ed, ev->col);
        return;
    }
    if (click_sidebar(ed, g, ev->row, ev->col))
        return;
    int pane = pane_at(g, ev->row, ev->col);
    if (pane < 0)
        return;
    Workspace *w = layout_ws(&ed->layout);
    if (!w)
        return;
    if ((size_t)pane != w->active || ed->mode != MODE_NORMAL) {
        focus_leave(ed);
        layout_focus_pane(&ed->layout, (size_t)pane);
        focus_track(ed);
        focus_arrive(ed);
    }
    editor_term_copy_sync(ed);
    if (ev->row == g->pane_y[pane])
        return; /* clicked the tab bar: focus only */
    Buffer *b = editor_buf(ed);
    Pos pos;
    if (!b || !screen_to_pos(ed, g, (size_t)pane, ev->row, ev->col, &pos))
        return;
    b->cur = pos;
    buffer_clamp(b, 0);
    ed->mouse.active = 1;
    ed->mouse.pane = (size_t)pane;
    ed->mouse.moved = 0;
    ed->mouse.anchor = b->cur;
}

static void on_drag(SoapEditor *ed, const Geometry *g, const MouseEvent *ev)
{
    const Workspace *w = layout_ws(&ed->layout);
    if (!ed->mouse.active || !w || ed->mouse.pane != w->active)
        return;
    Buffer *b = editor_buf(ed);
    Pos pos;
    if (!b || !screen_to_pos(ed, g, ed->mouse.pane, ev->row, ev->col, &pos))
        return;
    b->cur = pos;
    buffer_clamp(b, 0);
    if (b->cur.row != ed->mouse.anchor.row || b->cur.col != ed->mouse.anchor.col) {
        ed->mouse.moved = 1;
        if (ed->mode != MODE_VISUAL) {
            ed->vanchor = ed->mouse.anchor;
            editor_set_mode(ed, MODE_VISUAL);
        }
    }
}

static void on_release(SoapEditor *ed)
{
    if (!ed->mouse.active)
        return;
    int moved = ed->mouse.moved;
    ed->mouse.active = 0;
    if (moved && ed->mode == MODE_VISUAL) {
        act_visual_yank(ed);
        editor_msg(ed, "Yanked");
    } else if (!moved) {
        TermPane *tp = editor_term(ed);
        if (tp && !tp->exited)
            editor_term_enter(ed);
    }
}

void mouse_handle(SoapEditor *ed, const MouseEvent *ev)
{
    if (!ev)
        return;
    if (editor_prompting(ed) || ed->mode == MODE_FIND || ed->mode == MODE_TIPS ||
        ed->mode == MODE_NEEDS) {
        ed->mouse.active = 0;
        return;
    }
    Geometry g;
    editor_geometry(ed, &g);
    switch (ev->kind) {
    case MOUSE_PRESS:      on_press(ed, &g, ev); break;
    case MOUSE_DRAG:       on_drag(ed, &g, ev); break;
    case MOUSE_RELEASE:    on_release(ed); break;
    case MOUSE_WHEEL_UP:   on_wheel(ed, &g, ev->row, ev->col, -WHEEL_LINES); break;
    case MOUSE_WHEEL_DOWN: on_wheel(ed, &g, ev->row, ev->col, WHEEL_LINES); break;
    }
}
