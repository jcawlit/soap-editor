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
static void begin_insert(SoapEditor *ed, int snapshot_due)
{
    ed->snap_pending = snapshot_due;
    editor_set_mode(ed, MODE_INSERT);
}

void act_insert(SoapEditor *ed)
{
    if (editor_term_enter(ed))
        return;
    if (editor_edit_buf(ed))
        begin_insert(ed, 1);
}

void act_append(SoapEditor *ed)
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

void act_insert_start(SoapEditor *ed)
{
    Buffer *b = editor_term_enter(ed) ? NULL : editor_edit_buf(ed);
    if (!b)
        return;
    b->cur.col = indent_len(buffer_line(b, b->cur.row));
    begin_insert(ed, 1);
}

void act_append_end(SoapEditor *ed)
{
    Buffer *b = editor_term_enter(ed) ? NULL : editor_edit_buf(ed);
    if (!b)
        return;
    b->cur.col = buffer_line(b, b->cur.row)->len;
    begin_insert(ed, 1);
}

/* o / O: open a line below/above, copying the current line's indent. */
static void open_line(SoapEditor *ed, int below)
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

void act_open_below(SoapEditor *ed) { open_line(ed, 1); }
void act_open_above(SoapEditor *ed) { open_line(ed, 0); }

/* ---- NORMAL editing ----------------------------------------------------------- */

void act_delete_char(SoapEditor *ed)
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
    editor_deleted(ed, text, len, 0);
    buffer_delete_range(b, b->cur, to);
    buffer_clamp(b, 0);
}

static char *line_text(const Buffer *b, size_t first, size_t last, size_t *len)
{
    return buffer_get_range(b, (Pos){ first, 0 }, (Pos){ last, buffer_line(b, last)->len }, len);
}

/* Lines a count covers from the cursor (10dd near the end takes what's left). */
static size_t counted_lines(const SoapEditor *ed, const Buffer *b)
{
    size_t n = act_count(ed), left = b->nlines - b->cur.row;
    return n < left ? n : left;
}

void act_delete_line(SoapEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    size_t len, n = b ? counted_lines(ed, b) : 0;
    char *text = b ? line_text(b, b->cur.row, b->cur.row + n - 1, &len) : NULL;
    if (!text || buffer_snapshot(b) < 0) {
        free(text);
        return;
    }
    editor_deleted(ed, text, len, 1);
    buffer_delete_lines(b, b->cur.row, n);
    b->cur.col = 0;
    buffer_clamp(b, 0);
    if (n > 1)
        editor_msg(ed, "%zu fewer lines", n);
}

void act_yank_line(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    size_t len, n = b ? counted_lines(ed, b) : 0;
    char *text = b ? line_text(b, b->cur.row, b->cur.row + n - 1, &len) : NULL;
    if (!text)
        return;
    editor_yanked(ed, text, len, 1, b->cur, (Pos){ b->cur.row + n - 1, 0 });
    editor_msg(ed, "%zu line%s yanked", n, n == 1 ? "" : "s");
}

/* p: line-wise text goes below the cursor line, char-wise after the cursor. */
static void paste_after(SoapEditor *ed, int deleted)
{
    if (editor_term_paste(ed, deleted)) /* on a terminal: type it into the program */
        return;
    Buffer *b = editor_edit_buf(ed);
    const Register *reg = b ? editor_paste_source(ed, deleted) : NULL;
    if (!reg || buffer_snapshot(b) < 0)
        return;
    const Line *l = buffer_line(b, b->cur.row);
    Pos end;
    if (reg->linewise) {
        Pos at = { b->cur.row, l->len };
        if (buffer_insert_text(b, at, "\n", 1, &end) < 0 ||
            buffer_insert_text(b, end, reg->text, reg->len, NULL) < 0)
            return;
        b->cur = (Pos){ at.row + 1, 0 };
    } else {
        Pos at = { b->cur.row, buffer_next_col(l, b->cur.col) };
        if (buffer_insert_text(b, at, reg->text, reg->len, &end) < 0)
            return;
        b->cur = end.col > 0 ? (Pos){ end.row, end.col - 1 } : end;
    }
    buffer_clamp(b, 0);
}

