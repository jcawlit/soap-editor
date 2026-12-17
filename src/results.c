/* results.c — going through the results of :grep, gr and :make. See
 * results.h. */
#include "results.h"

#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "editor.h"
#include "grep.h"
#include "jumps.h"

/* ---- reading the list --------------------------------------------------------------------- */

static int is_result(const Buffer *b, size_t row)
{
    const Line *l = &b->lines[row];
    size_t line;
    Diagnostic d;
    return b->query ? grep_row(l->s, l->len, &line) != GREP_NONE
                    : parse_diagnostic_line(l->s, l->len, &d);
}

int results_target(const Buffer *b, size_t row, Diagnostic *d)
{
    if (row >= b->nlines || !is_result(b, row))
        return 0;
    const Line *l = &b->lines[row];
    if (!b->query)
        return parse_diagnostic_line(l->s, l->len, d);
    size_t n;
    *d = (Diagnostic){ 0 };
    grep_row(l->s, l->len, &d->line);
    while (row > 0 && is_result(b, row))
        row--; /* up to the file's name: "src/a.c  (2)" */
    l = &b->lines[row];
    for (n = l->len; n > 0 && l->s[n - 1] != '('; n--)
        ;
    if (n < 3 || n - 3 >= sizeof d->path)
        return 0;
    memcpy(d->path, l->s, n - 3);
    return 1;
}

/* The next row after / before `row` with a result, or nlines. */
static size_t next_result(const Buffer *b, size_t row, int dir)
{
    while (dir > 0 ? row + 1 < b->nlines : row > 0) {
        row = dir > 0 ? row + 1 : row - 1;
        if (is_result(b, row))
            return row;
    }
    return b->nlines;
}

/* ---- windows --------------------------------------------------------------------------------- */

static size_t pane_with(const Workspace *w, const Buffer *b)
{
    for (size_t i = 0; i < w->npanes; i++)
        if (w->panes[i].view.buf && w->panes[i].view.buf == b)
            return i;
    return SIZE_MAX;
}

/* This workspace's list: the focused window's, else the first. */
static Buffer *find_list(const SoapEditor *ed)
{
    const Workspace *w = layout_ws(&ed->layout);
    Buffer *b = layout_buf(&ed->layout);
    if (b && b->kind == BUF_OUTPUT)
        return b;
    for (size_t i = 0; w && i < w->npanes; i++)
        if ((b = w->panes[i].view.buf) && b->kind == BUF_OUTPUT)
            return b;
    return NULL;
}

/* Focus a window for code: this one if it shows a file, else the first that
 * does, an empty one, or a new one. Never the list's, never a terminal. */
static int focus_code(SoapEditor *ed)
{
    const Workspace *w = layout_ws(&ed->layout);
    const Buffer *here = layout_buf(&ed->layout);
    size_t to = SIZE_MAX;
    if (here && here->kind == BUF_FILE)
        return 0;
    for (size_t i = 0; i < w->npanes; i++) {
        const View *v = &w->panes[i].view;
        if (v->buf && v->buf->kind == BUF_FILE) {
            to = i;
            break;
        }
        if (view_empty(v) && to == SIZE_MAX)
            to = i;
    }
    if (to != SIZE_MAX)
        return layout_focus_pane(&ed->layout, to);
    if (layout_split(&ed->layout, SPLIT_AUTO) == 0)
        return 0;
    editor_error(ed, "%d windows is the most: :q one first", LAYOUT_MAX_PANES);
    return -1;
}

/* ---- showing one ------------------------------------------------------------------------------- */

/* Put the list's cursor on `row`, also while another window has the focus. */
static void mark_row(SoapEditor *ed, Buffer *list, size_t row)
{
    Workspace *w = layout_ws(&ed->layout);
    size_t at = pane_with(w, list);
    list->cur = (Pos){ row, 0 };
    if (at != SIZE_MAX)
        w->panes[at].view.cur = list->cur;
}

/* Open the result in `row` in a code window. 0, or -1 + message. */
static int show(SoapEditor *ed, Buffer *list, size_t row)
{
    Diagnostic d;
    if (!results_target(list, row, &d) || focus_code(ed) < 0 ||
        jumps_go_to(ed, list->link, d.path, d.line, d.col) < 0)
        return -1;
    Buffer *b = editor_buf(ed);
    if (list->query && b && b->cur.row + 1 == d.line) { /* the column: where it matches now */
        const Line *l = buffer_line(b, b->cur.row);
        size_t col = grep_find(list->query, l->s, l->len, 0);
        b->cur.col = col == GREP_NONE ? 0 : col;
    }
    mark_row(ed, list, row);
    list->result_row = row + 1;
    return 0;
}

static void say_which(SoapEditor *ed, const Buffer *list, size_t row)
{
    size_t nth = 0, of = 0;
    Diagnostic d;
    for (size_t r = 0; r < list->nlines; r++)
        if (is_result(list, r)) {
            of++;
            nth += r <= row;
        }
    if (results_target(list, row, &d))
        editor_msg(ed, "%zu of %zu  ·  %s:%zu", nth, of, d.path, d.line);
}

/* A count goes that many on. With `stay` the list keeps the focus. */
static void step(SoapEditor *ed, int dir, int stay)
{
    Buffer *list = find_list(ed);
    size_t n = ed->count ? ed->count : 1;
    ed->count = 0;
    if (!list) {
        editor_error(ed, "No list of results in this workspace: :grep, gr or :make first");
        return;
    }
    const Workspace *w = layout_ws(&ed->layout);
    size_t at = pane_with(w, list);
    size_t from = at == w->active ? list->cur.row : w->panes[at].view.cur.row, to = from;
    if (from >= list->nlines)
        from = to = list->nlines - 1;
    if (!list->result_row && dir > 0 && is_result(list, from))
        n--; /* the first one has not been shown yet */
    for (size_t r; n && (r = next_result(list, to, dir)) < list->nlines; n--)
        to = r;
    if (n && to == from) {
        editor_msg(ed, dir > 0 ? "No more results" : "No earlier results");
        return;
    }
    int rc = show(ed, list, to);
    size_t back = pane_with(layout_ws(&ed->layout), list); /* a new window moves the others */
    if (stay && back != SIZE_MAX)
        layout_focus_pane(&ed->layout, back);
    if (rc == 0)
        say_which(ed, list, to);
}

void act_result_next(SoapEditor *ed) { step(ed, 1, 0); }
void act_result_prev(SoapEditor *ed) { step(ed, -1, 0); }

void results_follow(SoapEditor *ed)
{
    Buffer *list = editor_buf(ed);
    size_t row = list->cur.row;
    if (list->query && !is_result(list, row)) /* on a file's name: its first result */
        row = next_result(list, row, 1);
    if (row >= list->nlines || !is_result(list, row))
        editor_error(ed, "This line names no file and line number");
    else if (show(ed, list, row) == 0)
        say_which(ed, list, row);
}

int results_view_action(SoapEditor *ed, void (*fn)(SoapEditor *))
{
    const Buffer *b = layout_buf(&ed->layout);
    if (ed->mode != MODE_NORMAL || !b || b->kind != BUF_OUTPUT)
        return 0;
    if (fn == act_search_next && !ed->search_on)
        step(ed, 1, 1);
    else if (fn == act_paste || (fn == act_search_prev && !ed->search_on))
        step(ed, -1, 1);
    else
        return 0;
    return 1;
}
