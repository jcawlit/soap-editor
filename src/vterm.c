/* vterm.c — VT100/xterm screen emulation. See vterm.h for what is covered. */
#include "vterm.h"
#include "vterm_impl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ST_GROUND, ST_ESC, ST_CSI, ST_OSC, ST_OSC_TEXT, ST_OSC_ESC, ST_SKIP_ONE };

int vt_clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

VtCell *vt_at(VTerm *vt, int r, int c) { return &vt->grid[(size_t)r * (size_t)vt->cols + (size_t)c]; }

/* Erased cells keep the current background colour (xterm behaviour). */
VtCell vt_blank(const VTerm *vt)
{
    VtCell c = { { 0 }, 0, vt->pen.bg, (unsigned char)(vt->pen.attr & VT_BG) };
    return c;
}

void vt_clear_cells(VTerm *vt, int r, int c0, int c1)
{
    VtCell b = vt_blank(vt);
    for (int c = vt_clamp(c0, 0, vt->cols); c < vt_clamp(c1, 0, vt->cols); c++)
        *vt_at(vt, r, c) = b;
}

/* ---- scrollback --------------------------------------------------------------------- */

void vt_push_scrollback(VTerm *vt, const VtCell *row)
{
    if (vt->alt_saved)
        return; /* full-screen programs don't fill the scrollback */
    int len = vt->cols;
    while (len > 0 && !row[len - 1].ch[0] && !(row[len - 1].attr & VT_BG))
        len--;
    int slot = (vt->sb_head + vt->sb_count) % VT_SCROLLBACK;
    if (vt->sb_count == VT_SCROLLBACK) { /* full: overwrite the oldest line */
        slot = vt->sb_head;
        vt->sb_head = (vt->sb_head + 1) % VT_SCROLLBACK;
        free(vt->sb[slot].cells);
    } else {
        vt->sb_count++;
    }
    VtLine *l = &vt->sb[slot];
    l->cells = len ? malloc((size_t)len * sizeof(VtCell)) : NULL; /* owned by the ring */
    l->len = l->cells ? len : 0;
    if (l->cells)
        memcpy(l->cells, row, (size_t)len * sizeof(VtCell));
}

/* Scroll rows [top, bot] up by n; `save` sends the top line to scrollback. */
void vt_scroll_up(VTerm *vt, int top, int bot, int n, int save)
{
    for (; n > 0; n--) {
        if (save && top == 0)
            vt_push_scrollback(vt, vt_at(vt, 0, 0));
        memmove(vt_at(vt, top, 0), vt_at(vt, top + 1, 0),
                (size_t)(bot - top) * (size_t)vt->cols * sizeof(VtCell));
        vt_clear_cells(vt, bot, 0, vt->cols);
    }
}

void vt_scroll_down(VTerm *vt, int top, int bot, int n)
{
    for (; n > 0; n--) {
        memmove(vt_at(vt, top + 1, 0), vt_at(vt, top, 0),
                (size_t)(bot - top) * (size_t)vt->cols * sizeof(VtCell));
        vt_clear_cells(vt, top, 0, vt->cols);
    }
}

void vt_linefeed(VTerm *vt)
{
    if (vt->cy == vt->bot)
        vt_scroll_up(vt, vt->top, vt->bot, 1, 1);
    else if (vt->cy < vt->rows - 1)
        vt->cy++;
}

/* ---- printing ----------------------------------------------------------------------- */

static void put_char(VTerm *vt, const char *bytes, int n)
{
    if (vt->wrap_pending) {
        vt_at(vt, vt->cy, vt->cols - 1)->attr |= VT_WRAPPED;
        vt->cx = 0;
        vt->wrap_pending = 0;
        vt_linefeed(vt);
    }
    VtCell *c = vt_at(vt, vt->cy, vt->cx);
    *c = vt->pen;
    memcpy(c->ch, bytes, (size_t)n);
    if (vt->cx == vt->cols - 1)
        vt->wrap_pending = 1;
    else
        vt->cx++;
}

