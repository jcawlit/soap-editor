/* vterm_csi.c — CSI commands (cursor, erase, SGR, modes) and resizing. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vterm.h"
#include "vterm_impl.h"

static void move_to(VTerm *vt, int row, int col)
{
    vt->cy = vt_clamp(row, 0, vt->rows - 1);
    vt->cx = vt_clamp(col, 0, vt->cols - 1);
    vt->wrap_pending = 0;
}

static void erase_display(VTerm *vt, int mode)
{
    int from = mode == 0 ? vt->cy + 1 : 0, to = mode == 1 ? vt->cy : vt->rows;
    if (mode == 0)
        vt_clear_cells(vt, vt->cy, vt->cx, vt->cols);
    else if (mode == 1)
        vt_clear_cells(vt, vt->cy, 0, vt->cx + 1);
    for (int r = from; r < to; r++)
        vt_clear_cells(vt, r, 0, vt->cols);
}

static void erase_line(VTerm *vt, int mode)
{
    if (mode == 0)
        vt_clear_cells(vt, vt->cy, vt->cx, vt->cols);
    else if (mode == 1)
        vt_clear_cells(vt, vt->cy, 0, vt->cx + 1);
    else
        vt_clear_cells(vt, vt->cy, 0, vt->cols);
}

/* ICH (insert > 0) / DCH (insert < 0): shift the rest of the line. */
static void shift_chars(VTerm *vt, int n, int insert)
{
    VtCell *row = vt_at(vt, vt->cy, 0);
    n = vt_clamp(n, 1, vt->cols - vt->cx);
    size_t keep = (size_t)(vt->cols - vt->cx - n);
    if (insert) {
        memmove(row + vt->cx + n, row + vt->cx, keep * sizeof(VtCell));
        vt_clear_cells(vt, vt->cy, vt->cx, vt->cx + n);
    } else {
        memmove(row + vt->cx, row + vt->cx + n, keep * sizeof(VtCell));
        vt_clear_cells(vt, vt->cy, vt->cols - n, vt->cols);
    }
}

/* 38;5;n and 38;2;r;g;b (also 48;...). Returns params consumed after `i`.
 * 24-bit colours are kept exactly (a nested soap keeps its own theme). */
static int extended_color(const VTerm *vt, int i, unsigned int *out)
{
    if (i + 2 <= vt->nparams && vt->params[i + 1] == 5) {
        *out = (unsigned int)vt_clamp(vt->params[i + 2], 0, 255);
        return 2;
    }
    if (i + 4 <= vt->nparams && vt->params[i + 1] == 2) {
        unsigned int r = (unsigned int)vt_clamp(vt->params[i + 2], 0, 255),
                     g = (unsigned int)vt_clamp(vt->params[i + 3], 0, 255),
                     b = (unsigned int)vt_clamp(vt->params[i + 4], 0, 255);
        *out = VT_RGB | r << 16 | g << 8 | b;
        return 4;
    }
    return vt->nparams - i; /* malformed: ignore the rest */
}

static void sgr(VTerm *vt)
{
    VtCell *p = &vt->pen;
    for (int i = 0; i <= vt->nparams; i++) {
        int v = vt->params[i];
        if (v == 0)
            *p = (VtCell){ { 0 }, 0, 0, 0 };
        else if (v == 1) p->attr |= VT_BOLD;
        else if (v == 4) p->attr |= VT_UNDERLINE;
        else if (v == 7) p->attr |= VT_REVERSE;
        else if (v == 22) p->attr &= (unsigned char)~VT_BOLD;
        else if (v == 24) p->attr &= (unsigned char)~VT_UNDERLINE;
        else if (v == 27) p->attr &= (unsigned char)~VT_REVERSE;
        else if (v >= 30 && v <= 37) { p->fg = (unsigned int)(v - 30); p->attr |= VT_FG; }
        else if (v >= 90 && v <= 97) { p->fg = (unsigned int)(v - 82); p->attr |= VT_FG; }
        else if (v >= 40 && v <= 47) { p->bg = (unsigned int)(v - 40); p->attr |= VT_BG; }
        else if (v >= 100 && v <= 107) { p->bg = (unsigned int)(v - 92); p->attr |= VT_BG; }
        else if (v == 39) p->attr &= (unsigned char)~VT_FG;
        else if (v == 49) p->attr &= (unsigned char)~VT_BG;
        else if (v == 38) { i += extended_color(vt, i, &p->fg); p->attr |= VT_FG; }
        else if (v == 48) { i += extended_color(vt, i, &p->bg); p->attr |= VT_BG; }
    }
}

