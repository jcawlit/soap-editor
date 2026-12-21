/* actions_motion.c — key actions that move the cursor (or, on a terminal
 * tab in NORMAL mode, scroll its scrollback). */
#include "actions.h"

#include "editor.h"
#include "jumps.h"
#include "motion.h"
#include "wrap.h"

static int allow_eol(const SoapEditor *ed) { return ed->mode == MODE_INSERT; }

/* ---- motions ---------------------------------------------------------------- */

void act_left(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_left(b);
}

void act_right(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_right(b, allow_eol(ed));
}

void act_up(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_vertical(b, -1, allow_eol(ed));
}

void act_down(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_vertical(b, 1, allow_eol(ed));
}

void act_word_next(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_word_next(b);
}

void act_word_prev(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_word_prev(b);
}

void act_line_start(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_line_start(b);
}

void act_line_end(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_line_end(b, allow_eol(ed));
}

void act_top(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_top(b);
    if (b && ed->count) /* 10gg: go to line 10 */
        motion_vertical(b, (long)(ed->count - 1), 0);
}

void act_bottom(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b && ed->count) { /* 10G: go to line 10 */
        motion_top(b);
        motion_vertical(b, (long)(ed->count - 1), 0);
    } else if (b) {
        motion_bottom(b);
    }
}

/* Ctrl+d / Ctrl+u: move the cursor and the view by half a screen. */
static void half_page(SoapEditor *ed, int dir)
{
    View *t = layout_view(&ed->layout);
    Buffer *b = editor_buf(ed); /* a terminal's text copy too; its view follows */
    Geometry g;
    editor_geometry(ed, &g);
    size_t half = g.text_rows > 1 ? (size_t)g.text_rows / 2 : 1;
    if (!t || !b)
        return;
    const Workspace *w = layout_ws(&ed->layout);
    int width = g.pane_w[w->active] - editor_gutter_w(ed, b);
    if (!t->term && editor_wraps_buf(ed, b) && width > 0) { /* count rows, not lines */
        WrapPos top = { t->rowoff, t->partoff };
        WrapPos at = { b->cur.row, wrap_part_of(&b->lines[b->cur.row], b->cur.col, width) };
        wrap_move(b, &at, dir * (long)half, width);
        wrap_move(b, &top, dir * (long)half, width);
        b->cur = (Pos){ at.row, at.start };
        buffer_clamp(b, 0);
        t->rowoff = top.row;
        t->partoff = top.start;
        return;
    }
    motion_vertical(b, dir > 0 ? (long)half : -(long)half, 0);
    if (t->term)
        return;
    if (dir > 0)
        t->rowoff = t->rowoff + half < t->buf->nlines ? t->rowoff + half : t->rowoff;
    else
        t->rowoff = t->rowoff > half ? t->rowoff - half : 0;
}

void act_half_down(SoapEditor *ed) { half_page(ed, 1); }
void act_half_up(SoapEditor *ed) { half_page(ed, -1); }

void act_word_end(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_word_end(b);
}

void act_first_nonblank(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_first_nonblank(b);
}

void act_match_pair(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b && !motion_match_pair(b))
        editor_error(ed, "No bracket under or after the cursor, or no partner");
}

/* ---- f t F T ; , : jump to a character on the line ----------------------------------- */

static void find_on_line(SoapEditor *ed, int ch, int forward, int till, int again,
                         size_t count)
{
    Buffer *b = editor_buf(ed);
    if (!b || ch < 32 || ch > 126)
        return;
    if (!motion_find_char(b, (char)ch, forward, till, again, count))
        editor_error(ed, "'%c' not found on this line", ch);
}

/* The key after f / t / F / T is the character to find. */
static void got_char(SoapEditor *ed, int ch, int forward, int till)
{
    ed->last_find.ch = ch;
    ed->last_find.forward = forward;
    ed->last_find.till = till;
    find_on_line(ed, ch, forward, till, 0, ed->await_count);
}

static void got_f(SoapEditor *ed, int ch) { got_char(ed, ch, 1, 0); }
static void got_F(SoapEditor *ed, int ch) { got_char(ed, ch, 0, 0); }
static void got_t(SoapEditor *ed, int ch) { got_char(ed, ch, 1, 1); }
static void got_T(SoapEditor *ed, int ch) { got_char(ed, ch, 0, 1); }

static void await_char(SoapEditor *ed, void (*fn)(SoapEditor *, int), int key)
{
    if (!editor_buf(ed))
        return;
    ed->await = fn;
    ed->await_key = key;
    ed->await_count = act_count(ed);
}

