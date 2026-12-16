/* wrap.c — where long lines of prose break. See wrap.h. */
#include "wrap.h"

#include <ctype.h>

#include "soap.h" /* SOAP_TAB_WIDTH */

/* Bytes and columns of the character at i, drawn at screen column x. */
static size_t char_at(const Line *l, size_t i, int x, int *cells)
{
    size_t n = 1;
    while (i + n < l->len && utf8_cont(l->s[i + n]))
        n++;
    *cells = l->s[i] == '\t' ? SOAP_TAB_WIDTH - x % SOAP_TAB_WIDTH : 1;
    return n;
}

/* Leading space plus a list marker or quote sign: "  - ", "12. ", "> ". */
int wrap_indent(const Line *l, size_t start, int width)
{
    size_t i = 0, d;
    int x = 0, cells;
    if (start == 0)
        return 0;
    for (; i < l->len && (l->s[i] == ' ' || l->s[i] == '\t'); i++, x += cells)
        char_at(l, i, x, &cells);
    for (d = i; d < l->len && d - i < 9 && isdigit((unsigned char)l->s[d]); d++)
        ;
    if (d > i && d + 1 < l->len && (l->s[d] == '.' || l->s[d] == ')') && l->s[d + 1] == ' ')
        x += (int)(d - i) + 2;
    else if (i + 1 < l->len && l->s[i + 1] == ' ' &&
             (l->s[i] == '-' || l->s[i] == '*' || l->s[i] == '+' || l->s[i] == '>'))
        x += 2;
    return x <= width / 2 ? x : 0; /* keep room for the text */
}

size_t wrap_next(const Line *l, size_t start, int width)
{
    int x = wrap_indent(l, start, width), cells;
    int text = 0;
    size_t space = 0; /* after the last blank that fits */
    for (size_t i = start; i < l->len;) {
        size_t n = char_at(l, i, x, &cells);
        int blank = l->s[i] == ' ' || l->s[i] == '\t';
        if (x + cells > width && !blank) /* blanks may hang over the edge */
            return space ? space : i > start ? i : i + n;
        x += cells;
        i += n;
        text |= !blank;
        if (blank && text) /* not among the leading blanks */
            space = i;
    }
    return l->len;
}

size_t wrap_part_of(const Line *l, size_t col, int width)
{
    size_t start = 0, next;
    while ((next = wrap_next(l, start, width)) < l->len && next <= col)
        start = next;
    return start;
}

int wrap_column(const Line *l, size_t start, size_t col, int width)
{
    int x = wrap_indent(l, start, width), cells;
    for (size_t i = start; i < col && i < l->len;) {
        i += char_at(l, i, x, &cells);
        x += cells;
    }
    return x < width ? x : width > 0 ? width - 1 : 0; /* a blank over the edge */
}

static int step_down(const Buffer *b, WrapPos *p, int width)
{
    size_t next = wrap_next(&b->lines[p->row], p->start, width);
    if (next < b->lines[p->row].len)
        p->start = next;
    else if (p->row + 1 < b->nlines)
        *p = (WrapPos){ p->row + 1, 0 };
    else
        return 0;
    return 1;
}

static int step_up(const Buffer *b, WrapPos *p, int width)
{
    if (p->start) {
        p->start = wrap_part_of(&b->lines[p->row], p->start - 1, width);
        return 1;
    }
    if (p->row == 0)
        return 0;
    p->row--;
    p->start = wrap_part_of(&b->lines[p->row], b->lines[p->row].len, width);
    return 1;
}

size_t wrap_move(const Buffer *b, WrapPos *p, long delta, int width)
{
    size_t moved = 0, want = delta < 0 ? (size_t)-delta : (size_t)delta;
    while (moved < want && (delta < 0 ? step_up : step_down)(b, p, width))
        moved++;
    return moved;
}

WrapPos wrap_scroll(const Buffer *b, WrapPos top, Pos cur, size_t rows, int width)
{
    WrapPos at = { cur.row, wrap_part_of(&b->lines[cur.row], cur.col, width) };
    if (top.row >= b->nlines)
        top = (WrapPos){ b->nlines - 1, 0 };
    top.start = wrap_part_of(&b->lines[top.row], top.start, width); /* after a resize */
    if (at.row < top.row || (at.row == top.row && at.start <= top.start))
        return at;
    WrapPos lowest = at; /* the furthest up the top may be */
    if (rows)
        wrap_move(b, &lowest, -(long)(rows - 1), width);
    if (top.row < lowest.row || (top.row == lowest.row && top.start < lowest.start))
        return lowest;
    return top;
}
