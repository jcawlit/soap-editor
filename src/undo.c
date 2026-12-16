/* undo.c — snapshot-based undo/redo for Buffer (declared in buffer.h).
 *
 * Simple by design: before each change we copy every line. Callers group
 * changes (a whole insert session is one snapshot), so this stays cheap for
 * the files a terminal editor typically handles. UNDO_LIMIT caps memory.
 */
#include "buffer.h"

#include <stdlib.h>
#include <string.h>

static void snap_free(Snapshot *s)
{
    for (size_t i = 0; i < s->nlines; i++)
        free(s->lines[i].s);
    free(s->lines);
    s->lines = NULL;
    s->nlines = 0;
}

static int snap_take(const Buffer *b, Snapshot *s)
{
    s->lines = malloc(b->nlines * sizeof(Line));
    s->nlines = 0;
    if (!s->lines)
        return -1;
    for (size_t i = 0; i < b->nlines; i++) {
        const Line *src = &b->lines[i];
        char *p = malloc(src->len + 1);
        if (!p) {
            snap_free(s);
            return -1;
        }
        memcpy(p, src->s, src->len + 1);
        s->lines[i] = (Line){ p, src->len, 0 };
        s->nlines++;
    }
    s->cursor = b->cur;
    return 0;
}

/* Replace the buffer's text with the snapshot's (ownership moves). */
static void snap_restore(Buffer *b, Snapshot *s)
{
    for (size_t i = 0; i < b->nlines; i++)
        free(b->lines[i].s);
    free(b->lines);
    b->lines = s->lines;
    b->nlines = b->cap = s->nlines;
    b->cur = s->cursor;
    b->dirty = 1;
    b->edits++;
    b->hl_valid = 0;
    s->lines = NULL;
    s->nlines = 0;
}

static void stack_clear(SnapStack *st)
{
    for (size_t i = 0; i < st->len; i++)
        snap_free(&st->items[i]);
    free(st->items);
    *st = (SnapStack){ 0 };
}

static int stack_push(SnapStack *st, Snapshot *s)
{
    if (st->len == UNDO_LIMIT) { /* drop the oldest */
        snap_free(&st->items[0]);
        memmove(st->items, st->items + 1, (st->len - 1) * sizeof(Snapshot));
        st->len--;
    }
    if (st->len == st->cap) {
        size_t cap = st->cap ? st->cap * 2 : 8;
        if (cap > UNDO_LIMIT)
            cap = UNDO_LIMIT;
        Snapshot *p = realloc(st->items, cap * sizeof *p);
        if (!p)
            return -1;
        st->items = p;
        st->cap = cap;
    }
    st->items[st->len++] = *s;
    return 0;
}

int buffer_snapshot(Buffer *b)
{
    Snapshot s;
    if (snap_take(b, &s) < 0)
        return -1;
    if (stack_push(&b->undo, &s) < 0) {
        snap_free(&s);
        return -1;
    }
    stack_clear(&b->redo); /* a new change starts a new branch */
    return 0;
}

/* Move one step through history: save "now" onto `to`, restore top of `from`. */
static int travel(Buffer *b, SnapStack *from, SnapStack *to)
{
    if (from->len == 0)
        return -1;
    Snapshot now;
    if (snap_take(b, &now) < 0)
        return -1;
    if (stack_push(to, &now) < 0) {
        snap_free(&now);
        return -1;
    }
    snap_restore(b, &from->items[--from->len]);
    return 0;
}

int buffer_undo(Buffer *b) { return travel(b, &b->undo, &b->redo); }
int buffer_redo(Buffer *b) { return travel(b, &b->redo, &b->undo); }

void buffer_undo_drop(Buffer *b)
{
    if (b->undo.len)
        snap_free(&b->undo.items[--b->undo.len]);
}

void buffer_undo_clear(Buffer *b)
{
    stack_clear(&b->undo);
    stack_clear(&b->redo);
}
