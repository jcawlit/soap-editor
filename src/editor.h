/* editor.h — SoapEditor lifecycle and the shared operations that commands,
 * key actions and the renderer all build on (open, save, close, messages,
 * screen geometry, scrolling, the register and visual selection).
 */
#ifndef SOAP_EDITOR_H
#define SOAP_EDITOR_H

#include "soap.h"

#if defined(__GNUC__)
#define SOAP_PRINTF(a, b) __attribute__((format(printf, a, b)))
#else
#define SOAP_PRINTF(a, b)
#endif

/* Screen regions, in 1-based terminal coordinates. A pane's rectangle
 * includes its tab bar (its first row); its text starts one row lower. */
typedef struct {
    int body_top;    /* first row below the workspace bar */
    int body_rows;   /* rows for the sidebar and panes */
    int text_rows;   /* text rows of the active pane (its height - tab bar) */
    int sidebar_w;   /* 0 when the sidebar is hidden */
    int npanes;
    int pane_x[LAYOUT_MAX_PANES];
    int pane_y[LAYOUT_MAX_PANES];
    int pane_w[LAYOUT_MAX_PANES];
    int pane_h[LAYOUT_MAX_PANES];
} Geometry;

SoapEditor *editor_new(void);
int editor_start(SoapEditor *ed, const char *arg);  /* file or directory */
void editor_free(SoapEditor *ed);

Buffer *editor_buf(const SoapEditor *ed);           /* NULL in an empty pane */
Buffer *editor_edit_buf(SoapEditor *ed);            /* NULL (+ message) if read-only */
Buffer *editor_scratch(SoapEditor *ed, BufKind kind, const char *name, const char *text,
                       size_t len, const char *link);
void editor_set_mode(SoapEditor *ed, Mode m);
int editor_prompting(const SoapEditor *ed);  /* typing on the bottom line? */
int editor_sidebar_focused(const SoapEditor *ed);   /* also while its ':' prompt is open */
void editor_msg(SoapEditor *ed, const char *fmt, ...) SOAP_PRINTF(2, 3);
void editor_error(SoapEditor *ed, const char *fmt, ...) SOAP_PRINTF(2, 3);

/* Show a file in the active window. Refuses to drop unsaved changes shown
 * nowhere else (unless `force`); a running terminal is never replaced: the
 * file goes to another window instead. */
int editor_open(SoapEditor *ed, const char *path, int force);
/* Write a file. Refuses (-1 + message) when another program changed it since
 * we read it, unless `force`. Returns the bytes written. */
long editor_write(SoapEditor *ed, Buffer *b, int force);
int editor_save(SoapEditor *ed, int force);         /* :w, :w! */
int editor_close_view(SoapEditor *ed, int force);   /* :q: the window's view, then it */
int editor_quit_all(SoapEditor *ed, int force);     /* :qa, :qa! */
/* -1 + message if a program runs in one of w's terminals; `how` would stop it. */
int editor_busy_error(SoapEditor *ed, const Workspace *w, const char *how);

void editor_set_register(SoapEditor *ed, char *text, size_t len, int linewise);
/* editor_register.c. They take `text` (malloc'd). A yank [from, to) of the focused
 * buffer also goes to the system clipboard and lights up for a moment. */
void editor_yanked(SoapEditor *ed, char *text, size_t len, int linewise, Pos from, Pos to);
void editor_deleted(SoapEditor *ed, char *text, size_t len, int linewise);
/* What p (or gp: `deleted`) pastes; NULL + message if there is nothing. */
const Register *editor_paste_source(SoapEditor *ed, int deleted);
/* The text to show as selected: a visual selection or a fresh yank. Inclusive. */
int editor_lit(const SoapEditor *ed, Pos *start, Pos *end, int *linewise);
int editor_flash_tick(SoapEditor *ed, long long now); /* 1 = redraw */
int editor_flash_timeout(const SoapEditor *ed, long long now); /* ms; -1 = never */
int editor_visual_bounds(const SoapEditor *ed, Pos *start, Pos *end);
int editor_visual_linewise(const SoapEditor *ed);
/* The selection as [from, to), or whole lines from.row..to.row. Returns
 * whether it is linewise, or -1 if there is none. */
int editor_visual_range(const SoapEditor *ed, Pos *from, Pos *to);
const char *editor_search_pattern(const SoapEditor *ed); /* to highlight, or NULL */

void editor_geometry(const SoapEditor *ed, Geometry *g);
int editor_wraps(const Buffer *b);  /* are long lines shown over several rows? */
int editor_wraps_buf(const SoapEditor *ed, const Buffer *b);
int editor_gutter_width(const Buffer *b);
int editor_gutter_w(const SoapEditor *ed, const Buffer *b);
size_t editor_tab_width(const SoapEditor *ed, const Buffer *b);
void editor_scroll(SoapEditor *ed);
const char *editor_display_path(const SoapEditor *ed, const char *path);

#endif
