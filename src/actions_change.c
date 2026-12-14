/* actions_change.c — r, R, J, P, VISUAL c and p, and text pasted by the
 * terminal (bracketed paste: Ctrl+Shift+V from a browser or another app). */
#include "actions.h"

#include <stdlib.h>
#include <string.h>

#include "editor.h"
#include "editor_term.h"
#include "motion.h"
#include "operator.h"
#include "term.h"
#include "termpane.h"

/* ---- r: replace characters ------------------------------------------------------- */

/* The key after r replaces `count` characters (r Enter splits the line). */
static void replace_with(SoapEditor *ed, int key)
{
    Buffer *b = editor_edit_buf(ed);
    if (!b || (key != KEY_ENTER && (key < 32 || key > 126)))
        return;
    const Line *l = buffer_line(b, b->cur.row);
    Pos to = b->cur;
    size_t n = ed->await_count;
    for (size_t i = 0; i < n; i++) {
        if (to.col >= l->len)
            return; /* 5rx with only 3 characters left: like Vim, do nothing */
        to.col = buffer_next_col(l, to.col);
    }
    if (buffer_snapshot(b) < 0)
        return;
    buffer_delete_range(b, b->cur, to);
    if (key == KEY_ENTER) {
        buffer_insert_text(b, b->cur, "\n", 1, &b->cur);
        return;
    }
    char *s = malloc(n); /* n copies of the character */
    if (!s)
        return;
    memset(s, key, n);
    buffer_insert_text(b, b->cur, s, n, NULL);
    free(s);
    b->cur.col += n - 1;
}

void act_replace_char(SoapEditor *ed)
{
    if (!editor_edit_buf(ed))
        return;
    ed->await = replace_with;
    ed->await_key = 'r';
    ed->await_count = act_count(ed);
}

/* R: INSERT where every typed character overwrites the one under the cursor. */
void act_replace_mode(SoapEditor *ed)
{
    if (!editor_edit_buf(ed))
        return;
    ed->snap_pending = 1;
    editor_set_mode(ed, MODE_INSERT);
    ed->replacing = 1;
}

/* ---- J: join lines --------------------------------------------------------------- */

/* Join row with the next: its indent goes, one space goes between. */
static int join_next(Buffer *b, size_t row)
{
    const Line *a = buffer_line(b, row), *n = buffer_line(b, row + 1);
    size_t skip = 0, alen = a->len;
    while (skip < n->len && (n->s[skip] == ' ' || n->s[skip] == '\t'))
        skip++;
    while (alen > 0 && (a->s[alen - 1] == ' ' || a->s[alen - 1] == '\t'))
        alen--;
    int space = alen > 0 && skip < n->len && n->s[skip] != ')';
    size_t len = alen + (size_t)space + (n->len - skip);
    char *s = malloc(len + 1);
    if (!s)
        return -1;
    memcpy(s, a->s, alen);
    if (space)
        s[alen] = ' ';
    memcpy(s + alen + (size_t)space, n->s + skip, n->len - skip);
    int rc = buffer_set_line(b, row, s, len);
    free(s);
    if (rc == 0)
        rc = buffer_delete_lines(b, row + 1, 1);
    b->cur = (Pos){ row, alen };
    return rc;
}

/* J joins the line below; 3J joins three lines into one. */
void act_join(SoapEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    size_t n = act_count(ed) > 1 ? act_count(ed) - 1 : 1;
    if (!b || b->cur.row + 1 >= b->nlines || buffer_snapshot(b) < 0)
        return;
    size_t row = b->cur.row;
    for (; n > 0 && row + 1 < b->nlines; n--)
        if (join_next(b, row) < 0)
            break;
    buffer_clamp(b, 0);
}

/* ---- P: paste before -------------------------------------------------------------- */

/* Insert `text` as whole lines before `row` (row == nlines: after the last). */
static int put_lines(Buffer *b, size_t row, const char *text, size_t len)
{
    Pos end;
    if (row >= b->nlines) {
        const Line *last = buffer_line(b, b->nlines - 1);
        if (buffer_insert_text(b, (Pos){ b->nlines - 1, last->len }, "\n", 1, &end) < 0)
            return -1;
        return buffer_insert_text(b, end, text, len, NULL);
    }
    if (buffer_insert_text(b, (Pos){ row, 0 }, text, len, &end) < 0)
        return -1;
    return buffer_insert_text(b, end, "\n", 1, NULL);
}

/* Charwise text at `at`; the cursor ends on its last character. */
static int put_chars(Buffer *b, Pos at, const char *text, size_t len)
{
    Pos end;
    if (buffer_insert_text(b, at, text, len, &end) < 0)
        return -1;
    b->cur = end.col > 0 ? (Pos){ end.row, end.col - 1 } : end;
    return 0;
}