static void alt_screen(VTerm *vt, int on)
{
    size_t bytes = (size_t)vt->rows * (size_t)vt->cols * sizeof(VtCell);
    if (on && !vt->alt_saved) {
        vt->alt_saved = malloc(bytes); /* main screen; owned until we switch back */
        if (!vt->alt_saved)
            return;
        memcpy(vt->alt_saved, vt->grid, bytes);
        vt->saved_cx = vt->cx;
        vt->saved_cy = vt->cy;
        erase_display(vt, 2);
    } else if (!on && vt->alt_saved) {
        memcpy(vt->grid, vt->alt_saved, bytes);
        free(vt->alt_saved);
        vt->alt_saved = NULL;
        move_to(vt, vt->saved_cy, vt->saved_cx);
    }
}

static void set_modes(VTerm *vt, int on)
{
    if (vt->priv != '?')
        return; /* ANSI modes (insert, LNM) are not supported */
    for (int i = 0; i <= vt->nparams; i++) {
        switch (vt->params[i]) {
        case 1: vt->app_cursor = on; break;
        case 25: vt->cursor_hidden = !on; break;
        case 2004: vt->bracketed_paste = on; break;
        case 2026: vt->sync = on; break;
        case 47: case 1047: case 1049: alt_screen(vt, on); break;
        default: break;
        }
    }
}

static void report(VTerm *vt, unsigned char final)
{
    char buf[48];
    if (final == 'n' && vt->params[0] == 6) {
        snprintf(buf, sizeof buf, "\x1b[%d;%dR", vt->cy + 1, vt->cx + 1);
        vt_reply(vt, buf);
    } else if (final == 'n' && vt->params[0] == 5) {
        vt_reply(vt, "\x1b[0n");
    } else if (final == 'c' && vt->priv == 0) {
        vt_reply(vt, "\x1b[?1;2c"); /* "VT100 with advanced video" */
    }
}

/* DECRQM: "do you know mode N?" Programs ask before using ?2026. */
static void report_mode(VTerm *vt)
{
    char buf[48];
    int m = vt->params[0];
    int on = m == 1 ? vt->app_cursor : m == 25 ? !vt->cursor_hidden
             : m == 2004 ? vt->bracketed_paste : m == 2026 ? vt->sync : -1;
    snprintf(buf, sizeof buf, "\x1b[?%d;%d$y", m, on < 0 ? 0 : on ? 1 : 2);
    vt_reply(vt, buf);
}

static void set_region(VTerm *vt)
{
    int top = vt_param(vt, 0, 1) - 1, bot = vt_param(vt, 1, vt->rows) - 1;
    if (top < bot && bot < vt->rows) {
        vt->top = top;
        vt->bot = bot;
    } else {
        vt->top = 0;
        vt->bot = vt->rows - 1;
    }
    move_to(vt, 0, 0);
}

/* IL / DL: only when the cursor is inside the scroll region. */
static void insert_lines(VTerm *vt, int n, int insert)
{
    if (vt->cy < vt->top || vt->cy > vt->bot)
        return;
    n = vt_clamp(n, 1, vt->bot - vt->cy + 1);
    if (insert)
        vt_scroll_down(vt, vt->cy, vt->bot, n);
    else
        vt_scroll_up(vt, vt->cy, vt->bot, n, 0);
    vt->cx = 0;
}

