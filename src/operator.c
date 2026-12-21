/* operator.c — d, c, y followed by a motion or a text object: dw, c$, y3j,
 * dd, ciw, di(, da". Also D and C.
 *
 * Pressing an operator only records it (ed->op). keymap.c then hands the
 * next action to operator_motion(): the motion runs from the cursor, and
 * the text between where it started and where it ended is deleted, changed
 * or yanked. How much is covered depends on the motion's kind below.
 */
#include "operator.h"

#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "editor.h"
#include "keymap.h"
#include "motion.h"

/* What text a motion covers when an operator uses it. */
typedef enum {
    MK_NONE,       /* not a motion: cancels the operator */
    MK_EXCLUSIVE,  /* up to, not including, where the cursor lands: w b h 0 ^ F T */
    MK_INCLUSIVE,  /* including the character it lands on: e $ % f t */
    MK_LINEWISE,   /* whole lines: j k gg G Ctrl+d Ctrl+u */
} MotionKind;

static MotionKind motion_kind(const SoapEditor *ed, KeyAction fn)
{
    static const KeyAction excl[] = { act_left, act_right, act_word_next, act_word_prev,
                                      act_WORD_next, act_WORD_prev,
                                      act_line_start, act_first_nonblank, act_find_back,
                                      act_till_back, act_search_next, act_search_prev };
    static const KeyAction incl[] = { act_line_end, act_word_end, act_WORD_end, act_match_pair,
                                      act_find, act_till };
    static const KeyAction line[] = { act_up, act_down, act_top, act_bottom, act_half_down,
                                      act_half_up, act_para_next, act_para_prev };
    for (size_t i = 0; i < sizeof excl / sizeof excl[0]; i++)
        if (excl[i] == fn)
            return MK_EXCLUSIVE;
    for (size_t i = 0; i < sizeof incl / sizeof incl[0]; i++)
        if (incl[i] == fn)
            return MK_INCLUSIVE;
    for (size_t i = 0; i < sizeof line / sizeof line[0]; i++)
        if (line[i] == fn)
            return MK_LINEWISE;
    if (fn == act_repeat_find || fn == act_repeat_find_back) /* ; , like the f/t they repeat */
        return (ed->last_find.forward == (fn == act_repeat_find)) ? MK_INCLUSIVE : MK_EXCLUSIVE;
    return MK_NONE;
}

void operator_cancel(SoapEditor *ed)
{
    ed->op = OP_NONE;
    ed->op_fn = NULL;
    ed->op_motion = NULL;
    ed->op_count = 0;
}

static void start(SoapEditor *ed, OpKind op, KeyAction fn)
{
    Buffer *b = op == OP_YANK ? editor_buf(ed) : editor_edit_buf(ed);
    if (!b)
        return;
    ed->op = op;
    ed->op_fn = fn;
    ed->op_count = ed->count;
}

void act_op_delete(SoapEditor *ed) { start(ed, OP_DELETE, act_op_delete); }
void act_op_change(SoapEditor *ed) { start(ed, OP_CHANGE, act_op_change); }
void act_op_yank(SoapEditor *ed)   { start(ed, OP_YANK, act_op_yank); }

/* The indent of row (spaces and tabs at its start). */
static size_t indent_of(const Buffer *b, size_t row)
{
    const Line *l = buffer_line(b, row);
    size_t n = 0;
    while (n < l->len && (l->s[n] == ' ' || l->s[n] == '\t'))
        n++;
    return n;
}

/* cc / S on lines first..last: keep the first line's indent, type after it. */
static void change_lines(Buffer *b, size_t first, size_t last)
{
    size_t ind = indent_of(b, first);
    char *keep = malloc(ind + 1);
    if (!keep)
        return;
    memcpy(keep, buffer_line(b, first)->s, ind);
    if (last > first)
        buffer_delete_lines(b, first + 1, last - first);
    buffer_set_line(b, first, keep, ind);
    free(keep);
    b->cur = (Pos){ first, ind };
}

void operator_apply(SoapEditor *ed, OpKind op, Pos from, Pos to, int linewise)
{
    Buffer *b = op == OP_YANK ? editor_buf(ed) : editor_edit_buf(ed);
    size_t len;
    operator_cancel(ed);
    if (!b)
        return;
    if (linewise)
        from.col = 0, to.col = buffer_line(b, to.row)->len;
    char *text = buffer_get_range(b, from, to, &len); /* the register takes it */
    if (!text)
        return;
    if (op != OP_YANK)
        editor_deleted(ed, text, len, linewise);
    else {
        editor_yanked(ed, text, len, linewise, from, to);
        if (linewise)
            b->cur.row = from.row; /* yy, yj: the column stays */
        else
            b->cur = from;
        buffer_clamp(b, 0);
        if (linewise && to.row > from.row)
            editor_msg(ed, "%zu lines yanked", to.row - from.row + 1);
        return;
    }
    if (buffer_snapshot(b) < 0)
        return;
    if (op == OP_CHANGE && linewise) {
        change_lines(b, from.row, to.row);
    } else if (linewise) {
        buffer_delete_lines(b, from.row, to.row - from.row + 1);
        b->cur = (Pos){ from.row, 0 };
    } else {
        buffer_delete_range(b, from, to);
        b->cur = from;
    }
    if (op == OP_CHANGE) {
        ed->snap_pending = 0; /* the snapshot above covers the typing too */
        editor_set_mode(ed, MODE_INSERT);
        return;
    }
    buffer_clamp(b, 0);
    if (linewise && to.row > from.row)
        editor_msg(ed, "%zu fewer lines", to.row - from.row + 1);
}