static void control(VTerm *vt, unsigned char b)
{
    switch (b) {
    case '\b': vt->cx -= vt->cx > 0; vt->wrap_pending = 0; break;
    case '\t': vt->cx = vt_clamp((vt->cx / 8 + 1) * 8, 0, vt->cols - 1); break;
    case '\n': case '\v': case '\f': vt_linefeed(vt); break;
    case '\r': vt->cx = 0; vt->wrap_pending = 0; break;
    case 0x1b: vt->state = ST_ESC; break;
    case 0x07: vt->bell = 1; break;
    default: break; /* SO/SI and the rest are ignored */
    }
}

static void ground(VTerm *vt, unsigned char b)
{
    if (b >= 0x80 && b < 0xC0 && vt->utf_need) { /* UTF-8 continuation */
        vt->utf[vt->utf_len++] = (char)b;
        if (vt->utf_len == vt->utf_need) {
            put_char(vt, vt->utf, vt->utf_len);
            vt->utf_need = 0;
        }
        return;
    }
    if (vt->utf_need) { /* truncated sequence */
        vt->utf_need = 0;
        put_char(vt, "?", 1);
    }
    if (b >= 0xC0 && b < 0xF8) {
        vt->utf[0] = (char)b;
        vt->utf_len = 1;
        vt->utf_need = b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : 2;
    } else if (b < 0x20) {
        control(vt, b);
    } else if (b < 0x7F) {
        put_char(vt, (const char *)&b, 1);
    } else if (b >= 0x80) {
        put_char(vt, "?", 1);
    }
}

/* ---- escape sequences ------------------------------------------------------------- */

int vt_param(const VTerm *vt, int i, int def)
{
    return i <= vt->nparams && vt->params[i] > 0 ? vt->params[i] : def;
}

void vt_reply(VTerm *vt, const char *s)
{
    size_t n = strlen(s);
    if (vt->reply_len + n <= sizeof vt->reply) {
        memcpy(vt->reply + vt->reply_len, s, n);
        vt->reply_len += n;
    }
}

void vt_reset(VTerm *vt)
{
    vt->pen = (VtCell){ { 0 }, 0, 0, 0 };
    for (int r = 0; r < vt->rows; r++)
        vt_clear_cells(vt, r, 0, vt->cols);
    vt->cx = vt->cy = vt->wrap_pending = vt->saved_cx = vt->saved_cy = 0;
    vt->top = 0;
    vt->bot = vt->rows - 1;
    vt->app_cursor = vt->cursor_hidden = vt->sync = 0;
}

static void esc(VTerm *vt, unsigned char b)
{
    vt->state = ST_GROUND;
    switch (b) {
    case '[':
        vt->state = ST_CSI;
        vt->nparams = 0;
        vt->priv = vt->interm = 0;
        memset(vt->params, 0, sizeof vt->params);
        break;
    case ']': vt->state = ST_OSC; vt->params[0] = 0; break;
    case '(': case ')': case '*': case '+': case '#': vt->state = ST_SKIP_ONE; break;
    case '7': vt->saved_cx = vt->cx; vt->saved_cy = vt->cy; break;
    case '8': vt->cx = vt->saved_cx; vt->cy = vt->saved_cy; vt->wrap_pending = 0; break;
    case 'D': vt_linefeed(vt); break;
    case 'E': vt->cx = 0; vt_linefeed(vt); break;
    case 'M':
        if (vt->cy == vt->top)
            vt_scroll_down(vt, vt->top, vt->bot, 1);
        else
            vt->cy -= vt->cy > 0;
        break;
    case 'c': vt_reset(vt); break;
    default: break;
    }
}

