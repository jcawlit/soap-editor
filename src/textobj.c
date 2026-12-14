/* textobj.c — text objects for operators and VISUAL: iw aw i" a" i( a( i{ a{ i[ a[.
 * Pure functions of buffer text, like motion.c. See motion.h. */
#include "motion.h"

#include <stdint.h>
#include <string.h>

static int word_object(const Buffer *b, Pos at, int around, Pos *from, Pos *to)
{
    const Line *l = &b->lines[at.row];
    if (l->len == 0)
        return 0;
    size_t s = at.col < l->len ? at.col : l->len - 1, e = s;
    int cls = motion_char_class(l->s[s]);
    while (s > 0 && motion_char_class(l->s[s - 1]) == cls)
        s--;
    while (e < l->len && motion_char_class(l->s[e]) == cls)
        e++;
    if (around && cls != CLS_SPACE) { /* aw: trailing blanks, else leading */
        size_t e2 = e;
        while (e2 < l->len && motion_char_class(l->s[e2]) == CLS_SPACE)
            e2++;
        if (e2 > e)
            e = e2;
        else
            while (s > 0 && motion_char_class(l->s[s - 1]) == CLS_SPACE)
                s--;
    }
    *from = (Pos){ at.row, s };
    *to = (Pos){ at.row, e };
    return 1;
}

/* i" a": the quoted string on the line around (or after) the cursor. */
static int quote_object(const Buffer *b, Pos at, char q, int around, Pos *from, Pos *to)
{
    const Line *l = &b->lines[at.row];
    size_t open = SIZE_MAX, i = 0;
    for (; i < l->len; i++) {
        if (l->s[i] == '\\' && open != SIZE_MAX) {
            i++;
            continue;
        }
        if (l->s[i] != q)
            continue;
        if (open == SIZE_MAX) {
            open = i;
        } else if (at.col <= i) {
            *from = (Pos){ at.row, around ? open : open + 1 };
            *to = (Pos){ at.row, around ? i + 1 : i };
            return 1;
        } else {
            open = SIZE_MAX;
        }
    }
    return 0;
}

/* i( a(: the innermost brackets around the cursor (across lines). */
static int bracket_object(const Buffer *b, Pos at, char open_ch, int around, Pos *from, Pos *to)
{
    char close_ch = strchr(MOTION_PAIRS, open_ch)[1];
    Pos p = at, open_at, close_at;
    long depth = 0; /* closing brackets passed on the way back */
    for (;;) {
        const Line *l = &b->lines[p.row];
        char c = p.col < l->len ? l->s[p.col] : '\0';
        if (c == close_ch && !(p.row == at.row && p.col == at.col))
            depth++;
        else if (c == open_ch && depth-- == 0)
            break;
        if (!motion_step_back(b, &p))
            return 0;
    }
    open_at = p;
    if (!motion_partner(b, open_at, &close_at))
        return 0;
    *from = open_at;
    *to = close_at;
    if (around) {
        to->col++;
    } else {
        motion_step_fwd(b, from);
        /* inner block on its own lines: keep the brackets' lines intact */
        if (from->col == b->lines[from->row].len && from->row < close_at.row) {
            *from = (Pos){ from->row + 1, 0 };
            if (close_at.row > from->row) {
                size_t c = 0;
                const Line *cl = &b->lines[close_at.row];
                while (c < close_at.col && (cl->s[c] == ' ' || cl->s[c] == '\t'))
                    c++;
                if (c == close_at.col) {
                    *to = (Pos){ close_at.row - 1, b->lines[close_at.row - 1].len };
                    return 2; /* whole lines */
                }
            }
        }
    }
    return 1;
}

int motion_text_object(const Buffer *b, Pos at, int obj, int around, Pos *from, Pos *to)
{
    switch (obj) {
    case 'w': return word_object(b, at, around, from, to);
    case '"': case '\'': case '`': return quote_object(b, at, (char)obj, around, from, to);
    case '(': case ')': case 'b': return bracket_object(b, at, '(', around, from, to);
    case '{': case '}': case 'B': return bracket_object(b, at, '{', around, from, to);
    case '[': case ']': return bracket_object(b, at, '[', around, from, to);
    default: return 0;
    }
}