void act_find(SoapEditor *ed)       { await_char(ed, got_f, 'f'); }
void act_find_back(SoapEditor *ed)  { await_char(ed, got_F, 'F'); }
void act_till(SoapEditor *ed)       { await_char(ed, got_t, 't'); }
void act_till_back(SoapEditor *ed)  { await_char(ed, got_T, 'T'); }

/* ; repeats the last f/t/F/T, and , repeats it the other way. */
static void repeat_find(SoapEditor *ed, int same_way)
{
    if (!ed->last_find.ch) {
        editor_error(ed, "No previous f, t, F or T");
        return;
    }
    int forward = same_way ? ed->last_find.forward : !ed->last_find.forward;
    find_on_line(ed, ed->last_find.ch, forward, ed->last_find.till, 1, act_count(ed));
}

void act_repeat_find(SoapEditor *ed)      { repeat_find(ed, 1); }
void act_repeat_find_back(SoapEditor *ed) { repeat_find(ed, 0); }

/* ---- W B E, { }, zz zt zb, VISUAL o, local marks m/' ------------------------------- */

void act_WORD_next(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_WORD_next(b);
}

void act_WORD_prev(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_WORD_prev(b);
}

void act_WORD_end(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_WORD_end(b);
}

void act_para_next(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_para_next(b);
}

void act_para_prev(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_para_prev(b);
}

/* zz (0=center), zt (-1=top), zb (1=bottom). */
static void scroll_align(SoapEditor *ed, int where)
{
    View *v = layout_view(&ed->layout);
    Buffer *b = editor_buf(ed);
    if (!v || !b || v->term)
        return;
    Geometry g;
    editor_geometry(ed, &g);
    size_t rows = g.text_rows > 0 ? (size_t)g.text_rows : 1;
    if (editor_wraps_buf(ed, b)) {
        const Workspace *w = layout_ws(&ed->layout);
        int width = g.pane_w[w->active] - editor_gutter_w(ed, b);
        if (width < 1)
            width = 1;
        WrapPos wp = { b->cur.row, wrap_part_of(&b->lines[b->cur.row], b->cur.col, width) };
        long up = where < 0 ? 0 : where > 0 ? (long)rows - 1 : (long)rows / 2;
        if (up > 0)
            wrap_move(b, &wp, -up, width);
        v->rowoff = wp.row;
        v->partoff = wp.start;
        return;
    }
    size_t want = where < 0 ? 0 : where > 0 ? rows - 1 : rows / 2;
    v->rowoff = b->cur.row > want ? b->cur.row - want : 0;
    v->partoff = 0;
}

void act_scroll_center(SoapEditor *ed) { scroll_align(ed, 0); }
void act_scroll_top(SoapEditor *ed)    { scroll_align(ed, -1); }
void act_scroll_bottom(SoapEditor *ed) { scroll_align(ed, 1); }

/* o in VISUAL / V-LINE: swap cursor and anchor. */
void act_visual_swap(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (!b || (ed->mode != MODE_VISUAL && ed->mode != MODE_VLINE))
        return;
    Pos tmp = b->cur;
    b->cur = ed->vanchor;
    ed->vanchor = tmp;
    buffer_clamp(b, 0);
}

static void got_mark_set(SoapEditor *ed, int ch)
{
    Buffer *b = editor_buf(ed);
    if (!b || ch < 'a' || ch > 'z') {
        editor_error(ed, "Mark name must be a-z");
        return;
    }
    int i = ch - 'a';
    b->local_marks[i] = b->cur;
    b->marks_set |= (1u << i);
    editor_msg(ed, "Mark '%c' set at line %zu", ch, b->cur.row + 1);
}

static void got_mark_goto(SoapEditor *ed, int ch)
{
    Buffer *b = editor_buf(ed);
    if (!b || ch < 'a' || ch > 'z') {
        editor_error(ed, "Mark name must be a-z");
        return;
    }
    int i = ch - 'a';
    if (!(b->marks_set & (1u << i))) {
        editor_error(ed, "Mark '%c' not set", ch);
        return;
    }
    jumps_record(ed);
    b->cur = b->local_marks[i];
    if (b->cur.row >= b->nlines)
        b->cur.row = b->nlines - 1;
    buffer_clamp(b, 0);
}

void act_mark_set(SoapEditor *ed)  { await_char(ed, got_mark_set, 'm'); }
void act_mark_goto(SoapEditor *ed) { await_char(ed, got_mark_goto, '\''); }
