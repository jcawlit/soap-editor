/* render.h — turn editor state into one buffer of ANSI output per frame.
 *
 * render_frame() only reads the editor; the caller writes the result with a
 * single write() (term_write), so frames never flicker or tear.
 */
#ifndef SOAP_RENDER_H
#define SOAP_RENDER_H

#include <stddef.h>

#include "soap.h"
#include "wrap.h"

typedef struct {
    char *data;
    size_t len, cap;
    int oom;  /* set if an append failed; the frame is then dropped */
} ABuf;

void ab_append(ABuf *ab, const char *s, size_t n);
void ab_free(ABuf *ab);

void ab_puts(ABuf *ab, const char *s);
void ab_pad(ABuf *ab, int n);                                   /* n spaces */
int ab_put_clipped(ABuf *ab, const char *s, int width);         /* columns used */
void ab_put_field(ABuf *ab, const char *color, const char *s, int width); /* padded */
void ab_move(ABuf *ab, int row, int col);                       /* 1-based cursor move */

/* paint.c: what the terminal shows now, so that only changed rows are sent. */
#define FRAME_END "\x1b[0m\x1b[?25l" /* after the last row; then the cursor */
typedef struct Painter {
    ABuf shown;       /* the last frame written */
    int rows, cols;   /* ...and the screen size it was made for; 0 = unknown */
    ABuf out;
} Painter;
/* The bytes that turn the shown screen into `frame`; len 0 = nothing to do. */
const ABuf *paint_update(Painter *p, const ABuf *frame, int rows, int cols);
void paint_free(Painter *p);

void render_frame(const SoapEditor *ed, ABuf *ab);

/* What the top bar calls a workspace: its name, or what its window shows
 * (buf may be used for that). */
const char *render_ws_name(const Workspace *w, char *buf, size_t cap);

/* render_status.c: the status bar and the message / prompt line. */
void render_status(const SoapEditor *ed, ABuf *ab, int screen_row);
void render_message(const SoapEditor *ed, ABuf *ab, int screen_row);

/* render_sidebar.c: one row of the file tree or the list of git changes.
 * `active` is the path shown in the focused window, or NULL. */
void render_sidebar_row(const SoapEditor *ed, ABuf *ab, int row, int width, const char *active);

/* render_fade.c: the colours in ab from byte `from` on, moved towards the
 * background: a window without focus. */
void render_fade(ABuf *ab, size_t from, const Theme *th);

struct TermPane;
/* render_term.c: one row of a terminal tab's screen. */
void render_term_row(const SoapEditor *ed, ABuf *ab, const struct TermPane *tp, int row,
                     int width);

/* render_text.c: one body row (0-based, below the tab bar) of a tab. */
void render_find_row(const SoapEditor *ed, ABuf *ab, int r, int rows, int w);
void render_buffer_row(const SoapEditor *ed, ABuf *ab, size_t pane, const View *t,
                       WrapPos *at, int width); /* draws row *at and moves it on */

#endif
