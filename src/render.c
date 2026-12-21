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
#include "editor_alert.h"
#include "editor_refresh.h"
#include "editor_find.h"
#include "editor_term.h"
#include "termpane.h"
#include "needs.h"
#include "popup.h"
#include "tips.h"
#include "turn.h"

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

/* Label for a tab: the file's base name, a tool's name, or the terminal's title. */
static const char *tab_name(const View *t, char *buf, size_t cap)
{
    if (t->buf)
        return t->buf->kind == BUF_FILE ? basename_of(t->buf->path) : t->buf->path;
    termpane_title(t->term, buf, cap);
    return buf;
}

const char *render_ws_name(const Workspace *w, char *buf, size_t cap)
{
    const View *v = &w->panes[w->active].view;
    return w->name[0] ? w->name : view_empty(v) ? "empty" : tab_name(v, buf, cap);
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
        char tbuf[64], label[128], extra[32] = "";
        const char *name = render_ws_name(&L->ws[i], tbuf, sizeof tbuf);
        if (L->ws[i].zoom)
            snprintf(extra, sizeof extra, " (zoom)");
        else if (L->ws[i].npanes > 1)
            snprintf(extra, sizeof extra, " ·%zu", L->ws[i].npanes);
        snprintf(label, sizeof label, " [%zu: %s%s] ", i + 1, name, extra);
        int alert = editor_alert_of(&L->ws[i]);
        ab_puts(ab, i == L->active ? th->ws_active : th->header);
        if (alert && i != L->active) { /* " [2: claude !] " */
            snprintf(label, sizeof label, " [%zu: %s %s] ", i + 1, name,
                     alert == ALERT_DONE ? "✓" : "!");
            ab_puts(ab, th->ws_alert);
        }
        used += ab_put_clipped(ab, label, cols - used);
    }
    const Turn *t = turn_waiting(ed);
    char todo[128] = "", key[32];
    int alert_right = 0;
    if (t) { /* " claude: 3 files to review · Alt+r " */
        snprintf(todo, sizeof todo, " %s: %zu file%s to review · %s ", t->who, t->changed,
                 t->changed == 1 ? "" : "s", turn_review_key(ed, key, sizeof key));
        alert_right = 1;
    } else if (ed->git.ok && ed->git.st.branch[0]) {
        snprintf(todo, sizeof todo, " %s ", ed->git.st.branch);
    }
    int wide = (int)utf8_columns(todo);
    ab_puts(ab, th->header);
    if (!todo[0] || used + wide > cols) {
        ab_pad(ab, cols - used);
        return;
    }
    ab_pad(ab, cols - used - wide);
    ab_puts(ab, alert_right ? th->ws_alert : th->header_brand);
    ab_puts(ab, todo);
    ab_puts(ab, th->header);
}

/* ---- panes ----------------------------------------------------------------------------- */

/* A window's first row: what it shows, highlighted when it has focus. */
static void draw_titlebar(const SoapEditor *ed, ABuf *ab, const Pane *p, int focused, int w)
{
    const Theme *th = ed->theme;
    if (view_empty(&p->view)) {
        ab_put_field(ab, focused ? th->tab_active : th->tab,
                     focused ? " ▶ [empty]" : " [empty]", w);
        return;
    }
    const Buffer *b = p->view.buf;
    char tbuf[64], label[96];
    snprintf(label, sizeof label, "%s%s%s ", focused ? " ▶ " : " ",
             tab_name(&p->view, tbuf, sizeof tbuf),
             b && buffer_unsaved(b) ? " [+]" : "");
    ab_puts(ab, focused ? th->tab_active : th->tab_idle);
    int used = ab_put_clipped(ab, label, w);
    if (!focused)
        ab_puts(ab, th->tab);
    ab_pad(ab, w - used); /* the focused bar is lit across its whole width */
    (void)ed;
}

static void draw_pane_row(const SoapEditor *ed, ABuf *ab, size_t pi, int r, int w,
                          WrapPos *at)
{
    const Workspace *ws = layout_ws(&ed->layout);
    const Pane *p = &ws->panes[pi];
    int focused = pi == ws->active && !editor_sidebar_focused(ed) && !popup_open(ed);
    size_t start = ab->len;
    if (r == 0)
        draw_titlebar(ed, ab, p, focused, w);
    else if (view_empty(&p->view) && p->id && p->id == ws->docs)
        ab_put_field(ab, ed->theme->hint,
                     r == 2   ? "  Live Agent Spotlight"
                     : r == 4 ? "  Files your agent touches appear here automatically."
                     : r == 5 ? "  gs sends file:line to the agent  ·  Alt+r reviews diffs"
                              : "",
                     w);
    else if (view_empty(&p->view))
        ab_put_field(ab, ed->theme->hint,
                     r == 2   ? "  soap — modal editor & workspace cockpit"
                     : r == 4 ? "  Ctrl+f   find file           :vibe    agent cockpit"
                     : r == 5 ? "  Ctrl+t   open terminal       Alt+w    what needs me?"
                     : r == 6 ? "  :e path  open file           :theme   switch theme"
                     : r == 7 ? "  :keys    keybindings         :wiki    offline manual"
                              : "",
                     w);
    else if (p->view.term)
        render_term_row(ed, ab, p->view.term, r - 1, w);
    else
        render_buffer_row(ed, ab, pi, &p->view, at, w);
    if (r > 0 && !focused)
        render_fade(ab, start, ed->theme);
}

/* ---- cursor ---------------------------------------------------------------------------------- */

