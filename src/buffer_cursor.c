/* buffer_cursor.c — edits and column helpers relative to the cursor. These
 * are thin layers over buffer.c's position-based editing API. */
#include "buffer.h"

#include <string.h>

/* The cursor may sit past the text after an edit elsewhere; pin it first. */
static Pos clamp_pos(const Buffer *b, Pos p)
{
    if (p.row >= b->nlines)
        p.row = b->nlines - 1;
    if (p.col > b->lines[p.row].len)
        p.col = b->lines[p.row].len;
    return p;
}

/* ---- editing at the cursor ------------------------------------------------ */

int buffer_insert_char(Buffer *b, char c)
{
    return buffer_insert_text(b, b->cur, &c, 1, &b->cur);
}

int buffer_newline(Buffer *b)
{
    return buffer_insert_text(b, b->cur, "\n", 1, &b->cur);
}

int buffer_backspace(Buffer *b)
{
    Pos c = clamp_pos(b, b->cur);
    if (c.col > 0) {
        Pos from = { c.row, buffer_prev_col(&b->lines[c.row], c.col) };
        return buffer_delete_range(b, from, c) < 0 ? -1 : 1;
    }
    if (c.row == 0)
        return 0;
    Pos from = { c.row - 1, b->lines[c.row - 1].len };
    return buffer_delete_range(b, from, c) < 0 ? -1 : 1;
}

int buffer_delete_char(Buffer *b, int join_lines)
{
    Pos c = clamp_pos(b, b->cur);
    const Line *l = &b->lines[c.row];
    if (c.col < l->len) {
        Pos to = { c.row, buffer_next_col(l, c.col) };
        return buffer_delete_range(b, c, to) < 0 ? -1 : 1;
    }
    if (!join_lines || c.row + 1 >= b->nlines)
        return 0;
    return buffer_delete_range(b, c, (Pos){ c.row + 1, 0 }) < 0 ? -1 : 1;
}

/* ---- cursor helpers --------------------------------------------------------- */

size_t buffer_next_col(const Line *l, size_t col)
{
    if (col >= l->len)
        return l->len;
    col++;
    while (col < l->len && utf8_cont(l->s[col]))
        col++;
    return col;
}

size_t buffer_prev_col(const Line *l, size_t col)
{
    if (col == 0)
        return 0;
    col--;
    while (col > 0 && utf8_cont(l->s[col]))
        col--;
    return col;
}

void buffer_clamp(Buffer *b, int allow_eol)
{
    if (b->cur.row >= b->nlines)
        b->cur.row = b->nlines - 1;
    const Line *l = &b->lines[b->cur.row];
    size_t max = allow_eol ? l->len : buffer_prev_col(l, l->len);
    if (b->cur.col > max)
        b->cur.col = max;
    while (b->cur.col > 0 && b->cur.col < l->len && utf8_cont(l->s[b->cur.col]))
        b->cur.col--;
}

size_t buffer_display_col(const Line *l, size_t col, size_t tab_width)
{
    size_t x = 0;
    for (size_t i = 0; i < col && i < l->len; i++) {
        if (l->s[i] == '\t')
            x += tab_width - x % tab_width;
        else if (!utf8_cont(l->s[i]))
            x++;
    }
    return x;
}
