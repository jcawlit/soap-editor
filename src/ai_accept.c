/* ai_accept.c — hunks go from the overlay into the live file: a Buffer, as one
 * undo step. Nothing is written to disk; :w does that. See ai_accept.h. */
#include "ai_accept.h"

#include <errno.h>
#include <string.h>

#include "ai.h"
#include "editor.h"
#include "syntax.h"

/* ---- the live file ------------------------------------------------------------------------ */

/* The file's Buffer: the open or parked one, else it is loaded and *fresh is
 * set: then the caller owns it. NULL + why. */
static Buffer *live_buffer(SoapEditor *ed, const AiStaged *s, int *fresh, AiStrBuf *why)
{
    AiFs fs;
    AiPath p;
    Buffer *b = NULL;
    *fresh = 0;
    /* looked up again: a folder may be a link now that leads elsewhere */
    int rc = ai_fs_init(&fs, ed->ai->root, why);
    rc = rc == 0 ? ai_fs_find(&fs, s->path, &p, why) : rc;
    ai_fs_free(&fs);
    if (rc < 0)
        return NULL;
    if (strcmp(p.rel, s->path) != 0) {
        ai_strbuf_puts(why, "it is a link now");
        return NULL;
    }
    b = layout_find_buffer(&ed->layout, p.full);
    if (b) { /* without edits it is what the disk has: that may be newer */
        if (b->dirty || buffer_disk_state(b) != DISK_CHANGED || buffer_reload(b) == 0)
            return b;
        ai_strbuf_puts(why, strerror(errno));
        return NULL;
    }
    b = buffer_new();
    if (!b || buffer_load(b, p.full) < 0) {
        ai_strbuf_puts(why, b ? strerror(errno) : "out of memory");
        buffer_free(b);
        return NULL;
    }
    b->syntax = syntax_for_path(b->path);
    *fresh = 1;
    return b;
}

static int has_text(const Buffer *b, const AiStrBuf *want)
{
    AiStrBuf text = { 0 }; /* freed below */
    ai_buffer_text(b, &text);
    int same = !text.oom && text.len == want->len &&
               memcmp(ai_strbuf_str(&text), ai_strbuf_str(want), want->len) == 0;
    ai_strbuf_free(&text);
    return same;
}

/* ---- changing it ---------------------------------------------------------------------------- */

/* Put `text` (m whole lines) in the place of n lines. 0 or -1. */
static int replace_lines(Buffer *b, size_t at, size_t n, const char *text, size_t len, size_t m)
{
    if (b->nlines == 1 && !b->lines[0].len)
        n = 1; /* an empty file is one empty line */
    if (!m)
        return n ? buffer_delete_lines(b, at, n) : 0;
    if (n) {
        size_t last = at + n - 1;
        return buffer_delete_range(b, (Pos){ at, 0 }, (Pos){ last, b->lines[last].len }) < 0
                   ? -1 : buffer_insert_text(b, (Pos){ at, 0 }, text, len - 1, NULL);
    }
    if (at < b->nlines)
        return buffer_insert_text(b, (Pos){ at, 0 }, text, len, NULL);
    Pos end = { b->nlines - 1, b->lines[b->nlines - 1].len };
    return buffer_insert_text(b, end, "\n", 1, &end) < 0
               ? -1 : buffer_insert_text(b, end, text, len - 1, NULL);
}

static void move_cursor(Pos *cur, size_t at, size_t n, size_t m)
{
    if (cur->row >= at + n)
        cur->row = cur->row - n + m;
    else if (cur->row >= at + m)
        cur->row = at + m;
}

/* n lines became m: cursors below stay on their text, in every window. */
static void move_cursors(SoapEditor *ed, Buffer *b, size_t at, size_t n, size_t m)
{
    for (size_t w = 0; w < ed->layout.nws; w++)
        for (size_t p = 0; p < ed->layout.ws[w].npanes; p++) {
            View *v = &ed->layout.ws[w].panes[p].view;
            if (v->buf == b)
                move_cursor(&v->cur, at, n, m);
        }
    move_cursor(&b->cur, at, n, m);
}