/* dd, cc, yy (and 3dd): whole lines from the cursor down. */
static void apply_lines(SoapEditor *ed, size_t n)
{
    Buffer *b = editor_buf(ed);
    if (!b) {
        operator_cancel(ed);
        return;
    }
    size_t last = b->cur.row + n - 1;
    if (last >= b->nlines)
        last = b->nlines - 1;
    operator_apply(ed, ed->op, (Pos){ b->cur.row, 0 }, (Pos){ last, 0 }, 1);
}

/* dl / 3dl: like x, the motion itself stops short of the line end. */
static void apply_right(SoapEditor *ed, Buffer *b, size_t n)
{
    const Line *l = buffer_line(b, b->cur.row);
    Pos to = b->cur;
    while (n-- && to.col < l->len)
        to.col = buffer_next_col(l, to.col);
    operator_apply(ed, ed->op, b->cur, to, 0);
}

void operator_motion(SoapEditor *ed, KeyAction fn)
{
    Buffer *b = editor_buf(ed);
    size_t n = ed->op_count ? ed->op_count : 1, c = ed->count ? ed->count : 1;
    if (!b) {
        operator_cancel(ed);
        return;
    }
    if (fn == ed->op_fn) {
        apply_lines(ed, n * c);
        return;
    }
    if (motion_kind(ed, fn) == MK_NONE) {
        ed->count = 0;
        operator_cancel(ed);
        return;
    }
    if (fn == act_right) {
        ed->count = 0;
        apply_right(ed, b, n * c);
        return;
    }
    /* cw on a word changes to its end, like ce (Vim does the same) */
    const Line *l = buffer_line(b, b->cur.row);
    if (ed->op == OP_CHANGE && fn == act_word_next && b->cur.col < l->len &&
        motion_char_class(l->s[b->cur.col]) != CLS_SPACE)
        fn = act_word_end;
    ed->count = ed->op_count || ed->count ? n * c : 0; /* d3w and 3dw both mean 3 */
    ed->op_from = b->cur;
    ed->op_motion = fn;
    keymap_run(ed, fn);
    if (!ed->await) /* f/t/F/T finish once their character arrives */
        operator_finish(ed);
}

void operator_finish(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    KeyAction fn = ed->op_motion;
    MotionKind kind = motion_kind(ed, fn);
    if (!b || !fn) {
        operator_cancel(ed);
        return;
    }
    Pos from = ed->op_from, to = b->cur;
    b->cur = from;
    int stayed = from.row == to.row && from.col == to.col;
    if (stayed && kind != MK_LINEWISE && fn != act_word_next) { /* e.g. f with no match */
        operator_cancel(ed);
        return;
    }
    if (pos_before(to, from)) {
        Pos t = from;
        from = to;
        to = t;
    }
    if (kind == MK_LINEWISE) {
        operator_apply(ed, ed->op, from, to, 1);
        return;
    }
    const Line *l = buffer_line(b, to.row);
    if (kind == MK_INCLUSIVE && to.col < l->len)
        to.col = buffer_next_col(l, to.col);
    if (fn == act_word_next && (to.row > from.row || to.col == from.col))
        to = (Pos){ from.row, buffer_line(b, from.row)->len }; /* dw on a line's last word */
    else if (kind == MK_EXCLUSIVE && to.row > from.row && to.col == 0)
        to = (Pos){ to.row - 1, buffer_line(b, to.row - 1)->len };
    operator_apply(ed, ed->op, from, to, 0);
}

/* ---- text objects: the key after i / a -------------------------------------------- */

/* viw, va(: the object becomes the selection. */
static void select_object(SoapEditor *ed, Buffer *b, Pos from, Pos to, int linewise)
{
    if (linewise) {
        editor_set_mode(ed, MODE_VLINE);
        ed->vanchor = (Pos){ from.row, 0 };
        b->cur = (Pos){ to.row, 0 };
        return;
    }
    editor_set_mode(ed, MODE_VISUAL);
    ed->vanchor = from;
    if (to.col > 0) /* the selection's end is inclusive */
        b->cur = (Pos){ to.row, buffer_prev_col(buffer_line(b, to.row), to.col) };
    else
        b->cur = to.row > from.row ? (Pos){ to.row - 1, buffer_line(b, to.row - 1)->len } : to;
}

static void object(SoapEditor *ed, int key, int around)
{
    Buffer *b = editor_buf(ed);
    Pos from, to;
    int r = b ? motion_text_object(b, b->cur, key, around, &from, &to) : 0;
    if (!r || !(pos_before(from, to) || r == 2)) {
        operator_cancel(ed);
        return;
    }
    if (ed->op == OP_NONE) /* VISUAL */
        select_object(ed, b, from, to, r == 2);
    else
        operator_apply(ed, ed->op, from, to, r == 2);
}

static void inner_object(SoapEditor *ed, int key) { object(ed, key, 0); }
static void around_object(SoapEditor *ed, int key) { object(ed, key, 1); }

/* Also used in VISUAL (no operator): viw, vi(, va". */
void operator_object(SoapEditor *ed, int key)
{
    ed->await = key == 'a' ? around_object : inner_object;
    ed->await_key = key;
}

/* ---- D and C ------------------------------------------------------------------------- */

static void to_line_end(SoapEditor *ed, OpKind op)
{
    Buffer *b = editor_edit_buf(ed);
    if (!b)
        return;
    Pos end = { b->cur.row, buffer_line(b, b->cur.row)->len };
    if (op == OP_DELETE && b->cur.col >= end.col)
        return;
    operator_apply(ed, op, b->cur, end, 0);
}

void act_delete_to_end(SoapEditor *ed) { to_line_end(ed, OP_DELETE); }
void act_change_to_end(SoapEditor *ed) { to_line_end(ed, OP_CHANGE); }
