/* editor.c — SoapEditor lifecycle and shared operations. See editor.h. */
#include "editor.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ai.h"
#include "complete.h"
#include "history.h"
#include "jumps.h"
#include "editor_changes.h"
#include "editor_find.h"
#include "editor_grep.h"
#include "editor_git.h"
#include "editor_refresh.h"
#include "editor_term.h"
#include "syntax.h"
#include "wrap.h"
#include "termpane.h"

SoapEditor *editor_new(void)
{
    SoapEditor *ed = calloc(1, sizeof *ed);
    if (!ed)
        return NULL;
    layout_init(&ed->layout);
    ed->theme = theme_select();
    ed->cwd = getcwd(NULL, 0); /* may be NULL: paths are then shown in full */
    ed->mode = MODE_NORMAL;
    ed->sidebar_visible = 1;
    ed->screen_rows = 24;
    ed->screen_cols = 80;
    return ed;
}

/* `soap <dir>` shows <dir> in the sidebar; `soap <file>` opens the file and
 * shows its parent directory. */
int editor_start(SoapEditor *ed, const char *arg)
{
    struct stat st;
    editor_refresh_soon(ed); /* the event loop asks git for its status */
    if (stat(arg, &st) == 0 && S_ISDIR(st.st_mode)) {
        if (tree_open(&ed->tree, arg) < 0 || !(ed->start_root = strdup(ed->tree.root.path)))
            return -1;
        editor_set_mode(ed, MODE_TREE);
        editor_msg(ed, "soap %s  ·  Enter opens a file  ·  Ctrl+l focuses the editor  ·  :q quits",
                   SOAP_VERSION);
        return 0;
    }
    char *full = layout_normalize_path(arg);
    if (!full)
        return -1;
    char *slash = strrchr(full, '/');
    if (slash)
        slash[slash == full ? 1 : 0] = '\0';
    int rc = tree_open(&ed->tree, slash ? full : ".");
    free(full);
    if (rc < 0 || !(ed->start_root = strdup(ed->tree.root.path)))
        return -1;
    return editor_open(ed, arg, 0);
}

void editor_free(SoapEditor *ed)
{
    if (!ed)
        return;
    ai_free(ed); /* first: it stops curl */
    layout_free(&ed->layout);
    tree_free(&ed->tree);
    git_panel_free(ed);
    free(ed->reg.text);
    complete_reset(ed);
    history_free(&ed->hist[0]);
    history_free(&ed->hist[1]);
    jumps_free(ed);
    find_close(ed);
    grep_free(ed);
    editor_changes_free(ed);
    free(ed->repeat.keys);
    free(ed->repeat.rec);
    buffer_free(ed->term_copy);
    free(ed->cwd);
    free(ed->start_root);
    free(ed);
}

Buffer *editor_buf(const SoapEditor *ed)
{
    const View *v = layout_view(&ed->layout);
    if (v && v->term) /* NORMAL on a terminal: its text copy */
        return ed->mode != MODE_TERM && ed->term_copy_of == (const void *)v->term
                   ? ed->term_copy : NULL;
    return v ? v->buf : NULL;
}

void editor_set_mode(SoapEditor *ed, Mode m)
{
    ed->mode = m;
    ed->npending = 0;
    ed->replacing = 0; /* R sets it again after entering INSERT */
}

int editor_prompting(const SoapEditor *ed)
{
    return ed->mode == MODE_COMMAND || ed->mode == MODE_SEARCH || ed->mode == MODE_FIND;
}

int editor_sidebar_focused(const SoapEditor *ed)
{
    int prompt = editor_prompting(ed);
    return ed->sidebar_visible && (prompt ? ed->prompt_return : ed->mode) == MODE_TREE;
}

static void vmsg(SoapEditor *ed, int error, const char *fmt, va_list ap)
{
    vsnprintf(ed->msg, sizeof ed->msg, fmt, ap);
    ed->msg_error = error;
}