void act_paste(SoapEditor *ed) { paste_after(ed, 0); }
void act_paste_deleted(SoapEditor *ed) { paste_after(ed, 1); }

void act_undo(SoapEditor *ed)
{
    ed->repeat.off = 1; /* not a change for "." */
    Buffer *b = editor_edit_buf(ed);
    if (b && buffer_undo(b) < 0)
        editor_msg(ed, "Already at oldest change");
    if (b)
        buffer_clamp(b, 0);
}

void act_redo(SoapEditor *ed)
{
    ed->repeat.off = 1; /* not a change for "." */
    Buffer *b = editor_edit_buf(ed);
    if (b && buffer_redo(b) < 0)
        editor_msg(ed, "Already at newest change");
    if (b)
        buffer_clamp(b, 0);
}

/* ---- VISUAL ------------------------------------------------------------------- */

static void begin_visual(SoapEditor *ed, Mode m)
{
    Buffer *b = editor_buf(ed);
    if (!b)
        return;
    ed->vanchor = b->cur;
    editor_set_mode(ed, m);
}

void act_visual(SoapEditor *ed) { begin_visual(ed, MODE_VISUAL); }
void act_visual_line(SoapEditor *ed) { begin_visual(ed, MODE_VLINE); }
void act_to_normal(SoapEditor *ed) { editor_set_mode(ed, MODE_NORMAL); }

/* Take the selection as a yank, or a delete; report its rows and exclusive end. */
static int take_selection(SoapEditor *ed, Buffer *b, int deleted, Pos *start, Pos *end_excl)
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
    if (deleted)
        editor_deleted(ed, text, len, linewise);
    else
        editor_yanked(ed, text, len, linewise, s, *end_excl);
    *start = s;
    return linewise;
}

void act_visual_yank(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    Pos s, e;
    if (!b || take_selection(ed, b, 0, &s, &e) < 0)
        return;
    b->cur = s;
    buffer_clamp(b, 0);
    editor_set_mode(ed, MODE_NORMAL);
}

void act_visual_delete(SoapEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    Pos s, e;
    int linewise = b ? take_selection(ed, b, 1, &s, &e) : -1;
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

static Buffer *insert_target(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b && ed->snap_pending) {
        buffer_snapshot(b);
        ed->snap_pending = 0;
    }
    return b;
}

void act_insert_escape(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    ed->snap_pending = 0;
    editor_set_mode(ed, MODE_NORMAL);
    if (b && b->cur.col > 0)
        motion_left(b);
}

void act_insert_backspace(SoapEditor *ed)
{
    Buffer *b = insert_target(ed);
    if (b && ed->replacing) /* R: just step back over what was typed */
        motion_left(b);
    else if (b)
        buffer_backspace(b);
}

void act_insert_delete(SoapEditor *ed)
{
    Buffer *b = insert_target(ed);
    if (b)
        buffer_delete_char(b, 1);
}

void act_insert_line_break(SoapEditor *ed) { act_insert_newline(ed); }

/* Enter splits the line and carries over its leading whitespace. */
void act_insert_newline(SoapEditor *ed)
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

void act_insert_tab(SoapEditor *ed)
{
    char spaces[SOAP_TAB_WIDTH];
    Buffer *b = insert_target(ed);
    if (!b)
        return;
    memset(spaces, ' ', sizeof spaces);
    size_t x = buffer_display_col(buffer_line(b, b->cur.row), b->cur.col, SOAP_TAB_WIDTH);
    buffer_insert_text(b, b->cur, spaces, SOAP_TAB_WIDTH - x % SOAP_TAB_WIDTH, &b->cur);
}

void act_insert_key(SoapEditor *ed, int key)
{
    if (key < 32 || key == 127 || key > 255)
        return; /* unbound control or special key */
    Buffer *b = insert_target(ed);
    if (!b)
        return;
    /* R: a character's first byte replaces the one under the cursor */
    if (ed->replacing && !utf8_cont((char)key) && b->cur.col < buffer_line(b, b->cur.row)->len)
        buffer_delete_char(b, 0);
    buffer_insert_char(b, (char)key);
}