void vt_csi(VTerm *vt, unsigned char f)
{
    int n = vt_param(vt, 0, 1);
    switch (f) {
    case 'A': move_to(vt, vt->cy - n, vt->cx); break;
    case 'B': case 'e': move_to(vt, vt->cy + n, vt->cx); break;
    case 'C': case 'a': move_to(vt, vt->cy, vt->cx + n); break;
    case 'D': move_to(vt, vt->cy, vt->cx - n); break;
    case 'E': move_to(vt, vt->cy + n, 0); break;
    case 'F': move_to(vt, vt->cy - n, 0); break;
    case 'G': case '`': move_to(vt, vt->cy, n - 1); break;
    case 'd': move_to(vt, n - 1, vt->cx); break;
    case 'H': case 'f': move_to(vt, n - 1, vt_param(vt, 1, 1) - 1); break;
    case 'J': erase_display(vt, vt->params[0]); break;
    case 'K': erase_line(vt, vt->params[0]); break;
    case 'X': vt_clear_cells(vt, vt->cy, vt->cx, vt->cx + n); break;
    case '@': shift_chars(vt, n, 1); break;
    case 'P': shift_chars(vt, n, 0); break;
    case 'L': insert_lines(vt, n, 1); break;
    case 'M': insert_lines(vt, n, 0); break;
    case 'S': vt_scroll_up(vt, vt->top, vt->bot, vt_clamp(n, 1, vt->rows), 0); break;
    case 'T': vt_scroll_down(vt, vt->top, vt->bot, vt_clamp(n, 1, vt->rows)); break;
    case 'm': if (vt->priv == 0) sgr(vt); break;
    case 'r': set_region(vt); break;
    case 's': vt->saved_cx = vt->cx; vt->saved_cy = vt->cy; break;
    case 'u': move_to(vt, vt->saved_cy, vt->saved_cx); break;
    case 'h': set_modes(vt, 1); break;
    case 'l': set_modes(vt, 0); break;
    case 'n': case 'c': report(vt, f); break;
    case 'p': if (vt->priv == '?' && vt->interm == '$') report_mode(vt); break;
    default: break;
    }
}

/* ---- resize ---------------------------------------------------------------------------- */

/* Copy rows [skip, old_rows) of `old` into a new rows x cols grid, top-left aligned. */
static VtCell *regrid(const VtCell *old, int old_rows, int old_cols, int skip, int rows, int cols)
{
    VtCell *g = calloc((size_t)rows * (size_t)cols, sizeof(VtCell)); /* caller owns */
    if (!g)
        return NULL;
    int w = old_cols < cols ? old_cols : cols;
    for (int r = skip; r < old_rows && r - skip < rows; r++)
        memcpy(g + (size_t)(r - skip) * (size_t)cols, old + (size_t)r * (size_t)old_cols,
               (size_t)w * sizeof(VtCell));
    return g;
}

int vterm_resize(VTerm *vt, int rows, int cols)
{
    rows = rows < 1 ? 1 : rows;
    cols = cols < 1 ? 1 : cols;
    if (rows == vt->rows && cols == vt->cols)
        return 0;
    int skip = vt->cy >= rows ? vt->cy - rows + 1 : 0; /* keep the cursor on screen */
    VtCell *g = regrid(vt->grid, vt->rows, vt->cols, skip, rows, cols);
    VtCell *alt = vt->alt_saved ? regrid(vt->alt_saved, vt->rows, vt->cols, 0, rows, cols) : NULL;
    if (!g || (vt->alt_saved && !alt)) {
        free(g);
        free(alt);
        return -1;
    }
    for (int r = 0; r < skip; r++)
        vt_push_scrollback(vt, vt_at(vt, r, 0)); /* uses the old cols */
    free(vt->grid);
    free(vt->alt_saved);
    vt->grid = g;
    vt->alt_saved = alt;
    vt->rows = rows;
    vt->cols = cols;
    vt->cy -= skip;
    vt->cx = vt_clamp(vt->cx, 0, cols - 1);
    vt->saved_cy = vt_clamp(vt->saved_cy, 0, rows - 1);
    vt->saved_cx = vt_clamp(vt->saved_cx, 0, cols - 1);
    vt->top = 0;
    vt->bot = rows - 1;
    vt->wrap_pending = 0;
    return 0;
}
