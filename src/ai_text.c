/* ai_text.c — the text in the Transcript, the Prompt, the Plan and the log, and
 * the cursors that follow an answer while it grows. See ai_ui.h. */
#include <stdint.h>
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"
#include "wrap.h"

#define LOG_MAX (8u << 20) /* bytes kept in the log */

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

void ai_ui_move_to(SoapEditor *ed, Buffer *b, Pos to) { move_all(ed, b, to); }

/* ---- text ------------------------------------------------------------------------------------ */

static Pos end_of(const Buffer *b)
{
    return (Pos){ b->nlines - 1, buffer_line(b, b->nlines - 1)->len };
}

static void incomplete(SoapEditor *ed, const Buffer *b)
{
    editor_error(ed, "Out of memory: %s is incomplete", b->path);
}

void ai_ui_append(SoapEditor *ed, Buffer *b, const char *text, size_t len)
{
    Cursors following = cursors_at_end(ed, b); /* before there is more */
    if (buffer_insert_text(b, end_of(b), text, len, NULL) < 0)
        incomplete(ed, b);
    b->dirty = 0;
    move_cursors(ed, b, following, last_char(b));
}

/* Lines have come or gone: rows from..to are now `now` rows more below
 * `from`. Cursors below them move along, those in them stay inside. */
static Pos shifted(const Buffer *b, Pos cur, size_t from, size_t to, size_t now)
{
    if (cur.row > to)
        cur.row = cur.row - to + from + now;
    else if (cur.row > from + now)
        cur.row = from + now;
    if (cur.row >= b->nlines)
        cur.row = b->nlines - 1;
    const Line *l = buffer_line(b, cur.row);
    if (cur.col > l->len)
        cur.col = l->len;
    while (cur.col && utf8_cont(l->s[cur.col]))
        cur.col--;
    return cur;
}

static void shift_cursors(SoapEditor *ed, Buffer *b, size_t from, size_t to, size_t now)
{
    for (size_t w = 0; w < ed->layout.nws; w++)
        for (size_t p = 0; p < ed->layout.ws[w].npanes; p++) {
            View *v = &ed->layout.ws[w].panes[p].view;
            if (v->buf == b)
                v->cur = shifted(b, v->cur, from, to, now);
        }
    const View *here = layout_buf(&ed->layout) == b ? layout_view(&ed->layout) : NULL;
    b->cur = here ? here->cur : shifted(b, b->cur, from, to, now);
}

void ai_ui_set_text(SoapEditor *ed, Buffer *b, const char *text, size_t len)
{
    Cursors following = cursors_at_end(ed, b);
    Pos cur = b->cur; /* buffer_set_text() puts it at the top */
    if (buffer_set_text(b, text, len) < 0)
        incomplete(ed, b);
    b->cur = cur;
    shift_cursors(ed, b, b->nlines, b->nlines, 0);
    move_cursors(ed, b, following, last_char(b));
}

int ai_ui_replace(SoapEditor *ed, Buffer *b, const char *text, size_t len)
{
    if (buffer_snapshot(b) < 0) {
        editor_error(ed, "Out of memory: %s is unchanged", b->path);
        return -1; /* rather keep the text than lose it */
    }
    buffer_delete_range(b, (Pos){ 0, 0 }, end_of(b));
    if (buffer_insert_text(b, (Pos){ 0, 0 }, text, len, NULL) < 0)
        incomplete(ed, b);
    b->dirty = 0;
    move_all(ed, b, (Pos){ 0, 0 });
    return 0;
}

void ai_ui_add_block(SoapEditor *ed)
{
    const AiChat *c = &ed->ai->chat;
    AiStrBuf text = { 0 }; /* freed below */
    ai_chat_block_text(c, c->n - 1, &text);
    ai_ui_append(ed, ed->ai->transcript, ai_strbuf_str(&text), text.len);
    ai_strbuf_free(&text);
}

static size_t count_breaks(const AiStrBuf *s)
{
    size_t n = 0;
    for (size_t i = 0; i < s->len; i++)
        n += s->s[i] == '\n';
    return n;
}

/* The blocks around it look as before, so their text says where it is. */
void ai_ui_update(SoapEditor *ed, size_t i)
{
    const AiChat *c = &ed->ai->chat;
    Buffer *b = ed->ai->transcript;
    AiStrBuf before = { 0 }, text = { 0 }, after = { 0 }; /* all freed below */
    for (size_t k = 0; k < c->n; k++)
        ai_chat_block_text(c, k, k < i ? &before : k == i ? &text : &after);
    size_t first = count_breaks(&before), last = b->nlines - 1 - count_breaks(&after);
    Pos from = { first, i ? buffer_line(b, first)->len : 0 };
    Cursors following = cursors_at_end(ed, b);
    if (before.oom || text.oom || after.oom ||
        buffer_delete_range(b, from, (Pos){ last, buffer_line(b, last)->len }) < 0 ||
        buffer_insert_text(b, from, ai_strbuf_str(&text), text.len, NULL) < 0)
        incomplete(ed, b);
    b->dirty = 0;
    shift_cursors(ed, b, first, last, count_breaks(&text));
    move_cursors(ed, b, following, last_char(b));
    ai_strbuf_free(&before);
    ai_strbuf_free(&text);
    ai_strbuf_free(&after);
}

void ai_ui_to_end(SoapEditor *ed)
{
    move_all(ed, ed->ai->transcript, last_char(ed->ai->transcript));
}

void ai_ui_rebuild(SoapEditor *ed)
{
    AiStrBuf text = { 0 }; /* freed below */
    ai_chat_text(&ed->ai->chat, &text);
    ai_ui_set_text(ed, ed->ai->transcript, ai_strbuf_str(&text), text.len);
    if (text.oom)
        incomplete(ed, ed->ai->transcript);
    ai_strbuf_free(&text);
}

void ai_ui_log(SoapEditor *ed, const AiBlock *call, const AiStrBuf *result)
{
    AiSession *ai = ed->ai;
    Buffer *b = ai->log;
    AiStrBuf text = { 0 }; /* freed below */
    ai_strbuf_puts(&text, ai->log_bytes ? "\n\n" : "");
    ai_strbuf_puts(&text, "── ");
    ai_strbuf_add_line(&text, ai_strbuf_str(&call->name), call->name.len, 40);
    ai_strbuf_puts(&text, " ");
    ai_strbuf_add_line(&text, ai_strbuf_str(&call->args), call->args.len, 500);
    ai_strbuf_puts(&text, "\n");
    ai_strbuf_add_clean(&text, ai_strbuf_str(result), result->len);
    size_t rows = 0, gone = 0;
    while (ai->log_bytes - gone + text.len > LOG_MAX && rows + 1 < b->nlines)
        gone += b->lines[rows++].len + 1;
    if (rows && buffer_delete_lines(b, 0, rows) == 0) {
        ai->log_bytes -= gone;
        layout_sync(&ed->layout);
        shift_cursors(ed, b, 0, rows, 0);
    }
    ai->log_bytes += text.len;
    ai_ui_append(ed, b, ai_strbuf_str(&text), text.len);
    ai_strbuf_free(&text);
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
    Pos end = end_of(b);
    int space = end.col && text[0] != '\n' && !strchr(" \t", buffer_line(b, end.row)->s[end.col - 1]);
    if (buffer_snapshot(b) < 0 ||
        (space && buffer_insert_text(b, end, " ", 1, &end) < 0) ||
        buffer_insert_text(b, end, text, len, &end) < 0)
        return -1;
    move_all(ed, b, last_char(b));
    return 0;
}