static void osc(VTerm *vt, unsigned char b)
{
    int end = b == 0x07 || b == 0x1b;
    if (vt->state == ST_OSC_ESC) { /* ESC \ (or any byte after ESC) ends it */
        vt->state = ST_GROUND;
        if (b != '\\')
            esc(vt, b);
        return;
    }
    if (end) { /* OSC 9 and 777 are notifications; "9;4;..." is only progress */
        int progress = vt->osc_len >= 2 && vt->osc_head[0] == '4' && vt->osc_head[1] == ';';
        if (vt->state == ST_OSC_TEXT && (vt->params[0] == 777 || (vt->params[0] == 9 && !progress)))
            vt->bell = 1;
        vt->state = b == 0x1b ? ST_OSC_ESC : ST_GROUND;
        return;
    }
    if (vt->state == ST_OSC) {
        if (b >= '0' && b <= '9')
            vt->params[0] = vt->params[0] < 10000 ? vt->params[0] * 10 + (b - '0') : 10000;
        else if (b == ';') {
            vt->state = ST_OSC_TEXT;
            vt->osc_len = 0;
            if (vt->params[0] == 0 || vt->params[0] == 2)
                vt->title_len = 0;
        }
        return;
    }
    if (vt->osc_len < 2)
        vt->osc_head[vt->osc_len++] = (char)b;
    if ((vt->params[0] == 0 || vt->params[0] == 2) && b >= 0x20 &&
        vt->title_len < (int)sizeof vt->title - 1) {
        vt->title[vt->title_len++] = (char)b;
        vt->title[vt->title_len] = '\0';
    }
}

static void csi(VTerm *vt, unsigned char b)
{
    if (b >= '0' && b <= '9') {
        int *p = &vt->params[vt->nparams];
        if (*p < 10000)
            *p = *p * 10 + (b - '0');
    } else if (b == ';' || b == ':') {
        if (vt->nparams < (int)(sizeof vt->params / sizeof vt->params[0]) - 1)
            vt->nparams++;
    } else if (b == '?' || b == '>' || b == '=') {
        vt->priv = (char)b;
    } else if (b >= 0x20 && b <= 0x2F) {
        vt->interm = (char)b;
    } else if (b >= 0x40 && b <= 0x7E) {
        vt->state = ST_GROUND;
        vt_csi(vt, b);
    } else if (b == 0x1b) {
        vt->state = ST_ESC; /* abandoned sequence */
    } else if (b < 0x20) {
        control(vt, b); /* C0 controls act even inside a sequence */
    }
}

void vterm_feed(VTerm *vt, const char *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        unsigned char b = (unsigned char)data[i];
        switch (vt->state) {
        case ST_GROUND: ground(vt, b); break;
        case ST_ESC: esc(vt, b); break;
        case ST_CSI: csi(vt, b); break;
        case ST_SKIP_ONE: vt->state = ST_GROUND; break;
        default: osc(vt, b); break;
        }
    }
}

/* ---- lifecycle and access ------------------------------------------------------------ */

int vterm_init(VTerm *vt, int rows, int cols)
{
    memset(vt, 0, sizeof *vt);
    vt->rows = rows < 1 ? 1 : rows;
    vt->cols = cols < 1 ? 1 : cols;
    vt->grid = calloc((size_t)vt->rows * (size_t)vt->cols, sizeof(VtCell)); /* freed in vterm_free */
    vt->bot = vt->rows - 1;
    return vt->grid ? 0 : -1;
}

void vterm_free(VTerm *vt)
{
    free(vt->grid);
    free(vt->alt_saved);
    for (int i = 0; i < VT_SCROLLBACK; i++)
        free(vt->sb[i].cells);
    memset(vt, 0, sizeof *vt);
}

const VtCell *vterm_cell(const VTerm *vt, int row, int col)
{
    return &vt->grid[(size_t)row * (size_t)vt->cols + (size_t)col];
}

const VtCell *vterm_view_row(const VTerm *vt, int back, int r, int *len)
{
    back = vt_clamp(back, 0, vt->sb_count);
    if (r >= back) {
        *len = vt->cols;
        return vterm_cell(vt, r - back, 0);
    }
    const VtLine *l = &vt->sb[(vt->sb_head + vt->sb_count - back + r) % VT_SCROLLBACK];
    *len = l->len;
    return l->cells;
}
