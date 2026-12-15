/* render.h — turn editor state into one buffer of ANSI output per frame.
 *
 * render_frame() only reads the editor; the caller writes the result with a
 * single write() (term_write), so frames never flicker or tear.
 */
#ifndef SOAP_RENDER_H
#define SOAP_RENDER_H

#include <stddef.h>

#include "soap.h"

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

void render_frame(const SoapEditor *ed, ABuf *ab);

/* render_status.c: the status bar and the message / prompt line. */
void render_status(const SoapEditor *ed, ABuf *ab, int screen_row);
void render_message(const SoapEditor *ed, ABuf *ab, int screen_row);

/* render_sidebar.c: one row of the file tree or the list of git changes.
 * `active` is the path shown in the focused window, or NULL. */
void render_sidebar_row(const SoapEditor *ed, ABuf *ab, int row, int width, const char *active);

struct TermPane;
/* render_term.c: one row of a terminal tab's screen. */
void render_term_row(const SoapEditor *ed, ABuf *ab, const struct TermPane *tp, int row,
                     int width);

/* render_text.c: one body row (0-based, below the tab bar) of a tab. */
void render_buffer_row(const SoapEditor *ed, ABuf *ab, size_t pane, const View *t, int row,
                       int width);

#endif
