/* actions_edit.c — key actions that change text: NORMAL editing,
 * VISUAL yank/delete and INSERT typing. (Motions: actions_motion.c.) */
#include "actions.h"

#include <stdlib.h>
#include <string.h>

#include "editor.h"
#include "editor_term.h"
#include "motion.h"

/* ---- entering INSERT ------------------------------------------------------------ */

/* The undo snapshot is taken lazily, before the first real edit. */
static void begin_insert(TrimEditor *ed, int snapshot_due)
{
    ed->snap_pending = snapshot_due;
    editor_set_mode(ed, MODE_INSERT);
}

void act_insert(TrimEditor *ed)
{
    if (editor_term_enter(ed))
        return;
    if (editor_edit_buf(ed))
        begin_insert(ed, 1);
}

void act_append(TrimEditor *ed)
{
    if (editor_term_enter(ed))
        return;
    Buffer *b = editor_edit_buf(ed);
    if (!b)
        return;
    b->cur.col = buffer_next_col(buffer_line(b, b->cur.row), b->cur.col);
    begin_insert(ed, 1);
}

static size_t indent_len(const Line *l)
{
    size_t n = 0;
    while (n < l->len && (l->s[n] == ' ' || l->s[n] == '\t'))
        n++;
    return n;
}

void act_insert_start(TrimEditor *ed)
{
    Buffer *b = editor_term_enter(ed) ? NULL : editor_edit_buf(ed);
    if (!b)
        return;
    b->cur.col = indent_len(buffer_line(b, b->cur.row));
    begin_insert(ed, 1);
}

void act_append_end(TrimEditor *ed)
{
    Buffer *b = editor_term_enter(ed) ? NULL : editor_edit_buf(ed);
    if (!b)
        return;
    b->cur.col = buffer_line(b, b->cur.row)->len;
    begin_insert(ed, 1);
}

/* o / O: open a line below/above, copying the current line's indent. */
static void open_line(TrimEditor *ed, int below)
{
    Buffer *b = editor_edit_buf(ed);
    if (!b || buffer_snapshot(b) < 0)
        return;
    const Line *l = buffer_line(b, b->cur.row);
    size_t ind = indent_len(l);
    char *text = malloc(ind + 1);
    if (!text)
        return;
    Pos at, end;
    if (below) { /* "\n" + indent at end of line */
        text[0] = '\n';
        memcpy(text + 1, l->s, ind);
        at = (Pos){ b->cur.row, l->len };
    } else {     /* indent + "\n" at start of line */
        memcpy(text, l->s, ind);
        text[ind] = '\n';
        at = (Pos){ b->cur.row, 0 };
    }
    int rc = buffer_insert_text(b, at, text, ind + 1, &end);
    free(text);
    if (rc < 0)
        return;
    b->cur = below ? end : (Pos){ at.row, ind };
    begin_insert(ed, 0);
}

void act_open_below(TrimEditor *ed) { open_line(ed, 1); }
void act_open_above(TrimEditor *ed) { open_line(ed, 0); }

/* ---- NORMAL editing ----------------------------------------------------------- */

void act_delete_char(TrimEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    if (!b)
        return;
    const Line *l = buffer_line(b, b->cur.row);
    if (b->cur.col >= l->len)
        return;
    size_t len;
    Pos to = b->cur;
    for (size_t n = act_count(ed); n > 0 && to.col < l->len; n--) /* 5x */
        to.col = buffer_next_col(l, to.col);
    char *text = buffer_get_range(b, b->cur, to, &len);
    if (!text || buffer_snapshot(b) < 0) {
        free(text);
        return;
    }
    editor_set_register(ed, text, len, 0);
    buffer_delete_range(b, b->cur, to);
    buffer_clamp(b, 0);
}

static char *line_text(const Buffer *b, size_t first, size_t last, size_t *len)
{
    return buffer_get_range(b, (Pos){ first, 0 }, (Pos){ last, buffer_line(b, last)->len }, len);
}

/* Lines a count covers from the cursor (10dd near the end takes what's left). */
static size_t counted_lines(const TrimEditor *ed, const Buffer *b)
{
    size_t n = act_count(ed), left = b->nlines - b->cur.row;
    return n < left ? n : left;
}

void act_delete_line(TrimEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    size_t len, n = b ? counted_lines(ed, b) : 0;
    char *text = b ? line_text(b, b->cur.row, b->cur.row + n - 1, &len) : NULL;
    if (!text || buffer_snapshot(b) < 0) {
        free(text);
        return;
    }
    editor_set_register(ed, text, len, 1);
    buffer_delete_lines(b, b->cur.row, n);
    b->cur.col = 0;
    buffer_clamp(b, 0);
    if (n > 1)
        editor_msg(ed, "%zu fewer lines", n);
}

void act_yank_line(TrimEditor *ed)
{
    Buffer *b = editor_buf(ed);
    size_t len, n = b ? counted_lines(ed, b) : 0;
    char *text = b ? line_text(b, b->cur.row, b->cur.row + n - 1, &len) : NULL;
    if (!text)
        return;
    editor_set_register(ed, text, len, 1);
    editor_msg(ed, "%zu line%s yanked", n, n == 1 ? "" : "s");
}

