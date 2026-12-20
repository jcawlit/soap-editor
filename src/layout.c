/* layout.c — workspace / pane / view bookkeeping. See layout.h. */
#define _XOPEN_SOURCE 700 /* realpath() is an XSI part of POSIX.1-2008 */

#include "layout.h"
#include "termpane.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void layout_init(Layout *L)
{
    memset(L, 0, sizeof *L);
    L->nws = 1;
    tile_init(&L->ws[0]);
}

static void release(Layout *L, Buffer *b)
{
    if (!b || --b->refs > 0)
        return;
    if (b->kind != BUF_FILE || b->dirty || !b->disk.exists) {
        buffer_free(b);
        return;
    }
    if (L->nparked == LAYOUT_PARKED) {
        buffer_free(L->parked[0]);
        memmove(L->parked, L->parked + 1, --L->nparked * sizeof *L->parked);
    }
    L->parked[L->nparked++] = b;
}

/* Take the file at `path` back out; NULL if it is not there, or no longer on disk. */
static Buffer *unpark(Layout *L, const char *path)
{
    for (size_t i = 0; i < L->nparked; i++) {
        Buffer *b = L->parked[i];
        if (strcmp(b->path, path) != 0)
            continue;
        memmove(L->parked + i, L->parked + i + 1, (--L->nparked - i) * sizeof *L->parked);
        b->base_state = BASE_UNKNOWN; /* there may have been a commit since */
        if (buffer_disk_state(b) != DISK_GONE)
            return b;
        buffer_free(b);
        return NULL;
    }
    return NULL;
}

/* A view owns its terminal (not shared): dropping the view hangs it up. */
static void release_view(Layout *L, View *v)
{
    release(L, v->buf);
    termpane_free(v->term);
    memset(v, 0, sizeof *v);
}

void layout_free(Layout *L)
{
    for (size_t w = 0; w < L->nws; w++) {
        for (size_t p = 0; p < L->ws[w].npanes; p++)
            release_view(L, &L->ws[w].panes[p].view);
        free(L->ws[w].root);
    }
    for (size_t i = 0; i < L->nparked; i++)
        buffer_free(L->parked[i]);
    memset(L, 0, sizeof *L);
}

/* ---- accessors ------------------------------------------------------------ */

Workspace *layout_ws(const Layout *L)
{
    return L->nws ? (Workspace *)&L->ws[L->active] : NULL;
}

Pane *layout_pane(const Layout *L)
{
    Workspace *w = layout_ws(L);
    return w && w->npanes ? &w->panes[w->active] : NULL;
}

View *layout_view(const Layout *L)
{
    Pane *p = layout_pane(L);
    return p && !view_empty(&p->view) ? &p->view : NULL;
}

Buffer *layout_buf(const Layout *L)
{
    View *v = layout_view(L);
    return v ? v->buf : NULL;
}

/* ---- cursor hand-off between views ---------------------------------------- */

void layout_sync(Layout *L)
{
    View *v = layout_view(L);
    if (v && v->buf)
        v->cur = v->buf->cur;
}

static void focus_in(Layout *L)
{
    View *v = layout_view(L);
    if (!v || !v->buf)
        return;
    v->buf->cur = v->cur;
    buffer_clamp(v->buf, 0);
}

/* ---- opening files ---------------------------------------------------------- */

char *layout_normalize_path(const char *path)
{
    char *real = realpath(path, NULL);
    if (real)
        return real;
    /* The file may not exist yet: resolve its directory instead. */
    const char *slash = strrchr(path, '/');
    const char *base = slash ? slash + 1 : path;
    char *dir = slash ? strndup(path, slash == path ? 1 : (size_t)(slash - path)) : strdup(".");
    char *rdir = dir ? realpath(dir, NULL) : NULL;
    free(dir);
    if (!rdir)
        return strdup(path);
    size_t n = strlen(rdir) + strlen(base) + 2;
    char *out = malloc(n);
    if (out)
        snprintf(out, n, "%s%s%s", rdir, strcmp(rdir, "/") ? "/" : "", base);
    free(rdir);
    return out;
}

Buffer *layout_next_buffer(const Layout *L, size_t *it)
{
    size_t i = (*it)++, n = 0;
    for (size_t w = 0; w < L->nws; w++) {
        const Workspace *ws = &L->ws[w];
        for (size_t p = 0; p < ws->npanes; p++)
            if (ws->panes[p].view.buf && n++ == i)
                return ws->panes[p].view.buf;
    }
    return NULL;
}

