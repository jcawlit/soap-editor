/* layout_tile.c — how a workspace's panes are arranged: columns of stacked
 * panes, sized by weights. Pure (no buffers, no screen), so every operation
 * is unit-tested. Invariants: panes[] is ordered by column, top to bottom,
 * columns are numbered 0..ncols-1 with none empty, and weights are > 0.
 */
#include "layout.h"

#include <stdint.h>
#include <string.h>

#define STEPS 20   /* one resize step = 1/20 of the width or column height */
#define MIN_PART 8 /* nothing shrinks below 1/8 of the total */

void tile_init(Workspace *w)
{
    memset(w->panes, 0, sizeof w->panes);
    w->npanes = 1;
    w->active = 0;
    w->panes[0].weight = LAYOUT_WEIGHT;
    for (int c = 0; c < LAYOUT_MAX_COLS; c++)
        w->width[c] = LAYOUT_WEIGHT;
}

int tile_ncols(const Workspace *w)
{
    return w->npanes ? w->panes[w->npanes - 1].col + 1 : 0;
}

/* Index of column c's first pane and its pane count. */
static size_t col_first(const Workspace *w, int c, size_t *count)
{
    size_t i = 0, n = 0;
    while (i < w->npanes && w->panes[i].col < c)
        i++;
    while (i + n < w->npanes && w->panes[i + n].col == c)
        n++;
    if (count)
        *count = n;
    return i;
}

static void equal_heights(Workspace *w, int c)
{
    for (size_t i = 0; i < w->npanes; i++)
        if (w->panes[i].col == c)
            w->panes[i].weight = LAYOUT_WEIGHT;
}

static void equal_widths(Workspace *w)
{
    for (int c = 0; c < LAYOUT_MAX_COLS; c++)
        w->width[c] = LAYOUT_WEIGHT;
}

void tile_equalize(Workspace *w)
{
    w->zoom = 0;
    equal_widths(w);
    for (int c = 0; c < tile_ncols(w); c++)
        equal_heights(w, c);
}

/* Make room for column `c` (columns c.. move right). */
static void open_column(Workspace *w, int c)
{
    for (size_t i = 0; i < w->npanes; i++)
        if (w->panes[i].col >= c)
            w->panes[i].col++;
    equal_widths(w);
}

/* Put `p` into column c at row `row` (clamped); returns its index. */
static size_t place(Workspace *w, const Pane *p, int c, size_t row)
{
    size_t n, first = col_first(w, c, &n);
    size_t at = first + (row < n ? row : n);
    memmove(&w->panes[at + 1], &w->panes[at], (w->npanes - at) * sizeof(Pane));
    w->panes[at] = *p;
    w->panes[at].col = c;
    w->npanes++;
    equal_heights(w, c);
    return at;
}

/* Take pane i out of the array; an emptied column closes up. */
static void unlink_pane(Workspace *w, size_t i)
{
    int c = w->panes[i].col;
    memmove(&w->panes[i], &w->panes[i + 1], (w->npanes - i - 1) * sizeof(Pane));
    w->npanes--;
    size_t n;
    col_first(w, c, &n);
    if (n == 0 && c < LAYOUT_MAX_COLS) {
        for (size_t k = 0; k < w->npanes; k++)
            if (w->panes[k].col > c)
                w->panes[k].col--;
        memmove(&w->width[c], &w->width[c + 1], (size_t)(LAYOUT_MAX_COLS - c - 1) * sizeof(int));
        w->width[LAYOUT_MAX_COLS - 1] = LAYOUT_WEIGHT;
    }
}

size_t tile_insert(Workspace *w, SplitDir dir)
{
    if (w->npanes >= LAYOUT_MAX_PANES)
        return SIZE_MAX;
    w->zoom = 0; /* a change of the arrangement shows all of it */
    int c = w->npanes ? w->panes[w->active].col : 0;
    if (dir == SPLIT_AUTO)
        dir = tile_ncols(w) < 2 ? SPLIT_RIGHT : SPLIT_BELOW;
    if (dir == SPLIT_RIGHT && tile_ncols(w) >= LAYOUT_MAX_COLS)
        dir = SPLIT_BELOW;
    Pane fresh;
    memset(&fresh, 0, sizeof fresh);
    fresh.weight = LAYOUT_WEIGHT;
    size_t row = w->npanes ? w->active - col_first(w, c, NULL) + 1 : 0;
    if (dir == SPLIT_RIGHT && w->npanes) {
        open_column(w, ++c);
        row = 0;
    }
    w->active = place(w, &fresh, c, row);
    return w->active;
}

