/* render.h — turn editor state into one buffer of ANSI output per frame.
 *
 * render_frame() only reads the editor; the caller writes the result with a
 * single write() (term_write), so frames never flicker or tear.
 */
#ifndef TRIM_RENDER_H
#define TRIM_RENDER_H

#include <stddef.h>

#include "trim.h"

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

void render_frame(const TrimEditor *ed, ABuf *ab);

struct TermPane;
/* render_term.c: one row of a terminal tab's screen. */
void render_term_row(const TrimEditor *ed, ABuf *ab, const struct TermPane *tp, int row,
                     int width);

/* render_text.c: one body row (0-based, below the tab bar) of a tab. */
void render_buffer_row(const TrimEditor *ed, ABuf *ab, size_t pane, const FileTab *t, int row,
                       int width);

#endif