Buffer *layout_find_buffer(const Layout *L, const char *path)
{
    size_t it = 0;
    for (Buffer *b; (b = layout_next_buffer(L, &it));)
        if (strcmp(b->path, path) == 0)
            return b;
    return NULL;
}

int layout_show_buffer(Layout *L, Buffer *b)
{
    Pane *p = layout_pane(L);
    if (!p)
        return -1;
    if (p->view.buf == b)
        return 0;
    layout_sync(L);
    b->refs++;               /* before the release: b may be the only other ref */
    release_view(L, &p->view);
    p->view.buf = b;
    p->view.cur = b->cur;    /* the same file elsewhere: start at its cursor */
    focus_in(L);
    return 0;
}

int layout_open(Layout *L, const char *path)
{
    char *full = layout_pane(L) ? layout_normalize_path(path) : NULL;
    if (!full)
        return -1;
    Buffer *b = layout_find_buffer(L, full); /* shared with other panes */
    if (!b)
        b = unpark(L, full);
    int fresh = b == NULL;
    if (fresh && (!(b = buffer_new()) || buffer_load(b, full) < 0)) {
        int saved = errno;
        buffer_free(b);
        free(full);
        errno = saved;
        return -1;
    }
    free(full);
    return layout_show_buffer(L, b);
}

void layout_show_term(Layout *L, struct TermPane *term)
{
    Pane *p = layout_pane(L);
    if (!p) {
        termpane_free(term);
        return;
    }
    layout_sync(L);
    release_view(L, &p->view);
    p->view.term = term;
}

/* ---- closing ------------------------------------------------------------------ */

CloseResult layout_close_view(Layout *L, int force)
{
    Workspace *w = layout_ws(L);
    Pane *p = layout_pane(L);
    if (!p)
        return CLOSE_QUIT;
    Buffer *b = p->view.buf;
    if (!force && b && b->dirty && b->refs == 1)
        return CLOSE_DIRTY;
    release_view(L, &p->view);
    if (w->npanes > 1) {
        tile_remove(w, w->active);
        focus_in(L);
        return CLOSE_OK;
    }
    if (L->nws > 1) {
        free(w->root);
        memmove(&L->ws[L->active], &L->ws[L->active + 1],
                (L->nws - L->active - 1) * sizeof(Workspace));
        L->nws--;
        if (L->active >= L->nws)
            L->active = L->nws - 1;
        focus_in(L);
        return CLOSE_OK;
    }
    free(w->root);
    w->root = NULL;
    L->nws = 0;
    return CLOSE_QUIT;
}

/* ---- splitting, workspaces, cycling ------------------------------------------- */

int layout_split(Layout *L, SplitDir dir)
{
    Workspace *w = layout_ws(L);
    if (!w || w->npanes >= LAYOUT_MAX_PANES)
        return -1;
    layout_sync(L);
    tile_insert(w, dir);
    return 0;
}

int layout_tabnew(Layout *L)
{
    if (L->nws >= LAYOUT_MAX_WORKSPACES)
        return -1;
    layout_sync(L);
    const char *from = L->nws ? L->ws[L->active].root : NULL;
    Workspace *w = &L->ws[L->nws];
    memset(w, 0, sizeof *w);
    tile_init(w);
    w->root = from ? strdup(from) : NULL; /* the new one works where this one does */
    L->active = L->nws++;
    return 0;
}

static size_t wrap(size_t i, int dir, size_t n)
{
    return dir > 0 ? (i + 1) % n : (i + n - 1) % n;
}

void layout_cycle_pane(Layout *L, int dir)
{
    Workspace *w = layout_ws(L);
    if (w && w->npanes > 1)
        layout_focus_pane(L, wrap(w->active, dir, w->npanes));
}

void layout_cycle_ws(Layout *L, int dir)
{
    if (L->nws < 2)
        return;
    size_t to = wrap(L->active, dir, L->nws);
    layout_focus_at(L, to, L->ws[to].active);
}

int layout_focus_pane(Layout *L, size_t idx) { return layout_focus_at(L, L->active, idx); }

int layout_focus_at(Layout *L, size_t ws, size_t pane)
{
    if (ws >= L->nws || pane >= L->ws[ws].npanes)
        return -1;
    layout_sync(L);
    L->active = ws;
    L->ws[ws].active = pane;
    focus_in(L);
    return 0;
}