void tile_remove(Workspace *w, size_t i)
{
    if (i >= w->npanes)
        return;
    int c = w->panes[i].col;
    w->zoom = 0;
    unlink_pane(w, i);
    if (w->active > i)
        w->active--;
    else if (w->active == i) /* prefer the pane that took its place in the column */
        w->active = i < w->npanes && w->panes[i].col == c ? i : i ? i - 1 : 0;
}

/* Move the active pane one column left/right (into that column's stack, at
 * the same height, or into a new edge column) or swap it up/down. */
int tile_move(Workspace *w, int dx, int dy)
{
    size_t a = w->active, n;
    int c = w->panes[a].col, ncols = tile_ncols(w);
    size_t row = a - col_first(w, c, &n);
    w->zoom = 0;
    if (dy) {
        if ((dy < 0 && row == 0) || (dy > 0 && row + 1 >= n))
            return -1;
        size_t b = dy < 0 ? a - 1 : a + 1;
        Pane tmp = w->panes[a];
        w->panes[a] = w->panes[b];
        w->panes[b] = tmp;
        int wt = w->panes[a].weight; /* sizes stay where they are */
        w->panes[a].weight = w->panes[b].weight;
        w->panes[b].weight = wt;
        w->active = b;
        return 0;
    }
    int tc = c + dx;
    int new_col = tc < 0 || tc >= ncols;
    if (new_col && (n < 2 || ncols >= LAYOUT_MAX_COLS))
        return -1; /* already alone at the edge, or no room for a column */
    Pane moving = w->panes[a];
    unlink_pane(w, a);
    if (n > 1)
        equal_heights(w, c);  /* the panes left behind share the column */
    else if (tc > c)
        tc--;                 /* the source column closed up */
    if (new_col) {
        tc = tc < 0 ? 0 : tile_ncols(w);
        open_column(w, tc);
    } else if (n == 1) {
        equal_widths(w);
    }
    w->active = place(w, &moving, tc, row);
    return 0;
}

/* Shift one step of weight between parts[i] and a neighbour. */
static int shift(int *parts[], size_t n, size_t i, int grow)
{
    if (n < 2)
        return -1;
    int total = 0;
    for (size_t k = 0; k < n; k++)
        total += *parts[k];
    int step = total / STEPS > 0 ? total / STEPS : 1, min = total / MIN_PART;
    size_t nb = i + 1 < n ? i + 1 : i - 1;
    int *from = grow ? parts[nb] : parts[i], *to = grow ? parts[i] : parts[nb];
    if (*from - step < min)
        return -1;
    *from -= step;
    *to += step;
    return 0;
}

int tile_resize(Workspace *w, int dx, int dy)
{
    int *parts[LAYOUT_MAX_PANES];
    size_t n = 0, me = 0;
    w->zoom = 0;
    int c = w->panes[w->active].col;
    if (dx) {
        for (int k = 0; k < tile_ncols(w); k++)
            parts[n++] = &w->width[k];
        return shift(parts, n, (size_t)c, dx > 0);
    }
    size_t first = col_first(w, c, &n);
    for (size_t k = 0; k < n; k++)
        parts[k] = &w->panes[first + k].weight;
    me = w->active - first;
    return shift(parts, n, me, dy > 0);
}

/* Split `len` cells into parts proportional to weights[0..n). */
static void divide(int len, const int *weights, size_t n, int *out)
{
    int total = 0, used = 0;
    for (size_t k = 0; k < n; k++)
        total += weights[k] > 0 ? weights[k] : 1;
    for (size_t k = 0; k < n; k++) {
        int part = k + 1 == n ? len - used
                              : (int)((long)len * (weights[k] > 0 ? weights[k] : 1) / total);
        out[k] = part > 0 ? part : 0;
        used += out[k];
    }
}

void tile_rects(const Workspace *w, Rect area, Rect *out)
{
    int ncols = tile_ncols(w), cw[LAYOUT_MAX_COLS];
    if (ncols < 1)
        return;
    divide(area.w - (ncols - 1), w->width, (size_t)ncols, cw);
    int x = area.x;
    for (int c = 0; c < ncols; c++) {
        size_t n, first = col_first(w, c, &n);
        int weights[LAYOUT_MAX_PANES], h[LAYOUT_MAX_PANES], y = area.y;
        for (size_t k = 0; k < n; k++)
            weights[k] = w->panes[first + k].weight;
        divide(area.h, weights, n, h);
        for (size_t k = 0; k < n; k++) {
            out[first + k] = (Rect){ x, y, cw[c], h[k] };
            y += h[k];
        }
        x += cw[c] + 1;
    }
}
