/* ai_text.c — the text in the Transcript and the Prompt, and the cursors that
 * follow an answer while it grows. See ai_ui.h. */
#include <stdint.h>
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"
#include "wrap.h"

/* ---- cursors -------------------------------------------------------------------------------- */

static Pos last_char(const Buffer *b)
{
    const Line *l = buffer_line(b, b->nlines - 1);
    return (Pos){ b->nlines - 1, l->len ? buffer_prev_col(l, l->len) : 0 };
}

/* Is `cur` at the bottom: on the last row of the screen that text takes up?
 * An answer's paragraph is one long line over many rows, so its line alone
 * does not tell. Without a width (not on screen): on the last character. */
static int at_end(const Buffer *b, Pos cur, int width)
{
    Pos end = last_char(b);
    const Line *l = buffer_line(b, end.row);
    if (cur.row != end.row || width < 1)
        return cur.row > end.row || (cur.row == end.row && cur.col >= end.col);
    return wrap_part_of(l, cur.col, width) == wrap_part_of(l, end.col, width);
}

/* Which cursors in a buffer are to move: one per window, and the buffer's
 * own, which is where a window opened later starts. */
typedef struct {
    unsigned char view[LAYOUT_MAX_WORKSPACES][LAYOUT_MAX_PANES], buf;
} Cursors;

static Cursors cursors_at_end(SoapEditor *ed, const Buffer *b)
{
    Cursors c = { 0 };
    Geometry g;
    layout_sync(&ed->layout);
    editor_geometry(ed, &g);
    for (size_t w = 0; w < ed->layout.nws; w++)
        for (size_t p = 0; p < ed->layout.ws[w].npanes; p++) {
            const View *v = &ed->layout.ws[w].panes[p].view;
            int width = w == ed->layout.active ? g.pane_w[p] - editor_gutter_width(b) : 0;
            c.view[w][p] = v->buf == b && at_end(b, v->cur, width);
        }
    c.buf = (unsigned char)at_end(b, b->cur, 0);
    return c;
}

static void move_cursors(SoapEditor *ed, Buffer *b, Cursors c, Pos to)
{
    layout_sync(&ed->layout); /* the focused window's cursor is the buffer's */
    View *here = layout_buf(&ed->layout) == b ? layout_view(&ed->layout) : NULL;
    /* not under a selection or an operator that started from it */
    int held = here && ((ed->mode != MODE_NORMAL && ed->mode != MODE_TREE) || ed->op);
    for (size_t w = 0; w < ed->layout.nws; w++)
        for (size_t p = 0; p < ed->layout.ws[w].npanes; p++) {
            View *v = &ed->layout.ws[w].panes[p].view;
            if (v->buf != b || !c.view[w][p] || (held && v == here))
                continue;
            v->cur = to;
            c.buf = 1;
        }
    if (here)
        b->cur = here->cur;
    else if (c.buf)
        b->cur = to;
}

static void move_all(SoapEditor *ed, Buffer *b, Pos to)
{
    Cursors all;
    memset(&all, 1, sizeof all);
    move_cursors(ed, b, all, to);
}

/* ---- text ------------------------------------------------------------------------------------ */

void ai_ui_append(SoapEditor *ed, const char *text, size_t len)
{
    Buffer *b = ed->ai->transcript;
    size_t last = b->nlines - 1;
    Cursors following = cursors_at_end(ed, b); /* before there is more */
    if (buffer_insert_text(b, (Pos){ last, buffer_line(b, last)->len }, text, len, NULL) < 0)
        editor_error(ed, "Out of memory: the Transcript is incomplete");
    b->dirty = 0;
    move_cursors(ed, b, following, last_char(b));
}

void ai_ui_add_block(SoapEditor *ed)
{
    const AiChat *c = &ed->ai->chat;
    AiStrBuf text = { 0 }; /* freed below */
    ai_chat_block_text(c, c->n - 1, &text);
    ai_ui_append(ed, ai_strbuf_str(&text), text.len);
    ai_strbuf_free(&text);
}

void ai_ui_to_end(SoapEditor *ed)
{
    move_all(ed, ed->ai->transcript, last_char(ed->ai->transcript));
}

void ai_ui_rebuild(SoapEditor *ed)
{
    AiStrBuf text = { 0 }; /* freed below */
    ai_chat_text(&ed->ai->chat, &text);
    if (text.oom || buffer_set_text(ed->ai->transcript, ai_strbuf_str(&text), text.len) < 0)
        editor_error(ed, "Out of memory: the Transcript is incomplete");
    ai_strbuf_free(&text);
    ai_ui_to_end(ed);
}

void ai_ui_clear_prompt(SoapEditor *ed)
{
    Buffer *b = ed->ai->prompt;
    if (buffer_snapshot(b) < 0)
        return; /* out of memory: rather keep the text than lose it */
    buffer_delete_range(b, (Pos){ 0, 0 }, (Pos){ b->nlines - 1, SIZE_MAX });
    move_all(ed, b, (Pos){ 0, 0 });
    if (layout_buf(&ed->layout) == b)
        ed->snap_pending = 1; /* still in INSERT: the next message is its own undo step */
}

int ai_ui_add_to_prompt(SoapEditor *ed, const char *text, size_t len)
{
    Buffer *b = ed->ai->prompt;
    Pos end = { b->nlines - 1, buffer_line(b, b->nlines - 1)->len };
    if (buffer_snapshot(b) < 0)
        return -1;
    if ((end.row || end.col) && buffer_insert_text(b, end, "\n\n", 2, &end) < 0)
        return -1;
    if (buffer_insert_text(b, end, text, len, &end) < 0)
        return -1;
    move_all(ed, b, last_char(b));
    return 0;
}
