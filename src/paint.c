/* paint.c — send only the rows that changed. render_frame() always builds the
 * whole screen, row by row; here it is compared with what is already shown.
 * The rest of the work stays simple, and the terminal has little to redraw. */
#include <stdio.h>
#include <string.h>

#include "render.h"

#define MAX_ROWS 512
#define SYNC_ON "\x1b[?2026h"   /* terminals that know it show it all at once */
#define SYNC_OFF "\x1b[?2026l"

/* Where each row starts in a frame: at its "go to column 1 of row R". The
 * text in between never holds an escape that looks like one. at[rows] is the
 * end of the last row: the cursor's place and shape follow. 0 if not found. */
static int find_rows(const ABuf *f, int rows, const char **at)
{
    const char *p = f->data;
    char go[32];
    for (int r = 0; r < rows; r++) {
        snprintf(go, sizeof go, "\x1b[%d;1H", r + 1);
        if (!(p = strstr(p, go)))
            return 0;
        at[r] = p;
        p += strlen(go);
    }
    const char *cursor = strstr(p, FRAME_END);
    at[rows] = cursor ? cursor : f->data + f->len;
    return 1;
}

static void keep(Painter *p, const ABuf *frame, int rows, int cols)
{
    p->shown.len = 0;
    p->shown.oom = 0;
    ab_append(&p->shown, frame->data, frame->len);
    ab_append(&p->shown, "", 1); /* for strstr() */
    p->rows = p->shown.oom ? 0 : rows;
    p->cols = cols;
}

static void whole(Painter *p, const ABuf *frame)
{
    p->out.len = 0;
    ab_puts(&p->out, SYNC_ON "\x1b[?25l");
    ab_append(&p->out, frame->data, frame->len);
    ab_puts(&p->out, SYNC_OFF);
}

const ABuf *paint_update(Painter *p, const ABuf *frame, int rows, int cols)
{
    const char *was[MAX_ROWS + 1], *now[MAX_ROWS + 1];
    ABuf copy = { 0 }; /* NUL-terminated; freed below */
    ab_append(&copy, frame->data, frame->len);
    ab_append(&copy, "", 1);
    p->out.len = 0;
    p->out.oom = 0;
    int known = rows == p->rows && cols == p->cols && rows <= MAX_ROWS && !copy.oom;
    if (!known || !find_rows(&p->shown, rows, was) || !find_rows(&copy, rows, now)) {
        whole(p, frame);
    } else {
        int changed = 0;
        for (int r = 0; r < rows; r++) {
            size_t n = (size_t)(now[r + 1] - now[r]);
            if (n == (size_t)(was[r + 1] - was[r]) && memcmp(now[r], was[r], n) == 0)
                continue;
            if (!changed++)
                ab_puts(&p->out, SYNC_ON "\x1b[?25l");
            ab_append(&p->out, now[r], n);
        }
        const char *cursor = now[rows];
        if (changed || strcmp(cursor, was[rows]) != 0)
            ab_puts(&p->out, strstr(cursor, "\x1b[?25h") ? cursor : "\x1b[?25l");
        if (changed)
            ab_puts(&p->out, SYNC_OFF);
    }
    ab_free(&copy);
    keep(p, frame, rows, cols);
    return &p->out;
}

void paint_free(Painter *p)
{
    ab_free(&p->shown);
    ab_free(&p->out);
    p->rows = 0;
}
