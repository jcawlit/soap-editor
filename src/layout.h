/* layout.h — workspaces (full-window tabs) → panes (:vsplit) → file tabs.
 *
 *   Layout ─┬─ Workspace 1 ─┬─ Pane 0 ── FileTab, FileTab, ...
 *           │               └─ Pane 1 ── FileTab, ...
 *           └─ Workspace 2 ─── Pane 0 ── ...
 *
 * A FileTab points at a reference-counted Buffer, so the same file shown in
 * two panes is one Buffer. The *live* cursor is the Buffer's; each tab keeps
 * its own copy, saved on layout_sync() and restored when the tab is focused.
 * No drawing happens here.
 */
#ifndef TRIM_LAYOUT_H
#define TRIM_LAYOUT_H

#include "buffer.h"

#define LAYOUT_MAX_TABS 64
#define LAYOUT_MAX_PANES 2
#define LAYOUT_MAX_WORKSPACES 9

struct TermPane; /* opaque: terminal tabs are created and freed by editor.c */

typedef struct {
    Buffer *buf;             /* NULL for a terminal tab */
    struct TermPane *term;   /* non-NULL for a terminal tab */
    Pos cur;                 /* this tab's cursor while it is not focused */
    size_t rowoff, coloff;   /* scroll offset (rows, display columns) */
} FileTab;

typedef struct {
    FileTab tabs[LAYOUT_MAX_TABS];
    size_t ntabs, active;
} Pane;

typedef struct {
    Pane panes[LAYOUT_MAX_PANES];
    size_t npanes, active;
} Workspace;

typedef struct {
    Workspace ws[LAYOUT_MAX_WORKSPACES];
    size_t nws, active;
} Layout;

typedef enum { CLOSE_OK, CLOSE_DIRTY, CLOSE_QUIT } CloseResult;

void layout_init(Layout *L);
void layout_free(Layout *L);

/* Accessors; each returns NULL when there is nothing there. Like strchr,
 * they take a const Layout so read-only callers (the renderer) can use them. */
Workspace *layout_ws(const Layout *L);
Pane *layout_pane(const Layout *L);
FileTab *layout_tab(const Layout *L);
Buffer *layout_buf(const Layout *L);

void layout_sync(Layout *L);                    /* save live cursor into the tab */
char *layout_normalize_path(const char *path);  /* malloc'd absolute path */
Buffer *layout_find_buffer(const Layout *L, const char *path); /* any pane */
int layout_open(Layout *L, const char *path);   /* open/focus a tab in active pane */
int layout_open_buffer(Layout *L, Buffer *b);   /* show/focus b in active pane */
CloseResult layout_close_tab(Layout *L, int force);
int layout_vsplit(Layout *L);
int layout_split_empty(Layout *L);
int layout_add_term(Layout *L, struct TermPane *term);
int layout_tabnew(Layout *L);
void layout_cycle_tab(Layout *L, int dir);
void layout_cycle_ws(Layout *L, int dir);
int layout_focus_pane(Layout *L, size_t idx);

#endif
