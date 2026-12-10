/* layout.c — workspace / pane / file-tab bookkeeping. See layout.h. */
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
    L->ws[0].npanes = 1;
}

static void release(Buffer *b)
{
    if (b && --b->refs <= 0)
        buffer_free(b);
}

/* A tab owns its terminal (not shared): closing the tab hangs it up. */
static void release_tab(FileTab *t)
{
    release(t->buf);
    termpane_free(t->term);
}

void layout_free(Layout *L)
{
    for (size_t w = 0; w < L->nws; w++)
        for (size_t p = 0; p < L->ws[w].npanes; p++)
            for (size_t t = 0; t < L->ws[w].panes[p].ntabs; t++)
                release_tab(&L->ws[w].panes[p].tabs[t]);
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
    return w ? &w->panes[w->active] : NULL;
}

FileTab *layout_tab(const Layout *L)
{
    Pane *p = layout_pane(L);
    return p && p->ntabs ? &p->tabs[p->active] : NULL;
}

Buffer *layout_buf(const Layout *L)
{
    FileTab *t = layout_tab(L);
    return t ? t->buf : NULL;
}

/* ---- cursor hand-off between tabs ----------------------------------------- */

void layout_sync(Layout *L)
{
    FileTab *t = layout_tab(L);
    if (t && t->buf)
        t->cur = t->buf->cur;
}

