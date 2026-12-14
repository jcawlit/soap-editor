/* render.c — state → ANSI. Screen layout:
 *
 *   row 1        [1: main.c] [2: notes.md]                  workspace bar
 *   body row 0   project/   │ main.c* │ tree.c              sidebar title │ file tabs
 *   body rows    ▾ src/     │  12 int main(void)            tree          │ gutter + text
 *   rows-1       NORMAL  src/main.c [+]               12:5  status bar
 *   rows         :wq                                         prompt / message
 */
#include "render.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "editor.h"
#include "editor_term.h"
#include "termpane.h"

/* ---- output buffer ------------------------------------------------------------ */

void ab_append(ABuf *ab, const char *s, size_t n)
{
    if (ab->oom || n == 0)
        return;
    if (ab->len + n > ab->cap) {
        size_t cap = ab->cap ? ab->cap : 16384;
        while (cap < ab->len + n)
            cap *= 2;
        char *p = realloc(ab->data, cap);
        if (!p) {
            ab->oom = 1;
            return;
        }
        ab->data = p;
        ab->cap = cap;
    }
    memcpy(ab->data + ab->len, s, n);
    ab->len += n;
}

void ab_free(ABuf *ab)
{
    free(ab->data);
    *ab = (ABuf){ 0 };
}

void ab_puts(ABuf *ab, const char *s) { ab_append(ab, s, strlen(s)); }

void ab_pad(ABuf *ab, int n)
{
    static const char spaces[] = "                                ";
    while (n > 0) {
        int k = n < (int)sizeof spaces - 1 ? n : (int)sizeof spaces - 1;
        ab_append(ab, spaces, (size_t)k);
        n -= k;
    }
}

void ab_move(ABuf *ab, int row, int col)
{
    char seq[32];
    int n = snprintf(seq, sizeof seq, "\x1b[%d;%dH", row, col);
    ab_append(ab, seq, (size_t)n);
}

/* Write at most `width` columns of a NUL-terminated UTF-8 string. */
int ab_put_clipped(ABuf *ab, const char *s, int width)
{
    int used = 0;
    while (*s && used < width) {
        size_t n = 1;
        while (s[n] && utf8_cont(s[n]))
            n++;
        unsigned char c = (unsigned char)*s;
        ab_append(ab, (c < 32 || c == 127) ? "?" : s, (c < 32 || c == 127) ? 1 : n);
        s += n;
        used++;
    }
    return used;
}

void ab_put_field(ABuf *ab, const char *color, const char *s, int width)
{
    ab_puts(ab, color);
    ab_pad(ab, width - ab_put_clipped(ab, s, width));
}

static const char *basename_of(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash && slash[1] ? slash + 1 : path;
}

/* Label for a tab: the file's base name, or the terminal's title. */
static const char *tab_name(const View *t, char *buf, size_t cap)
{
    if (t->buf)
        return basename_of(t->buf->path);
    termpane_title(t->term, buf, cap);
    return buf;
}

/* ---- workspace bar ----------------------------------------------------------------- */

static void draw_header(const SoapEditor *ed, ABuf *ab)
{
    const Theme *th = ed->theme;
    const Layout *L = &ed->layout;
    int cols = ed->screen_cols, used;
    ab_move(ab, 1, 1);
    ab_puts(ab, th->header_brand);
    used = ab_put_clipped(ab, " soap ", cols);
    for (size_t i = 0; i < L->nws && used < cols; i++) {
        const Pane *p = &L->ws[i].panes[L->ws[i].active];
        char tbuf[64], label[96];
        const char *name = L->ws[i].name[0]       ? L->ws[i].name
                           : !view_empty(&p->view) ? tab_name(&p->view, tbuf, sizeof tbuf)
                                                   : "empty";
        snprintf(label, sizeof label, " [%zu: %s] ", i + 1, name);
        ab_puts(ab, i == L->active ? th->ws_active : th->header);
        used += ab_put_clipped(ab, label, cols - used);
    }
    ab_puts(ab, th->header);
    ab_pad(ab, cols - used);
}

/* ---- sidebar ------------------------------------------------------------------------- */

static void draw_sidebar_row(const SoapEditor *ed, ABuf *ab, int r, int w, const char *active)
{
    const Theme *th = ed->theme;
    const Tree *t = &ed->tree;
    if (r == 0) {
        char title[96];
        snprintf(title, sizeof title, " %s/", t->root.name ? t->root.name : "");
        ab_put_field(ab, th->sidebar_title, title, w);
        return;
    }
    size_t idx = t->scroll + (size_t)(r - 1);
    if (idx >= t->nvisible) {
        ab_put_field(ab, th->sidebar, "", w);
        return;
    }
    const TreeNode *n = t->visible[idx];
    int is_active = !n->is_dir && active && strcmp(n->path, active) == 0;
    const char *color = (idx == t->sel && ed->mode == MODE_TREE) ? th->tree_sel
                        : is_active                              ? th->tree_active
                        : n->is_dir                              ? th->tree_dir
                                                                 : th->tree_file;
    const char *icon = n->is_dir ? (n->expanded ? "▾ " : "▸ ") : is_active ? "● " : "  ";
    int indent = 1 + 2 * n->depth;
    if (indent > w)
        indent = w;
    ab_puts(ab, color);
    ab_pad(ab, indent);
    int used = indent + ab_put_clipped(ab, icon, w - indent);
    used += ab_put_clipped(ab, n->name, w - used);
    if (n->is_dir)
        used += ab_put_clipped(ab, "/", w - used);
    ab_pad(ab, w - used);
}

/* ---- panes ----------------------------------------------------------------------------- */

