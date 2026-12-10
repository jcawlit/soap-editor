/* editor.h — TrimEditor lifecycle and the shared operations that commands,
 * key actions and the renderer all build on (open, save, close, messages,
 * screen geometry, scrolling, the register and visual selection).
 */
#ifndef TRIM_EDITOR_H
#define TRIM_EDITOR_H

#include "trim.h"

#if defined(__GNUC__)
#define TRIM_PRINTF(a, b) __attribute__((format(printf, a, b)))
#else
#define TRIM_PRINTF(a, b)
#endif

/* Screen regions, in 1-based terminal coordinates. */
typedef struct {
    int body_top;    /* first row below the workspace bar */
    int body_rows;   /* rows for the sidebar and panes (tab bar included) */
    int text_rows;   /* rows of text per pane (body_rows - tab bar) */
    int sidebar_w;   /* 0 when the sidebar is hidden */
    int npanes;
    int pane_x[LAYOUT_MAX_PANES];
    int pane_w[LAYOUT_MAX_PANES];
} Geometry;

TrimEditor *editor_new(void);
int editor_start(TrimEditor *ed, const char *arg);  /* file or directory */
void editor_free(TrimEditor *ed);

Buffer *editor_buf(const TrimEditor *ed);           /* NULL in an empty pane */
Buffer *editor_edit_buf(TrimEditor *ed);            /* NULL (+ message) if read-only */
Buffer *editor_scratch(TrimEditor *ed, BufKind kind, const char *name, const char *text,
                       size_t len, const char *link);
void editor_set_mode(TrimEditor *ed, Mode m);
void editor_msg(TrimEditor *ed, const char *fmt, ...) TRIM_PRINTF(2, 3);
void editor_error(TrimEditor *ed, const char *fmt, ...) TRIM_PRINTF(2, 3);

int editor_open(TrimEditor *ed, const char *path);
int editor_save(TrimEditor *ed);
int editor_close_tab(TrimEditor *ed, int force);

void editor_set_register(TrimEditor *ed, char *text, size_t len, int linewise);
int editor_visual_bounds(const TrimEditor *ed, Pos *start, Pos *end);

void editor_geometry(const TrimEditor *ed, Geometry *g);
int editor_gutter_width(const Buffer *b);
void editor_scroll(TrimEditor *ed);
const char *editor_display_path(const TrimEditor *ed, const char *path);

#endif