/* Change only the lines that differ: the context of a hunk stays as it is,
 * and so do cursors in it. */
static int put_hunk(SoapEditor *ed, Buffer *b, const AiStaged *s, AiHunk h)
{
    size_t len, old_len;
    const char *old = ai_text_lines(&s->base, h.old_at, h.old_n, &old_len);
    const char *text = ai_text_lines(&s->staged, h.new_at, h.new_n, &len);
    size_t same = 0; /* bytes at the start of both, in whole lines */
    for (size_t i = 0; i < len && i < old_len && text[i] == old[i]; i++)
        if (text[i] == '\n') {
            same = i + 1;
            h.old_at++, h.old_n--, h.new_n--;
        }
    old += same, old_len -= same;
    text += same, len -= same;
    while (h.old_n && h.new_n) { /* ...and at the end */
        size_t a = old_len - 1, c = len - 1;
        while (a && old[a - 1] != '\n')
            a--;
        while (c && text[c - 1] != '\n')
            c--;
        if (old_len - a != len - c || memcmp(old + a, text + c, len - c) != 0)
            break;
        old_len = a, len = c;
        h.old_n--, h.new_n--;
    }
    Pos cur = b->cur;
    int rc = replace_lines(b, h.old_at, h.old_n, text, len, h.new_n);
    b->cur = cur;
    move_cursors(ed, b, h.old_at, h.old_n, h.new_n);
    return rc;
}

/* All of it or nothing; `want` is what must come out. */
static int change(SoapEditor *ed, Buffer *b, const AiStaged *s, const AiHunk *h, size_t n,
                  const AiStrBuf *want)
{
    layout_sync(&ed->layout);
    if (buffer_snapshot(b) < 0)
        return -1;
    int dirty = b->dirty, rc = 0;
    for (size_t i = n; rc == 0 && i-- > 0;) /* from the end: the rows above stay right */
        rc = put_hunk(ed, b, s, h[i]);
    if (rc == 0 && has_text(b, want)) {
        b->dirty = 1;
    } else {
        buffer_undo(b);
        b->dirty = dirty;
        rc = -1;
    }
    for (size_t w = 0; w < ed->layout.nws; w++)
        for (size_t p = 0; p < ed->layout.ws[w].npanes; p++) {
            View *v = &ed->layout.ws[w].panes[p].view;
            if (v->buf == b && v->cur.row >= b->nlines)
                v->cur = (Pos){ b->nlines - 1, 0 };
        }
    buffer_clamp(b, 0);
    return rc;
}

/* ---- accept --------------------------------------------------------------------------------- */

int ai_accept(SoapEditor *ed, AiStaged *s, const AiHunk *h, size_t n, AiStrBuf *why)
{
    AiStrBuf base = { 0 }; /* s takes it; freed here if not */
    int fresh, rc = -1;
    Buffer *b = live_buffer(ed, s, &fresh, why);
    if (!b)
        return -1;
    ai_diff_apply(&s->base, &s->staged, h, n, &base);
    ai_text_normalize(&base);
    if (!has_text(b, &s->base))
        ai_strbuf_puts(why, s->is_new ? "there is a file with that name now"
                                      : "it has changed since the AI read it");
    else if (base.oom || change(ed, b, s, h, n, &base) < 0 ||
             (fresh && layout_park(&ed->layout, b) < 0))
        ai_strbuf_puts(why, "out of memory");
    else
        rc = layout_is_parked(&ed->layout, b);
    if (rc < 0) {
        ai_strbuf_free(&base);
        if (fresh)
            buffer_free(b);
        return -1;
    }
    ai_strbuf_free(&s->base);
    s->base = base;
    s->is_new = 0;
    return rc;
}
