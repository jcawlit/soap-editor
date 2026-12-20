/* layout.h — workspaces (whole screens) → panes ("windows") → one view each.
 *
 *   Layout ─┬─ Workspace 1 ─┬─ Pane 0 ── View (a file, a terminal or a tool)
 *           │               └─ Pane 1 ── View
 *           └─ Workspace 2 ─── Pane 0 ── View (or empty)
 *
 * A workspace tiles its panes in up to LAYOUT_MAX_COLS columns, each a
 * stack of panes: Pane.col says which column, and panes[] is kept in order
 * column by column, top to bottom. Column widths and pane heights are
 * weights (layout_tile.c turns them into screen rectangles).
 *
 * A View points at a reference-counted Buffer, so the same file shown in
 * two panes is one Buffer. The *live* cursor is the Buffer's; each view
 * keeps its own copy, saved on layout_sync() and restored when focused.
 * No drawing happens here, and no policy: editor.c decides what may be
 * replaced or closed.
 */
#ifndef SOAP_LAYOUT_H
#define SOAP_LAYOUT_H

#include <stdint.h> /* SIZE_MAX: tile_insert() failure */

#include "buffer.h"

#define LAYOUT_MAX_PANES 6
#define LAYOUT_MAX_COLS 3
#define LAYOUT_MAX_WORKSPACES 9
#define LAYOUT_NAME_MAX 32
#define LAYOUT_PARKED 16    /* files kept after their last window is gone */
#define LAYOUT_WEIGHT 100   /* default column width / pane height weight */

struct TermPane; /* opaque: terminals are created by editor_term.c, freed here */

typedef struct {
    Buffer *buf;             /* NULL for a terminal (or an empty pane) */
    struct TermPane *term;   /* non-NULL for a terminal */
    Pos cur;                 /* this view's cursor while it is not focused */
    size_t rowoff, coloff;   /* scroll offset (rows, display columns) */
    size_t partoff;          /* wrapped text: where the first row starts in its line */
    int typing;              /* left in INSERT / TERM: typing resumes on return */
} View;

typedef struct {
    View view;               /* empty when both view.buf and view.term are NULL */
    int col;                 /* column in the workspace, 0 = leftmost */
    int weight;              /* share of the column's height */
    unsigned long id;        /* stays with it when it moves (actions_focus.c); 0 = none yet */
} Pane;

typedef struct {
    Pane panes[LAYOUT_MAX_PANES];
    size_t npanes, active;
    int zoom;                        /* only the active pane is shown, on the whole screen */
    int width[LAYOUT_MAX_COLS];      /* share of the width, per column */
    char name[LAYOUT_NAME_MAX];      /* "" = named after its file */
    int alert;                       /* ALERT_*: an AI turn ended here (editor_alert.h) */
    unsigned long docs;              /* :vibe: Pane.id of the docs window; 0 = none */
    long long docs_seen;             /* ...and the newest change shown there (vibe.c) */
    char *root;                      /* malloc'd folder it works in; NULL = where soap
                                      * started (editor_root.c) */
} Workspace;

typedef struct {
    int x, y, w, h;
} Rect;

typedef enum { SPLIT_AUTO, SPLIT_RIGHT, SPLIT_BELOW } SplitDir;

typedef struct {
    Workspace ws[LAYOUT_MAX_WORKSPACES];
    size_t nws, active;
    Buffer *parked[LAYOUT_PARKED];   /* saved files no window shows, oldest first: opening
                                      * one again brings back its undo and cursor */
    size_t nparked;
} Layout;

typedef enum { CLOSE_OK, CLOSE_DIRTY, CLOSE_QUIT } CloseResult;

void layout_init(Layout *L);
void layout_free(Layout *L);

/* Accessors; each returns NULL when there is nothing there. Like strchr,
 * they take a const Layout so read-only callers (the renderer) can use them. */
Workspace *layout_ws(const Layout *L);
Pane *layout_pane(const Layout *L);
View *layout_view(const Layout *L);             /* NULL if the pane is empty */
Buffer *layout_buf(const Layout *L);

static inline int view_empty(const View *v) { return !v->buf && !v->term; }

void layout_sync(Layout *L);                    /* save live cursor into the view */
char *layout_normalize_path(const char *path);  /* malloc'd absolute path */
Buffer *layout_find_buffer(const Layout *L, const char *path); /* any pane */
/* Every buffer, in the order of the panes. Start with *it = 0; NULL at the end.
 * One that is in two panes comes twice. */
Buffer *layout_next_buffer(const Layout *L, size_t *it);
/* Show b (or the file at path) in the active pane, replacing whatever it
 * showed. The caller checks first that nothing unsaved is lost. */
int layout_show_buffer(Layout *L, Buffer *b);
int layout_open(Layout *L, const char *path);
void layout_show_term(Layout *L, struct TermPane *term);
/* Close the active pane's view, then the pane; the last pane closes the
 * workspace; the last workspace means quit. Refuses an unsaved buffer
 * shown nowhere else unless `force`. */
CloseResult layout_close_view(Layout *L, int force);
/* A new empty pane next to the active one, focused. SPLIT_AUTO: a new
 * column while there are fewer than 2, else below. -1 when full. */
int layout_split(Layout *L, SplitDir dir);
int layout_tabnew(Layout *L);                   /* a workspace with one empty pane */
void layout_cycle_pane(Layout *L, int dir);
void layout_cycle_ws(Layout *L, int dir);
int layout_focus_pane(Layout *L, size_t idx);
int layout_focus_at(Layout *L, size_t ws, size_t pane); /* 0, or -1: no such window */

/* layout_tile.c: pure arrangement maths on one workspace. */
void tile_init(Workspace *w);                      /* one full-size pane */
int tile_ncols(const Workspace *w);
size_t tile_insert(Workspace *w, SplitDir dir);    /* new zeroed pane's index, or SIZE_MAX */
void tile_remove(Workspace *w, size_t i);          /* drop pane i (its view already freed) */
int tile_move(Workspace *w, int dx, int dy);       /* move the active pane; 0 or -1 */
int tile_resize(Workspace *w, int dx, int dy);     /* grow (+) / shrink (-); 0 or -1 */
void tile_equalize(Workspace *w);
/* Each pane's rectangle (title bar included) inside `area`; columns are
 * separated by a 1-column border. */
void tile_rects(const Workspace *w, Rect area, Rect *out);

#endif