/* A window's first row: what it shows, highlighted when it has focus. */
static void draw_titlebar(const SoapEditor *ed, ABuf *ab, const Pane *p, int focused, int w)
{
    const Theme *th = ed->theme;
    if (view_empty(&p->view)) {
        ab_put_field(ab, focused ? th->tab_active : th->tab, " [empty]", w);
        return;
    }
    const Buffer *b = p->view.buf;
    char tbuf[64], label[96];
    snprintf(label, sizeof label, " %s%s ", tab_name(&p->view, tbuf, sizeof tbuf),
             b && b->dirty ? " [+]" : "");
    ab_puts(ab, focused ? th->tab_active : th->tab_idle);
    int used = ab_put_clipped(ab, label, w);
    ab_puts(ab, th->tab);
    ab_pad(ab, w - used);
}

static void draw_pane_row(const SoapEditor *ed, ABuf *ab, size_t pi, int r, int w)
{
    const Workspace *ws = layout_ws(&ed->layout);
    const Pane *p = &ws->panes[pi];
    int focused = pi == ws->active && ed->mode != MODE_TREE;
    if (r == 0)
        draw_titlebar(ed, ab, p, focused, w);
    else if (view_empty(&p->view))
        ab_put_field(ab, ed->theme->hint,
                     r == 2   ? "  :e <path>, pick a file in the sidebar,"
                     : r == 3 ? "  or Ctrl+t for a terminal"
                              : "",
                     w);
    else if (p->view.term)
        render_term_row(ed, ab, p->view.term, r - 1, w);
    else
        render_buffer_row(ed, ab, pi, &p->view, r - 1, w);
}

/* ---- cursor ---------------------------------------------------------------------------------- */

static void place_cursor(const SoapEditor *ed, ABuf *ab, const Geometry *g)
{
    if (ed->mode == MODE_COMMAND || ed->mode == MODE_SEARCH) {
        int x = 2;
        for (size_t i = 0; i < ed->prompt_len; i++)
            x += !utf8_cont(ed->prompt[i]);
        ab_move(ab, ed->screen_rows, x < ed->screen_cols ? x : ed->screen_cols);
        ab_puts(ab, "\x1b[6 q\x1b[?25h"); /* bar cursor */
        return;
    }
    const Workspace *ws = layout_ws(&ed->layout);
    const View *t = layout_view(&ed->layout);
    if (ed->mode == MODE_TREE || !t || g->text_rows < 1)
        return; /* cursor stays hidden; the tree shows its own selection */
    int tr, tc;
    if (t->term && ed->mode != MODE_TERM) { /* NORMAL: the text copy's cursor */
        if (editor_term_copy_cursor(ed, t->term, &tr, &tc) && tc < g->pane_w[ws->active]) {
            ab_move(ab, g->pane_y[ws->active] + 1 + tr, g->pane_x[ws->active] + tc);
            ab_puts(ab, "\x1b[2 q\x1b[?25h");
        }
        return;
    }
    if (t->term) { /* the program's cursor, only on the live screen */
        const VTerm *vt = &t->term->vt;
        if (ed->mode != MODE_TERM || vt->cursor_hidden || t->term->back || vt->cy >= g->text_rows)
            return;
        ab_move(ab, g->pane_y[ws->active] + 1 + vt->cy, g->pane_x[ws->active] + vt->cx);
        ab_puts(ab, "\x1b[2 q\x1b[?25h");
        return;
    }
    const Buffer *b = t->buf;
    size_t x = buffer_display_col(&b->lines[t->cur.row], t->cur.col, SOAP_TAB_WIDTH);
    int col = g->pane_x[ws->active] + editor_gutter_width(b) + (int)(x - t->coloff);
    int row = g->pane_y[ws->active] + 1 + (int)(t->cur.row - t->rowoff);
    ab_move(ab, row, col);
    ab_puts(ab, ed->mode == MODE_INSERT ? "\x1b[6 q" : "\x1b[2 q");
    ab_puts(ab, "\x1b[?25h");
}

/* ---- frame ------------------------------------------------------------------------------------- */

void render_frame(const SoapEditor *ed, ABuf *ab)
{
    const Theme *th = ed->theme;
    ab->len = 0;
    ab->oom = 0;
    ab_puts(ab, "\x1b[?25l\x1b[H");
    if (ed->screen_rows < 6 || ed->screen_cols < 30 || !layout_ws(&ed->layout)) {
        ab_puts(ab, "\x1b[0m\x1b[2J\x1b[Hsoap: terminal too small");
        return;
    }
    Geometry g;
    editor_geometry(ed, &g);
    const Buffer *cur = editor_buf(ed);
    const char *active = cur ? cur->path : NULL;

    draw_header(ed, ab);
    for (int r = 0; r < g.body_rows; r++) {
        ab_move(ab, g.body_top + r, 1);
        if (g.sidebar_w) {
            draw_sidebar_row(ed, ab, r, g.sidebar_w, active);
            ab_puts(ab, th->border);
            ab_puts(ab, "│");
        }
        /* Panes are column-major; on this screen row each column shows the
         * one pane whose rectangle covers it. A stacked pane's tab bar is
         * the line between it and the pane above. */
        int y = g.body_top + r;
        for (int p = 0; p < g.npanes; p++) {
            if (y < g.pane_y[p] || y >= g.pane_y[p] + g.pane_h[p])
                continue;
            if (g.pane_x[p] > (g.sidebar_w ? g.sidebar_w + 2 : 1)) {
                ab_puts(ab, th->border);
                ab_puts(ab, "│");
            }
            draw_pane_row(ed, ab, (size_t)p, y - g.pane_y[p], g.pane_w[p]);
        }
    }
    render_status(ed, ab, g.body_top + g.body_rows);
    render_message(ed, ab, ed->screen_rows);
    place_cursor(ed, ab, &g);
}