void editor_msg(SoapEditor *ed, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vmsg(ed, 0, fmt, ap);
    va_end(ap);
}

void editor_error(SoapEditor *ed, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vmsg(ed, 1, fmt, ap);
    va_end(ap);
}

/* ---- register & visual selection ------------------------------------------ */

void editor_set_register(SoapEditor *ed, char *text, size_t len, int linewise)
{
    free(ed->reg.text);
    ed->reg = (Register){ text, len, linewise };
}

void editor_clip_register(SoapEditor *ed)
{
    if (ed->clip_copy && ed->reg.text)
        ed->clip_copy(ed, ed->reg.text, ed->reg.len);
}

/* Ordered, inclusive ends of the visual selection (anchor and cursor). */
int editor_visual_bounds(const SoapEditor *ed, Pos *start, Pos *end)
{
    const Buffer *b = editor_buf(ed);
    int on = ed->mode == MODE_VISUAL || ed->mode == MODE_VLINE || ed->prompt_sel.on;
    if (!b || !on)
        return 0;
    Pos a = ed->vanchor, c = b->cur;
    if (a.row >= b->nlines)
        a.row = b->nlines - 1;
    *start = pos_before(c, a) ? c : a;
    *end = pos_before(c, a) ? a : c;
    return 1;
}

int editor_visual_linewise(const SoapEditor *ed)
{
    return ed->prompt_sel.on ? ed->prompt_sel.linewise : ed->mode == MODE_VLINE;
}

int editor_visual_range(const SoapEditor *ed, Pos *from, Pos *to)
{
    const Buffer *b = editor_buf(ed);
    Pos s, e;
    if (!editor_visual_bounds(ed, &s, &e))
        return -1;
    if (editor_visual_linewise(ed)) {
        *from = (Pos){ s.row, 0 };
        *to = (Pos){ e.row, 0 };
        return 1;
    }
    const Line *l = buffer_line(b, e.row);
    *from = s;
    if (e.col < l->len)
        *to = (Pos){ e.row, buffer_next_col(l, e.col) };
    else if (e.row + 1 < b->nlines)
        *to = (Pos){ e.row + 1, 0 }; /* the newline is selected too */
    else
        *to = (Pos){ e.row, l->len };
    return 0;
}

const char *editor_search_pattern(const SoapEditor *ed)
{
    if (ed->mode == MODE_SEARCH && ed->prompt_len)
        return ed->prompt;
    return ed->search_on && ed->last_search[0] ? ed->last_search : NULL;
}

/* ---- geometry & scrolling --------------------------------------------------- */

void editor_geometry(const SoapEditor *ed, Geometry *g)
{
    memset(g, 0, sizeof *g);
    g->body_top = 2;                               /* row 1: workspace bar */
    g->body_rows = ed->screen_rows - 3;            /* minus status + message */
    if (g->body_rows < 1)
        g->body_rows = 1;

    const Workspace *w = layout_ws(&ed->layout);
    int x = 1, avail = ed->screen_cols, zoom = w && w->zoom;
    if (ed->sidebar_visible && !zoom) {
        g->sidebar_w = avail >= 3 * SOAP_SIDEBAR_WIDTH ? SOAP_SIDEBAR_WIDTH : avail / 3;
        x += g->sidebar_w + 1;                     /* + border */
        avail -= g->sidebar_w + 1;
    }
    Rect r[LAYOUT_MAX_PANES] = { { x, g->body_top, avail, g->body_rows } };
    g->npanes = w ? (int)w->npanes : 1;
    if (w)
        tile_rects(w, r[0], r);
    for (size_t i = 0; zoom && i < w->npanes; i++) /* the others are 0 x 0: not drawn */
        r[i] = i == w->active ? (Rect){ x, g->body_top, avail, g->body_rows } : (Rect){ 0 };
    for (int i = 0; i < g->npanes; i++) {
        g->pane_x[i] = r[i].x;
        g->pane_y[i] = r[i].y;
        g->pane_w[i] = r[i].w;
        g->pane_h[i] = r[i].h;
    }
    g->text_rows = g->pane_h[w ? w->active : 0] - 1; /* minus the file tab bar */
}

