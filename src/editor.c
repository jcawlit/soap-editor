/* editor.c — TrimEditor lifecycle and shared operations. See editor.h. */
#include "editor.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "syntax.h"
#include "termpane.h"

TrimEditor *editor_new(void)
{
    TrimEditor *ed = calloc(1, sizeof *ed);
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

/* `trim <dir>` shows <dir> in the sidebar; `trim <file>` opens the file and
 * shows its parent directory. */
int editor_start(TrimEditor *ed, const char *arg)
{
    struct stat st;
    if (stat(arg, &st) == 0 && S_ISDIR(st.st_mode)) {
        if (tree_open(&ed->tree, arg) < 0)
            return -1;
        editor_set_mode(ed, MODE_TREE);
        editor_msg(ed, "trim %s  ·  Enter opens a file  ·  Ctrl+l focuses the editor  ·  :q quits",
                   TRIM_VERSION);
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
    if (rc < 0)
        return -1;
    return editor_open(ed, arg);
}

void editor_free(TrimEditor *ed)
{
    if (!ed)
        return;
    layout_free(&ed->layout);
    tree_free(&ed->tree);
    free(ed->reg.text);
    free(ed->cwd);
    free(ed);
}

Buffer *editor_buf(const TrimEditor *ed)
{
    return layout_buf(&ed->layout);
}

void editor_set_mode(TrimEditor *ed, Mode m)
{
    ed->mode = m;
    ed->npending = 0;
}

static void vmsg(TrimEditor *ed, int error, const char *fmt, va_list ap)
{
    vsnprintf(ed->msg, sizeof ed->msg, fmt, ap);
    ed->msg_error = error;
}

void editor_msg(TrimEditor *ed, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vmsg(ed, 0, fmt, ap);
    va_end(ap);
}

void editor_error(TrimEditor *ed, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vmsg(ed, 1, fmt, ap);
    va_end(ap);
}

/* ---- files and tabs ------------------------------------------------------- */

int editor_open(TrimEditor *ed, const char *path)
{
    if (layout_open(&ed->layout, path) < 0) {
        editor_error(ed, "Cannot open %s: %s", path, strerror(errno));
        return -1;
    }
    Buffer *b = editor_buf(ed);
    if (!b->syntax)
        b->syntax = syntax_for_path(b->path);
    tree_select_path(&ed->tree, b->path);
    editor_msg(ed, "\"%s\" %zu lines", editor_display_path(ed, b->path), b->nlines);
    return 0;
}

Buffer *editor_edit_buf(TrimEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b && b->readonly) {
        editor_error(ed, "%s is read-only (q closes it)", b->path);
        return NULL;
    }
    return b;
}

static Buffer *find_scratch(const TrimEditor *ed, BufKind kind, const char *name)
{
    const Layout *L = &ed->layout;
    for (size_t w = 0; w < L->nws; w++)
        for (size_t p = 0; p < L->ws[w].npanes; p++)
            for (size_t t = 0; t < L->ws[w].panes[p].ntabs; t++) {
                Buffer *b = L->ws[w].panes[p].tabs[t].buf;
                if (b && b->kind == kind && (kind == BUF_OUTPUT || !strcmp(b->path, name)))
                    return b;
            }
    return NULL;
}

/* Show `text` in a read-only scratch tab named `name` in the active pane,
 * reusing an existing one (there is only ever one *output* buffer). */
Buffer *editor_scratch(TrimEditor *ed, BufKind kind, const char *name, const char *text,
                       size_t len, const char *link)
{
    Buffer *b = find_scratch(ed, kind, name);
    int fresh = b == NULL;
    char *link_copy = link ? strdup(link) : NULL; /* owned by the buffer below */
    if ((fresh && !(b = buffer_new())) || (link && !link_copy) ||
        buffer_set_text(b, text, len) < 0 || buffer_set_path(b, name) < 0) {
        free(link_copy);
        goto fail;
    }
    free(b->link);
    b->link = link_copy;
    b->kind = kind;
    b->readonly = 1;
    if (layout_open_buffer(&ed->layout, b) == 0)
        return b;
fail:
    if (fresh)
        buffer_free(b);
    editor_error(ed, "Cannot open %s: out of memory or too many tabs", name);
    return NULL;
}

int editor_save(TrimEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (!b) {
        editor_error(ed, "No file to write");
        return -1;
    }
    if (b->kind != BUF_FILE) {
        editor_error(ed, "%s is not a file; nothing to write", b->path);
        return -1;
    }
    long bytes = buffer_save(b);
    if (bytes < 0) {
        editor_error(ed, "Cannot write %s: %s", b->path, strerror(errno));
        return -1;
    }
    editor_msg(ed, "\"%s\" %zuL, %ldB written", editor_display_path(ed, b->path), b->nlines,
               bytes);
    return 0;
}

int editor_close_tab(TrimEditor *ed, int force)
{
    switch (layout_close_tab(&ed->layout, force)) {
    case CLOSE_DIRTY:
        editor_error(ed, "No write since last change (add ! to override)");
        return -1;
    case CLOSE_QUIT:
        ed->quit = 1;
        return 0;
    case CLOSE_OK:
        break;
    }
    if (ed->mode != MODE_TREE)
        editor_set_mode(ed, MODE_NORMAL);
    return 0;
}

/* ---- register & visual selection ------------------------------------------ */

void editor_set_register(TrimEditor *ed, char *text, size_t len, int linewise)
{
    free(ed->reg.text);
    ed->reg = (Register){ text, len, linewise };
}

/* Ordered, inclusive ends of the visual selection (anchor and cursor). */
int editor_visual_bounds(const TrimEditor *ed, Pos *start, Pos *end)
{
    const Buffer *b = editor_buf(ed);
    if (!b || (ed->mode != MODE_VISUAL && ed->mode != MODE_VLINE))
        return 0;
    Pos a = ed->vanchor, c = b->cur;
    if (a.row >= b->nlines)
        a.row = b->nlines - 1;
    *start = pos_before(c, a) ? c : a;
    *end = pos_before(c, a) ? a : c;
    return 1;
}

/* ---- geometry & scrolling --------------------------------------------------- */

void editor_geometry(const TrimEditor *ed, Geometry *g)
{
    memset(g, 0, sizeof *g);
    g->body_top = 2;                               /* row 1: workspace bar */
    g->body_rows = ed->screen_rows - 3;            /* minus status + message */
    if (g->body_rows < 1)
        g->body_rows = 1;
    g->text_rows = g->body_rows - 1;               /* minus the file tab bar */

    int x = 1, avail = ed->screen_cols;
    if (ed->sidebar_visible) {
        g->sidebar_w = avail >= 3 * TRIM_SIDEBAR_WIDTH ? TRIM_SIDEBAR_WIDTH : avail / 3;
        x += g->sidebar_w + 1;                     /* + border */
        avail -= g->sidebar_w + 1;
    }
    const Workspace *w = layout_ws(&ed->layout);
    g->npanes = w ? (int)w->npanes : 1;
    if (g->npanes == 2) {
        g->pane_w[0] = (avail - 1) / 2;
        g->pane_w[1] = avail - 1 - g->pane_w[0];
        g->pane_x[0] = x;
        g->pane_x[1] = x + g->pane_w[0] + 1;
    } else {
        g->pane_w[0] = avail;
        g->pane_x[0] = x;
    }
}

int editor_gutter_width(const Buffer *b)
{
    int digits = 1;
    for (size_t n = b->nlines; n >= 10; n /= 10)
        digits++;
    return (digits < 3 ? 3 : digits) + 2; /* " 123 " */
}

static void scroll_tab(FileTab *t, size_t rows, size_t cols)
{
    const Buffer *b = t->buf;
    if (t->cur.row >= b->nlines)
        t->cur.row = b->nlines - 1;
    if (t->cur.row < t->rowoff)
        t->rowoff = t->cur.row;
    if (rows && t->cur.row >= t->rowoff + rows)
        t->rowoff = t->cur.row - rows + 1;
    size_t x = buffer_display_col(&b->lines[t->cur.row], t->cur.col, TRIM_TAB_WIDTH);
    if (x < t->coloff)
        t->coloff = x;
    if (cols && x >= t->coloff + cols)
        t->coloff = x - cols + 1;
}

/* Keep every visible cursor (and the tree selection) on screen. */
void editor_scroll(TrimEditor *ed)
{
    Geometry g;
    layout_sync(&ed->layout);
    editor_geometry(ed, &g);
    size_t rows = g.text_rows > 0 ? (size_t)g.text_rows : 0;
    Workspace *w = layout_ws(&ed->layout);
    for (size_t i = 0; w && i < w->npanes; i++) {
        Pane *p = &w->panes[i];
        if (!p->ntabs)
            continue;
        FileTab *t = &p->tabs[p->active];
        if (t->term) { /* terminals follow their pane's size (TIOCSWINSZ) */
            termpane_resize(t->term, g.text_rows, g.pane_w[i]);
            continue;
        }
        int cols = g.pane_w[i] - editor_gutter_width(t->buf);
        scroll_tab(t, rows, cols > 0 ? (size_t)cols : 0);
        syntax_update(t->buf, t->rowoff + rows); /* highlighter state for visible rows */
    }
    Tree *tr = &ed->tree;
    if (tr->sel < tr->scroll)
        tr->scroll = tr->sel;
    if (rows && tr->sel >= tr->scroll + rows)
        tr->scroll = tr->sel - rows + 1;
}

const char *editor_display_path(const TrimEditor *ed, const char *path)
{
    size_t n = ed->cwd ? strlen(ed->cwd) : 0;
    if (n > 1 && strncmp(path, ed->cwd, n) == 0 && path[n] == '/')
        return path + n + 1;
    return path;
}