static void focus_in(Layout *L)
{
    FileTab *t = layout_tab(L);
    if (!t || !t->buf)
        return;
    t->buf->cur = t->cur;
    buffer_clamp(t->buf, 0);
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

Buffer *layout_find_buffer(const Layout *L, const char *path)
{
    for (size_t w = 0; w < L->nws; w++)
        for (size_t p = 0; p < L->ws[w].npanes; p++)
            for (size_t t = 0; t < L->ws[w].panes[p].ntabs; t++)
                if (L->ws[w].panes[p].tabs[t].buf &&
                    strcmp(L->ws[w].panes[p].tabs[t].buf->path, path) == 0)
                    return L->ws[w].panes[p].tabs[t].buf;
    return NULL;
}

static int add_tab(Pane *p, Buffer *b)
{
    if (p->ntabs == LAYOUT_MAX_TABS) {
        errno = EMFILE;
        return -1;
    }
    b->refs++;
    p->tabs[p->ntabs] = (FileTab){ .buf = b };
    p->active = p->ntabs++;
    return 0;
}

/* Focus `b` in the active pane, adding a tab if the pane does not show it. */
int layout_open_buffer(Layout *L, Buffer *b)
{
    Pane *p = layout_pane(L);
    if (!p)
        return -1;
    layout_sync(L);
    for (size_t i = 0; i < p->ntabs; i++) {
        if (p->tabs[i].buf == b) {
            p->active = i;
            focus_in(L);
            return 0;
        }
    }
    if (add_tab(p, b) < 0)
        return -1;
    focus_in(L);
    return 0;
}

int layout_open(Layout *L, const char *path)
{
    char *full = layout_pane(L) ? layout_normalize_path(path) : NULL;
    if (!full)
        return -1;
    Buffer *b = layout_find_buffer(L, full); /* shared with other panes */
    int fresh = b == NULL;
    if (fresh && (!(b = buffer_new()) || buffer_load(b, full) < 0)) {
        int saved = errno;
        buffer_free(b);
        free(full);
        errno = saved;
        return -1;
    }
    free(full);
    if (layout_open_buffer(L, b) < 0) {
        if (fresh)
            buffer_free(b);
        return -1;
    }
    return 0;
}

/* ---- closing ------------------------------------------------------------------ */

static CloseResult remove_pane(Layout *L)
{
    Workspace *w = layout_ws(L);
    if (w->npanes > 1) {
        memmove(&w->panes[w->active], &w->panes[w->active + 1],
                (w->npanes - w->active - 1) * sizeof(Pane));
        w->npanes--;
        w->active = w->active ? w->active - 1 : 0;
        focus_in(L);
        return CLOSE_OK;
    }
    if (L->nws > 1) {
        memmove(&L->ws[L->active], &L->ws[L->active + 1],
                (L->nws - L->active - 1) * sizeof(Workspace));
        L->nws--;
        if (L->active >= L->nws)
            L->active = L->nws - 1;
        focus_in(L);
        return CLOSE_OK;
    }
    L->nws = 0;
    return CLOSE_QUIT;
}

/* Close the active tab. An emptied pane closes, then an emptied workspace;
 * closing the very last one means the editor should exit. */
CloseResult layout_close_tab(Layout *L, int force)
{
    Pane *p = layout_pane(L);
    if (!p)
        return CLOSE_QUIT;
    if (p->ntabs > 0) {
        Buffer *b = p->tabs[p->active].buf;
        if (!force && b && b->dirty && b->refs == 1)
            return CLOSE_DIRTY;
        release_tab(&p->tabs[p->active]);
        memmove(&p->tabs[p->active], &p->tabs[p->active + 1],
                (p->ntabs - p->active - 1) * sizeof(FileTab));
        p->ntabs--;
        if (p->active >= p->ntabs && p->active > 0)
            p->active--;
        if (p->ntabs > 0) {
            focus_in(L);
            return CLOSE_OK;
        }
    }
    return remove_pane(L);
}

/* ---- splitting, workspaces, cycling ------------------------------------------- */

int layout_vsplit(Layout *L)
{
    Workspace *w = layout_ws(L);
    if (!w || w->npanes >= LAYOUT_MAX_PANES)
        return -1;
    layout_sync(L);
    FileTab *cur = layout_tab(L);
    Pane *np = &w->panes[w->npanes];
    memset(np, 0, sizeof *np);
    if (cur && cur->buf) { /* the new pane starts on the same file, same view */
        FileTab copy = *cur;
        add_tab(np, copy.buf);
        np->tabs[0] = copy;
    }
    w->active = w->npanes++;
    focus_in(L);
    return 0;
}

/* Add an empty second pane and focus it. */
int layout_split_empty(Layout *L)
{
    Workspace *w = layout_ws(L);
    if (!w || w->npanes >= LAYOUT_MAX_PANES)
        return -1;
    layout_sync(L);
    memset(&w->panes[w->npanes], 0, sizeof(Pane));
    w->active = w->npanes++;
    return 0;
}

/* Add a tab with no buffer (a terminal; see termpane.c) to the active pane. */
int layout_add_term(Layout *L, struct TermPane *term)
{
    Pane *p = layout_pane(L);
    if (!p || p->ntabs == LAYOUT_MAX_TABS)
        return -1;
    layout_sync(L);
    p->tabs[p->ntabs] = (FileTab){ .term = term };
    p->active = p->ntabs++;
    return 0;
}

int layout_tabnew(Layout *L)
{
    if (L->nws >= LAYOUT_MAX_WORKSPACES)
        return -1;
    layout_sync(L);
    Workspace *w = &L->ws[L->nws];
    memset(w, 0, sizeof *w);
    w->npanes = 1;
    L->active = L->nws++;
    return 0;
}

static size_t wrap(size_t i, int dir, size_t n)
{
    return dir > 0 ? (i + 1) % n : (i + n - 1) % n;
}

void layout_cycle_tab(Layout *L, int dir)
{
    Pane *p = layout_pane(L);
    if (!p || p->ntabs < 2)
        return;
    layout_sync(L);
    p->active = wrap(p->active, dir, p->ntabs);
    focus_in(L);
}

void layout_cycle_ws(Layout *L, int dir)
{
    if (L->nws < 2)
        return;
    layout_sync(L);
    L->active = wrap(L->active, dir, L->nws);
    focus_in(L);
}

int layout_focus_pane(Layout *L, size_t idx)
{
    Workspace *w = layout_ws(L);
    if (!w || idx >= w->npanes)
        return -1;
    layout_sync(L);
    w->active = idx;
    focus_in(L);
    return 0;
}
