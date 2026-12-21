/* mouse.c — pane-confined mouse selection, click-to-focus and wheel scroll.
 * Pure editor state + geometry maths; terminal decoding lives in term.c. */
#include "mouse.h"

#include <stdint.h>

#include "actions.h"
#include "editor.h"
#include "editor_term.h"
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
static size_t col_from_x(const Line *l, size_t from, size_t to, size_t x, size_t target_x)
{
    size_t last = from;
    for (size_t i = from; i < to;) {
        size_t n = 1;
        while (i + n < to && utf8_cont(l->s[i + n]))
            n++;
        size_t w = l->s[i] == '\t' ? SOAP_TAB_WIDTH - x % SOAP_TAB_WIDTH : 1;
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
        *out = (Pos){ (size_t)h, col_from_x(l, 0, l->len, 0, (size_t)rel_col) };
        return 1;
    }

    const Buffer *b = p->view.buf;
    if (!b || b->nlines == 0)
        return 0;
    int gw = editor_gutter_width(b);
    int left = g->pane_x[pane] + gw;
    int right = g->pane_x[pane] + g->pane_w[pane] - 1;
    if (right < left)
        left = g->pane_x[pane];
    int text_w = right - left + 1;
    int rel_col = clamp_int(col, left, right) - left;

    if (editor_wraps(b)) {
        WrapPos wp = { p->view.rowoff, p->view.partoff };
        size_t moved = wrap_move(b, &wp, rel_row, text_w);
        if (moved < (size_t)rel_row) {
            size_t r = b->nlines - 1;
            const Line *l = buffer_line(b, r);
            *out = (Pos){ r, col_from_x(l, 0, l->len, 0, SIZE_MAX) };
            return 1;
        }
        const Line *l = buffer_line(b, wp.row);
        size_t end = wrap_next(l, wp.start, text_w);
        int ind = wrap_indent(l, wp.start, text_w);
        size_t c = col_from_x(l, wp.start, end, (size_t)ind, (size_t)rel_col);
        *out = (Pos){ wp.row, c };
        return 1;
    }

    size_t r = p->view.rowoff + (size_t)rel_row;
    if (r >= b->nlines) {
        r = b->nlines - 1;
        const Line *l = buffer_line(b, r);
        *out = (Pos){ r, col_from_x(l, 0, l->len, 0, SIZE_MAX) };
        return 1;
    }
    const Line *l = buffer_line(b, r);
    *out = (Pos){ r, col_from_x(l, 0, l->len, 0, p->view.coloff + (size_t)rel_col) };
    return 1;
}

static void on_wheel(SoapEditor *ed, const Geometry *g, int pane, int delta)
{
    Workspace *w = layout_ws(&ed->layout);
    if (!w || pane < 0 || (size_t)pane >= w->npanes)
        return;
    Pane *p = &w->panes[pane];
    if (p->view.term) {
        TermPane *tp = p->view.term;
        int back = clamp_int(tp->back - delta, 0, tp->vt.sb_count);
        tp->back = back;
        return;
    }
    Buffer *b = p->view.buf;
    if (!b || b->nlines == 0)
        return;
    int rows = g->pane_h[pane] - 1;
    if (rows < 1)
        rows = 1;
    if (editor_wraps(b)) {
        int gw = editor_gutter_width(b);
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
        ed->mode == MODE_NEEDS || ed->mode == MODE_AI_APPROVE) {
        ed->mouse.active = 0;
        return;
    }
    Geometry g;
    editor_geometry(ed, &g);
    switch (ev->kind) {
    case MOUSE_PRESS:      on_press(ed, &g, ev); break;
    case MOUSE_DRAG:       on_drag(ed, &g, ev); break;
    case MOUSE_RELEASE:    on_release(ed); break;
    case MOUSE_WHEEL_UP:   on_wheel(ed, &g, pane_at(&g, ev->row, ev->col), -WHEEL_LINES); break;
    case MOUSE_WHEEL_DOWN: on_wheel(ed, &g, pane_at(&g, ev->row, ev->col), WHEEL_LINES); break;
    }
}