int editor_gutter_width(const Buffer *b)
{
    if (b->kind == BUF_AI_TRANSCRIPT || b->kind == BUF_AI_PROMPT)
        return 1; /* a conversation: only a little air, no line numbers */
    if (b->query)
        return 2; /* :grep results: their own numbers, and a mark at the current one */
    int digits = 1;
    for (size_t n = b->nlines; n >= 10; n /= 10)
        digits++;
    return (digits < 3 ? 3 : digits) + 2; /* " 123 " */
}

int editor_wraps(const Buffer *b) { return b && syntax_is_prose(b->syntax); }

static void scroll_tab(View *t, size_t rows, size_t cols)
{
    const Buffer *b = t->buf;
    if (t->cur.row >= b->nlines)
        t->cur.row = b->nlines - 1;
    if (editor_wraps(b)) {
        WrapPos top = wrap_scroll(b, (WrapPos){ t->rowoff, t->partoff }, t->cur, rows, (int)cols);
        t->rowoff = top.row;
        t->partoff = top.start;
        t->coloff = 0;
        return;
    }
    t->partoff = 0;
    if (t->cur.row < t->rowoff)
        t->rowoff = t->cur.row;
    if (rows && t->cur.row >= t->rowoff + rows)
        t->rowoff = t->cur.row - rows + 1;
    size_t x = buffer_display_col(&b->lines[t->cur.row], t->cur.col, SOAP_TAB_WIDTH);
    if (x < t->coloff)
        t->coloff = x;
    if (cols && x >= t->coloff + cols)
        t->coloff = x - cols + 1;
}

/* Keep a list's selection among its `rows` visible rows. */
static void scroll_list(size_t sel, size_t *scroll, size_t rows)
{
    if (sel < *scroll)
        *scroll = sel;
    if (rows && sel >= *scroll + rows)
        *scroll = sel - rows + 1;
}

/* Keep every visible cursor (and the sidebar's selection) on screen. */
void editor_scroll(SoapEditor *ed)
{
    Geometry g;
    layout_sync(&ed->layout);
    editor_geometry(ed, &g);
    Workspace *w = layout_ws(&ed->layout);
    for (size_t i = 0; w && i < w->npanes; i++) {
        Pane *p = &w->panes[i];
        size_t rows = g.pane_h[i] > 1 ? (size_t)g.pane_h[i] - 1 : 0;
        if (view_empty(&p->view) || (w->zoom && i != w->active))
            continue; /* a terminal behind a zoomed window keeps its size */
        View *t = &p->view;
        if (t->term) { /* terminals follow their pane's size (TIOCSWINSZ) */
            termpane_resize(t->term, (int)rows, g.pane_w[i]);
            editor_term_copy_sync(ed); /* a resize re-flows the text */
            editor_term_follow(ed, t->term, (int)rows);
            continue;
        }
        int cols = g.pane_w[i] - editor_gutter_width(t->buf);
        scroll_tab(t, rows, cols > 0 ? (size_t)cols : 0);
        editor_changes_update(t->buf);
        syntax_update(t->buf, t->rowoff + rows); /* highlighter state for visible rows */
    }
    size_t rows = g.body_rows > 1 ? (size_t)g.body_rows - 1 : 0; /* minus its title */
    scroll_list(ed->tree.sel, &ed->tree.scroll, rows);
    scroll_list(ed->git.sel, &ed->git.scroll, rows);
}

const char *editor_display_path(const SoapEditor *ed, const char *path)
{
    size_t n = ed->cwd ? strlen(ed->cwd) : 0;
    if (n > 1 && strncmp(path, ed->cwd, n) == 0 && path[n] == '/')
        return path + n + 1;
    return path;
}