void act_paste_before(SoapEditor *ed)
{
    if (editor_term_paste(ed))
        return;
    Buffer *b = editor_edit_buf(ed);
    if (!b)
        return;
    if (!ed->reg.text) {
        editor_error(ed, "Nothing to paste");
        return;
    }
    if (buffer_snapshot(b) < 0)
        return;
    size_t row = b->cur.row;
    if (ed->reg.linewise) {
        if (put_lines(b, row, ed->reg.text, ed->reg.len) == 0)
            b->cur = (Pos){ row, 0 };
    } else {
        put_chars(b, b->cur, ed->reg.text, ed->reg.len);
    }
    buffer_clamp(b, 0);
}

/* ---- VISUAL c and p ------------------------------------------------------------------ */

/* The selection as [from, to), the way yank and delete see it. */
static int selection(SoapEditor *ed, const Buffer *b, Pos *from, Pos *to)
{
    Pos s, e;
    if (!editor_visual_bounds(ed, &s, &e))
        return -1;
    if (ed->mode == MODE_VLINE) {
        *from = (Pos){ s.row, 0 };
        *to = (Pos){ e.row, 0 };
        return 1;
    }
    const Line *l = buffer_line(b, e.row);
    *from = s;
    if (e.col < l->len)
        *to = (Pos){ e.row, buffer_next_col(l, e.col) };
    else if (e.row + 1 < b->nlines)
        *to = (Pos){ e.row + 1, 0 };
    else
        *to = (Pos){ e.row, l->len };
    return 0;
}

/* c: delete the selection and type in its place. */
void act_visual_change(SoapEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    Pos from, to;
    int linewise = b ? selection(ed, b, &from, &to) : -1;
    if (linewise < 0)
        return;
    editor_set_mode(ed, MODE_NORMAL);
    operator_apply(ed, OP_CHANGE, from, to, linewise);
}

/* p: replace the selection with the register. The register keeps what was
 * pasted, so the same text can go over several selections. */
void act_visual_put(SoapEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    Pos from, to;
    int linewise = b ? selection(ed, b, &from, &to) : -1;
    if (linewise < 0)
        return;
    editor_set_mode(ed, MODE_NORMAL);
    if (!ed->reg.text) {
        editor_error(ed, "Nothing to paste");
        return;
    }
    char *text = malloc(ed->reg.len + 1); /* owned here: the register could change */
    if (!text || buffer_snapshot(b) < 0) {
        free(text);
        return;
    }
    size_t len = ed->reg.len;
    memcpy(text, ed->reg.text, len);
    if (linewise) {
        buffer_delete_lines(b, from.row, to.row - from.row + 1);
        int empty = b->nlines == 1 && b->lines[0].len == 0; /* every line went */
        if (empty)
            buffer_insert_text(b, (Pos){ 0, 0 }, text, len, NULL);
        else
            put_lines(b, from.row, text, len);
        b->cur = (Pos){ from.row, 0 };
    } else {
        buffer_delete_range(b, from, to);
        if (ed->reg.linewise) { /* lines into the middle of a line: on their own */
            Pos end;
            buffer_insert_text(b, from, "\n", 1, &end);
            buffer_insert_text(b, end, "\n", 1, NULL);
            buffer_insert_text(b, end, text, len, NULL);
            b->cur = end;
        } else {
            put_chars(b, from, text, len);
        }
    }
    free(text);
    buffer_clamp(b, 0);
}

/* ---- bracketed paste ------------------------------------------------------------------ */

/* Text the terminal pasted (Ctrl+Shift+V, right click). It goes in as
 * typed text, all at once: no auto-indent staircase, and NORMAL-mode keys
 * inside it are not run as commands. One undo step. */
void act_paste_text(SoapEditor *ed, const char *text, size_t len)
{
    TermPane *tp = editor_term(ed);
    ed->await = NULL;
    if (ed->mode == MODE_TERM && tp) {
        termpane_paste(tp, text, len);
        return;
    }
    if (ed->mode == MODE_COMMAND || ed->mode == MODE_SEARCH) {
        for (size_t i = 0; i < len && text[i] != '\n' && text[i] != '\r'; i++)
            act_prompt_key(ed, (unsigned char)text[i]);
        return;
    }
    Buffer *b = ed->mode == MODE_TREE ? NULL : editor_edit_buf(ed);
    char *clean = b ? malloc(len + 1) : NULL; /* owned here: CR LF / CR -> LF */
    if (!clean)
        return;
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        if (text[i] == '\r' && i + 1 < len && text[i + 1] == '\n')
            continue;
        clean[n++] = text[i] == '\r' ? '\n' : text[i];
    }
    int insert = ed->mode == MODE_INSERT;
    if ((!insert || ed->snap_pending) && buffer_snapshot(b) == 0)
        ed->snap_pending = 0;
    if (ed->mode == MODE_VISUAL || ed->mode == MODE_VLINE)
        editor_set_mode(ed, MODE_NORMAL);
    Pos end;
    if (buffer_insert_text(b, b->cur, clean, n, &end) == 0)
        b->cur = insert || end.col == 0 ? end : (Pos){ end.row, end.col - 1 };
    free(clean);
    buffer_clamp(b, insert);
}