/* p: line-wise text goes below the cursor line, char-wise after the cursor. */
void act_paste(TrimEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    if (!b)
        return;
    if (!ed->reg.text) {
        editor_error(ed, "Nothing to paste");
        return;
    }
    if (buffer_snapshot(b) < 0)
        return;
    const Line *l = buffer_line(b, b->cur.row);
    Pos end;
    if (ed->reg.linewise) {
        Pos at = { b->cur.row, l->len };
        if (buffer_insert_text(b, at, "\n", 1, &end) < 0 ||
            buffer_insert_text(b, end, ed->reg.text, ed->reg.len, NULL) < 0)
            return;
        b->cur = (Pos){ at.row + 1, 0 };
    } else {
        Pos at = { b->cur.row, buffer_next_col(l, b->cur.col) };
        if (buffer_insert_text(b, at, ed->reg.text, ed->reg.len, &end) < 0)
            return;
        b->cur = end.col > 0 ? (Pos){ end.row, end.col - 1 } : end;
    }
    buffer_clamp(b, 0);
}

void act_undo(TrimEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    if (b && buffer_undo(b) < 0)
        editor_msg(ed, "Already at oldest change");
    if (b)
        buffer_clamp(b, 0);
}

void act_redo(TrimEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    if (b && buffer_redo(b) < 0)
        editor_msg(ed, "Already at newest change");
    if (b)
        buffer_clamp(b, 0);
}

/* ---- VISUAL ------------------------------------------------------------------- */

static void begin_visual(TrimEditor *ed, Mode m)
{
    Buffer *b = editor_buf(ed);
    if (!b)
        return;
    ed->vanchor = b->cur;
    editor_set_mode(ed, m);
}

void act_visual(TrimEditor *ed) { begin_visual(ed, MODE_VISUAL); }
void act_visual_line(TrimEditor *ed) { begin_visual(ed, MODE_VLINE); }
void act_to_normal(TrimEditor *ed) { editor_set_mode(ed, MODE_NORMAL); }

/* Copy the selection into the register; report its rows and exclusive end. */
static int yank_selection(TrimEditor *ed, Buffer *b, Pos *start, Pos *end_excl)
{
    Pos s, e;
    if (!editor_visual_bounds(ed, &s, &e))
        return -1;
    int linewise = ed->mode == MODE_VLINE;
    size_t len;
    char *text;
    if (linewise) {
        text = line_text(b, s.row, e.row, &len);
        *end_excl = (Pos){ e.row, 0 };
    } else {
        const Line *l = buffer_line(b, e.row);
        if (e.col < l->len)
            *end_excl = (Pos){ e.row, buffer_next_col(l, e.col) };
        else if (e.row + 1 < b->nlines)
            *end_excl = (Pos){ e.row + 1, 0 }; /* selection includes the newline */
        else
            *end_excl = (Pos){ e.row, l->len };
        text = buffer_get_range(b, s, *end_excl, &len);
    }
    if (!text)
        return -1;
    editor_set_register(ed, text, len, linewise);
    *start = s;
    return linewise;
}

void act_visual_yank(TrimEditor *ed)
{
    Buffer *b = editor_buf(ed);
    Pos s, e;
    if (!b || yank_selection(ed, b, &s, &e) < 0)
        return;
    b->cur = s;
    buffer_clamp(b, 0);
    editor_set_mode(ed, MODE_NORMAL);
}

void act_visual_delete(TrimEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    Pos s, e;
    int linewise = b ? yank_selection(ed, b, &s, &e) : -1;
    if (linewise < 0 || buffer_snapshot(b) < 0)
        return;
    if (linewise) {
        buffer_delete_lines(b, s.row, e.row - s.row + 1);
        b->cur = (Pos){ s.row, 0 };
    } else {
        buffer_delete_range(b, s, e);
    }
    buffer_clamp(b, 0);
    editor_set_mode(ed, MODE_NORMAL);
}

/* ---- INSERT --------------------------------------------------------------------- */

static Buffer *insert_target(TrimEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b && ed->snap_pending) {
        buffer_snapshot(b);
        ed->snap_pending = 0;
    }
    return b;
}

void act_insert_escape(TrimEditor *ed)
{
    Buffer *b = editor_buf(ed);
    ed->snap_pending = 0;
    editor_set_mode(ed, MODE_NORMAL);
    if (b && b->cur.col > 0)
        motion_left(b);
}

void act_insert_backspace(TrimEditor *ed)
{
    Buffer *b = insert_target(ed);
    if (b)
        buffer_backspace(b);
}

void act_insert_delete(TrimEditor *ed)
{
    Buffer *b = insert_target(ed);
    if (b)
        buffer_delete_char(b, 1);
}

/* Enter splits the line and carries over its leading whitespace. */
void act_insert_newline(TrimEditor *ed)
{
    Buffer *b = insert_target(ed);
    if (!b)
        return;
    const Line *l = buffer_line(b, b->cur.row);
    size_t ind = indent_len(l);
    if (ind > b->cur.col)
        ind = b->cur.col;
    char *indent = malloc(ind + 1);
    if (!indent)
        return;
    memcpy(indent, l->s, ind);
    if (buffer_newline(b) == 0 && ind)
        buffer_insert_text(b, b->cur, indent, ind, &b->cur);
    free(indent);
}

void act_insert_tab(TrimEditor *ed)
{
    char spaces[TRIM_TAB_WIDTH];
    Buffer *b = insert_target(ed);
    if (!b)
        return;
    memset(spaces, ' ', sizeof spaces);
    size_t x = buffer_display_col(buffer_line(b, b->cur.row), b->cur.col, TRIM_TAB_WIDTH);
    buffer_insert_text(b, b->cur, spaces, TRIM_TAB_WIDTH - x % TRIM_TAB_WIDTH, &b->cur);
}

void act_insert_key(TrimEditor *ed, int key)
{
    if (key < 32 || key == 127 || key > 255)
        return; /* unbound control or special key */
    Buffer *b = insert_target(ed);
    if (b)
        buffer_insert_char(b, (char)key);
}
