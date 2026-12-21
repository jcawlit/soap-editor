/* motion.c — cursor motions. See motion.h. */
#include "motion.h"

#include <ctype.h>
#include <stdint.h>
#include <string.h>


int motion_char_class(char ch)
{
    unsigned char c = (unsigned char)ch;
    if (c == ' ' || c == '\t')
        return CLS_SPACE;
    if (c >= 0x80 || isalnum(c) || c == '_')
        return CLS_WORD;
    return CLS_PUNCT;
}

/* End of line counts as whitespace, so words never span lines. */
static int class_at(const Buffer *b, Pos p)
{
    const Line *l = &b->lines[p.row];
    return p.col < l->len ? motion_char_class(l->s[p.col]) : CLS_SPACE;
}

static void set_col(Buffer *b, size_t col, int allow_eol)
{
    b->cur.col = col;
    buffer_clamp(b, allow_eol);
}

void motion_left(Buffer *b)
{
    set_col(b, buffer_prev_col(buffer_line(b, b->cur.row), b->cur.col), 1);
}

void motion_right(Buffer *b, int allow_eol)
{
    const Line *l = buffer_line(b, b->cur.row);
    size_t next = buffer_next_col(l, b->cur.col);
    size_t max = allow_eol ? l->len : buffer_prev_col(l, l->len);
    if (next <= max)
        set_col(b, next, allow_eol);
}

/* The sticky column survives only consecutive vertical moves: once anything
 * else moves the cursor, the current column becomes the new sticky one. */
static void remember_col(Buffer *b, size_t want)
{
    b->want_col = want;
    b->want_at = b->cur;
}

void motion_vertical(Buffer *b, long delta, int allow_eol)
{
    if (b->cur.row != b->want_at.row || b->cur.col != b->want_at.col)
        b->want_col = b->cur.col;
    size_t row = b->cur.row;
    if (delta < 0) {
        size_t d = (size_t)-delta;
        row = d > row ? 0 : row - d;
    } else {
        row += (size_t)delta;
        if (row >= b->nlines)
            row = b->nlines - 1;
    }
    size_t want = b->want_col;
    b->cur.row = row;
    b->cur.col = want;
    buffer_clamp(b, allow_eol);
    remember_col(b, want);
}

void motion_line_start(Buffer *b) { set_col(b, 0, 0); }

void motion_line_end(Buffer *b, int allow_eol)
{
    set_col(b, buffer_line(b, b->cur.row)->len, allow_eol);
    remember_col(b, SIZE_MAX); /* stick to line ends while moving j/k */
}

void motion_top(Buffer *b)
{
    b->cur.row = 0;
    set_col(b, 0, 0);
}

void motion_bottom(Buffer *b)
{
    b->cur.row = b->nlines - 1;
    set_col(b, 0, 0);
}

/* w: skip the rest of the current word, then whitespace (crossing lines).
 * An empty line counts as a word, as in Vim. */
void motion_word_next(Buffer *b)
{
    Pos p = b->cur;
    const Line *l = &b->lines[p.row];
    int start = class_at(b, p);
    if (start != CLS_SPACE)
        while (p.col < l->len && motion_char_class(l->s[p.col]) == start)
            p.col = buffer_next_col(l, p.col);
    for (;;) {
        l = &b->lines[p.row];
        if (p.col < l->len) {
            if (motion_char_class(l->s[p.col]) != CLS_SPACE)
                break;
            p.col++;
            continue;
        }
        if (p.row + 1 >= b->nlines)
            break;
        p.row++;
        p.col = 0;
        if (b->lines[p.row].len == 0)
            break;
    }
    b->cur = p;
    set_col(b, p.col, 0);
}

/* Step one position back; the end of the previous line is a valid stop. */
int motion_step_back(const Buffer *b, Pos *p)
{
    if (p->col > 0) {
        p->col = buffer_prev_col(&b->lines[p->row], p->col);
        return 1;
    }
    if (p->row == 0)
        return 0;
    p->row--;
    p->col = b->lines[p->row].len;
    return 1;
}

/* b: back over whitespace, then to the start of the word before it. */
void motion_word_prev(Buffer *b)
{
    Pos p = b->cur;
    if (!motion_step_back(b, &p))
        return;
    while (class_at(b, p) == CLS_SPACE) {
        if (b->lines[p.row].len == 0 || !motion_step_back(b, &p))
            goto done;
    }
    const Line *l = &b->lines[p.row];
    int cls = motion_char_class(l->s[p.col]);
    while (p.col > 0) {
        size_t q = buffer_prev_col(l, p.col);
        if (motion_char_class(l->s[q]) != cls)
            break;
        p.col = q;
    }
done:
    b->cur = p;
    set_col(b, p.col, 0);
}

/* Step one position forward; the end of a line is a stop before the next. */
int motion_step_fwd(const Buffer *b, Pos *p)
{
    const Line *l = &b->lines[p->row];
    if (p->col < l->len) {
        p->col = buffer_next_col(l, p->col);
        return 1;
    }
    if (p->row + 1 >= b->nlines)
        return 0;
    p->row++;
    p->col = 0;
    return 1;
}

/* e: forward to the last character of the current or next word. */
void motion_word_end(Buffer *b)
{
    Pos p = b->cur;
    if (!motion_step_fwd(b, &p))
        return;
    while (class_at(b, p) == CLS_SPACE)
        if (!motion_step_fwd(b, &p))
            return;
    const Line *l = &b->lines[p.row];
    int cls = motion_char_class(l->s[p.col]);
    for (;;) {
        size_t q = buffer_next_col(l, p.col);
        if (q >= l->len || motion_char_class(l->s[q]) != cls)
            break;
        p.col = q;
    }
    b->cur = p;
    set_col(b, p.col, 0);
}

