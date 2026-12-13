/* actions_motion.c — key actions that move the cursor (or, on a terminal
 * tab in NORMAL mode, scroll its scrollback). */
#include "actions.h"

#include "editor.h"
#include "editor_term.h"
#include "motion.h"

static int allow_eol(const TrimEditor *ed) { return ed->mode == MODE_INSERT; }

/* ---- motions ---------------------------------------------------------------- */

void act_left(TrimEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_left(b);
}

void act_right(TrimEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_right(b, allow_eol(ed));
}

void act_up(TrimEditor *ed)
{
    if (editor_term_scroll(ed, 1))
        return;
    Buffer *b = editor_buf(ed);
    if (b)
        motion_vertical(b, -1, allow_eol(ed));
}

void act_down(TrimEditor *ed)
{
    if (editor_term_scroll(ed, -1))
        return;
    Buffer *b = editor_buf(ed);
    if (b)
        motion_vertical(b, 1, allow_eol(ed));
}

void act_word_next(TrimEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_word_next(b);
}

void act_word_prev(TrimEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_word_prev(b);
}

void act_line_start(TrimEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_line_start(b);
}

void act_line_end(TrimEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b)
        motion_line_end(b, allow_eol(ed));
}

void act_top(TrimEditor *ed)
{
    if (editor_term_scroll(ed, TERM_SCROLL_TOP))
        return;
    Buffer *b = editor_buf(ed);
    if (b)
        motion_top(b);
    if (b && ed->count) /* 10gg: go to line 10 */
        motion_vertical(b, (long)(ed->count - 1), 0);
}

void act_bottom(TrimEditor *ed)
{
    if (editor_term_scroll(ed, TERM_SCROLL_LIVE))
        return;
    Buffer *b = editor_buf(ed);
    if (b && ed->count) { /* 10G: go to line 10 */
        motion_top(b);
        motion_vertical(b, (long)(ed->count - 1), 0);
    } else if (b) {
        motion_bottom(b);
    }
}

/* Ctrl+d / Ctrl+u: move the cursor and the view by half a screen. */
static void half_page(TrimEditor *ed, int dir)
{
    FileTab *t = layout_tab(&ed->layout);
    Geometry g;
    editor_geometry(ed, &g);
    size_t half = g.text_rows > 1 ? (size_t)g.text_rows / 2 : 1;
    if (!t || editor_term_scroll(ed, dir > 0 ? -(long)half : (long)half))
        return;
    motion_vertical(t->buf, dir > 0 ? (long)half : -(long)half, 0);
    if (dir > 0)
        t->rowoff = t->rowoff + half < t->buf->nlines ? t->rowoff + half : t->rowoff;
    else
        t->rowoff = t->rowoff > half ? t->rowoff - half : 0;
}

void act_half_down(TrimEditor *ed) { half_page(ed, 1); }
void act_half_up(TrimEditor *ed) { half_page(ed, -1); }