static void place_cursor(const SoapEditor *ed, ABuf *ab, const Geometry *g)
{
    if (editor_prompting(ed)) {
        int x = 2;
        for (size_t i = 0; i < ed->prompt_len; i++)
            x += !utf8_cont(ed->prompt[i]);
        ab_move(ab, ed->screen_rows, x < ed->screen_cols ? x : ed->screen_cols);
        ab_puts(ab, "\x1b[6 q\x1b[?25h"); /* bar cursor */
        return;
    }
    const Workspace *ws = layout_ws(&ed->layout);
    const View *t = layout_view(&ed->layout);
    if (ed->mode == MODE_TREE || popup_open(ed) || !t || g->text_rows < 1)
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
    int gw = editor_gutter_w(ed, b);
    if (editor_wraps_buf(ed, b)) {
        const Line *l = &b->lines[t->cur.row];
        int width = g->pane_w[ws->active] - gw, down = 0;
        size_t part = wrap_part_of(l, t->cur.col, width);
        for (WrapPos at = { t->rowoff, t->partoff };
             (at.row != t->cur.row || at.start != part) && down < g->text_rows &&
             wrap_move(b, &at, 1, width);)
            down++;
        ab_move(ab, g->pane_y[ws->active] + 1 + down,
                g->pane_x[ws->active] + gw + wrap_column(l, part, t->cur.col, width));
        ab_puts(ab, ed->mode == MODE_INSERT ? "\x1b[6 q\x1b[?25h" : "\x1b[2 q\x1b[?25h");
        return;
    }
    size_t x = buffer_display_col(&b->lines[t->cur.row], t->cur.col, editor_tab_width(ed, b));
    int col = g->pane_x[ws->active] + gw + (int)(x - t->coloff);
    int row = g->pane_y[ws->active] + 1 + (int)(t->cur.row - t->rowoff);
    ab_move(ab, row, col);
    ab_puts(ab, ed->mode == MODE_INSERT ? "\x1b[6 q" : "\x1b[2 q");
    ab_puts(ab, "\x1b[?25h");
}

/* The │ at screen column x, row y: lit beside whatever has focus. */
static void draw_border(const SoapEditor *ed, ABuf *ab, const Geometry *g, int x, int y)
{
    size_t a = layout_ws(&ed->layout)->active;
    int lit = editor_sidebar_focused(ed)
                  ? x == g->sidebar_w + 1
                  : (x == g->pane_x[a] - 1 || x == g->pane_x[a] + g->pane_w[a]) &&
                        y >= g->pane_y[a] && y < g->pane_y[a] + g->pane_h[a];
    ab_puts(ab, lit ? ed->theme->border_active : ed->theme->border);
    ab_puts(ab, "│");
}

/* The popup on the screen, filled in; 0 = none. */
static int popup_of(const SoapEditor *ed, Popup *p, int body_rows)
{
    *p = (Popup){ .footer = "" };
    if (ed->mode == MODE_TIPS)
        tips_popup(ed, p);
    else if (ed->mode == MODE_NEEDS)
        needs_popup(ed, p, body_rows, now_ms());
    return popup_open(ed);
}

/* ---- frame ------------------------------------------------------------------------------------- */

void render_frame(const SoapEditor *ed, ABuf *ab)
{
    ab->len = 0;
    ab->oom = 0;
    if (ed->screen_rows < 6 || ed->screen_cols < 30 || !layout_ws(&ed->layout)) {
        ab_puts(ab, "\x1b[0m\x1b[2J\x1b[Hsoap: terminal too small");
        return;
    }
    Geometry g;
    editor_geometry(ed, &g);
    const Buffer *cur = editor_buf(ed);
    const char *active = cur ? cur->path : NULL;

    WrapPos at[LAYOUT_MAX_PANES]; /* the next text row of each window */
    for (int p = 0; p < g.npanes; p++) {
        const View *v = &layout_ws(&ed->layout)->panes[p].view;
        at[p] = (WrapPos){ v->rowoff, v->partoff };
    }

    int nfind = find_rows(ed, g.body_rows);
    Popup popup;
    int has_popup = popup_of(ed, &popup, g.body_rows);
    draw_header(ed, ab);
    for (int r = 0; r < g.body_rows; r++) {
        ab_move(ab, g.body_top + r, 1);
        if (r >= g.body_rows - nfind) { /* the file finder covers the windows */
            render_find_row(ed, ab, r - (g.body_rows - nfind), nfind, ed->screen_cols);
            continue;
        }
        if (g.sidebar_w) {
            render_sidebar_row(ed, ab, r, g.sidebar_w, active);
            draw_border(ed, ab, &g, g.sidebar_w + 1, g.body_top + r);
        }
        /* Panes are column-major; on this screen row each column shows the
         * one pane whose rectangle covers it. A stacked pane's tab bar is
         * the line between it and the pane above. */
        int y = g.body_top + r;
        for (int p = 0; p < g.npanes; p++) {
            if (y < g.pane_y[p] || y >= g.pane_y[p] + g.pane_h[p])
                continue;
            if (g.pane_x[p] > (g.sidebar_w ? g.sidebar_w + 2 : 1))
                draw_border(ed, ab, &g, g.pane_x[p] - 1, y);
            draw_pane_row(ed, ab, (size_t)p, y - g.pane_y[p], g.pane_w[p], &at[p]);
        }
        if (has_popup)
            render_popup_row(ed, ab, &popup, r, g.body_rows, y);
    }
    render_status(ed, ab, g.body_top + g.body_rows);
    render_message(ed, ab, ed->screen_rows);
    ab_puts(ab, FRAME_END);
    place_cursor(ed, ab, &g);
}