/* W / B / E: whitespace-delimited WORD motions. */
void motion_WORD_next(Buffer *b)
{
    Pos p = b->cur;
    const Line *l = &b->lines[p.row];
    if (l->len == 0) {
        if (p.row + 1 < b->nlines)
            p = (Pos){ p.row + 1, 0 };
        else
            return;
    } else {
        while (p.col < l->len && class_at(b, p) != CLS_SPACE)
            p.col = buffer_next_col(l, p.col);
    }
    for (;;) {
        l = &b->lines[p.row];
        while (p.col < l->len && class_at(b, p) == CLS_SPACE)
            p.col = buffer_next_col(l, p.col);
        if (p.col < l->len || p.row + 1 >= b->nlines)
            break;
        p = (Pos){ p.row + 1, 0 };
        if (b->lines[p.row].len == 0)
            break;
    }
    b->cur = p;
    buffer_clamp(b, 0);
    set_col(b, b->cur.col, 0);
}

void motion_WORD_prev(Buffer *b)
{
    Pos p = b->cur;
    if (!motion_step_back(b, &p))
        return;
    while (class_at(b, p) == CLS_SPACE) {
        if (b->lines[p.row].len == 0 || !motion_step_back(b, &p))
            goto done;
    }
    const Line *l = &b->lines[p.row];
    while (p.col > 0) {
        size_t q = buffer_prev_col(l, p.col);
        if (motion_char_class(l->s[q]) == CLS_SPACE)
            break;
        p.col = q;
    }
done:
    b->cur = p;
    set_col(b, p.col, 0);
}

void motion_WORD_end(Buffer *b)
{
    Pos p = b->cur;
    if (!motion_step_fwd(b, &p))
        return;
    while (class_at(b, p) == CLS_SPACE)
        if (!motion_step_fwd(b, &p))
            return;
    const Line *l = &b->lines[p.row];
    for (;;) {
        size_t q = buffer_next_col(l, p.col);
        if (q >= l->len || motion_char_class(l->s[q]) == CLS_SPACE)
            break;
        p.col = q;
    }
    b->cur = p;
    set_col(b, p.col, 0);
}

static int blank_line(const Line *l)
{
    for (size_t i = 0; i < l->len; i++)
        if (l->s[i] != ' ' && l->s[i] != '\t')
            return 0;
    return 1;
}

/* }: next blank line (or end of file). */
void motion_para_next(Buffer *b)
{
    size_t r = b->cur.row;
    while (r + 1 < b->nlines && blank_line(&b->lines[r]))
        r++;
    while (r + 1 < b->nlines && !blank_line(&b->lines[r]))
        r++;
    b->cur = (Pos){ r, 0 };
    set_col(b, 0, 0);
}

/* {: previous blank line (or top of file). */
void motion_para_prev(Buffer *b)
{
    size_t r = b->cur.row;
    while (r > 0 && blank_line(&b->lines[r]))
        r--;
    while (r > 0 && !blank_line(&b->lines[r]))
        r--;
    b->cur = (Pos){ r, 0 };
    set_col(b, 0, 0);
}

void motion_first_nonblank(Buffer *b)
{
    const Line *l = buffer_line(b, b->cur.row);
    size_t c = 0;
    while (c < l->len && (l->s[c] == ' ' || l->s[c] == '\t'))
        c++;
    set_col(b, c, 0);
}

/* Scan from `p` (on an open or close bracket) for its partner. */
int motion_partner(const Buffer *b, Pos p, Pos *out)
{
    char ch = b->lines[p.row].s[p.col];
    const char *k = strchr(MOTION_PAIRS, ch);
    int open = (k - MOTION_PAIRS) % 2 == 0;
    char mate = open ? k[1] : k[-1];
    long depth = 0;
    for (;;) {
        const Line *l = &b->lines[p.row];
        if (p.col < l->len) {
            if (l->s[p.col] == ch)
                depth++;
            else if (l->s[p.col] == mate && --depth == 0) {
                *out = p;
                return 1;
            }
        }
        if (!(open ? motion_step_fwd(b, &p) : motion_step_back(b, &p)))
            return 0;
    }
}

int motion_match_pair(Buffer *b)
{
    const Line *l = buffer_line(b, b->cur.row);
    Pos p = b->cur, to;
    while (p.col < l->len && !(l->s[p.col] && strchr(MOTION_PAIRS, l->s[p.col])))
        p.col++;
    if (p.col >= l->len || !motion_partner(b, p, &to))
        return 0;
    b->cur = to;
    set_col(b, to.col, 0);
    return 1;
}

int motion_find_char(Buffer *b, char ch, int forward, int till, int again, size_t count)
{
    const Line *l = buffer_line(b, b->cur.row);
    size_t c = b->cur.col, hit = c;
    if (count == 0)
        count = 1;
    /* ; after t would stop at once on the same char: start one further */
    if (again && till && c < l->len && ((forward && c + 1 < l->len && l->s[c + 1] == ch) ||
                               (!forward && c > 0 && l->s[c - 1] == ch)))
        c = forward ? c + 1 : c - 1;
    while (count) {
        if (forward ? c + 1 >= l->len : c == 0)
            return 0;
        c = forward ? c + 1 : c - 1;
        if (l->s[c] == ch) {
            hit = c;
            count--;
        }
    }
    if (till)
        hit = forward ? hit - 1 : hit + 1;
    set_col(b, hit, 0);
    return 1;
}
