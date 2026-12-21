/* actions_edit.c — key actions that change text: NORMAL editing,
 * VISUAL yank/delete and INSERT typing. (Motions: actions_motion.c.) */
#include "actions.h"

#include <ctype.h>
#include <stdio.h>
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
    Buffer *b = insert_target(ed);
    if (!b)
        return;
    int use_tabs = b->use_tabs || (!b->tab_width && ed->opts.use_tabs);
    if (use_tabs) {
        buffer_insert_char(b, '\t');
        return;
    }
    size_t tw = editor_tab_width(ed, b);
    size_t x = buffer_display_col(buffer_line(b, b->cur.row), b->cur.col, tw);
    size_t n = tw - x % tw;
    char spaces[16];
    if (n > sizeof spaces)
        n = sizeof spaces;
    memset(spaces, ' ', n);
    buffer_insert_text(b, b->cur, spaces, n, &b->cur);
}

/* s in NORMAL: delete `count` chars and enter INSERT. */
void act_sub_char(SoapEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    if (!b || buffer_snapshot(b) < 0)
        return;
    const Line *l = buffer_line(b, b->cur.row);
    size_t len = 0;
    Pos to = b->cur;
    for (size_t n = act_count(ed); n > 0 && to.col < l->len; n--)
        to.col = buffer_next_col(l, to.col);
    if (to.col > b->cur.col) {
        char *text = buffer_get_range(b, b->cur, to, &len);
        if (text)
            editor_deleted(ed, text, len, 0);
        buffer_delete_range(b, b->cur, to);
    }
    begin_insert(ed, 0);
}

/* S in NORMAL: clear `count` lines keeping first line's indent, enter INSERT. */
void act_sub_line(SoapEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    if (!b || buffer_snapshot(b) < 0)
        return;
    size_t count = act_count(ed);
    size_t first = b->cur.row;
    size_t last = first + count - 1;
    if (last >= b->nlines)
        last = b->nlines - 1;
    size_t len;
    char *text = buffer_get_range(b, (Pos){ first, 0 }, (Pos){ last, b->lines[last].len }, &len);
    if (text)
        editor_deleted(ed, text, len, 1);
    const Line *l = buffer_line(b, first);
    size_t ind = indent_len(l);
    char *keep = malloc(ind + 1);
    if (!keep)
        return;
    memcpy(keep, l->s, ind);
    if (last > first)
        buffer_delete_lines(b, first + 1, last - first);
    buffer_set_line(b, first, keep, ind);
    free(keep);
    b->cur = (Pos){ first, ind };
    begin_insert(ed, 0);
}

static char flip_ascii(char c)
{
    if (c >= 'a' && c <= 'z')
        return (char)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z')
        return (char)(c - 'A' + 'a');
    return c;
}

/* ~ in NORMAL: toggle case of `count` chars and advance. */
void act_toggle_case(SoapEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    if (!b)
        return;
    const Line *l = buffer_line(b, b->cur.row);
    if (b->cur.col >= l->len || buffer_snapshot(b) < 0)
        return;
    char *copy = malloc(l->len + 1);
    if (!copy)
        return;
    memcpy(copy, l->s, l->len);
    size_t c = b->cur.col;
    for (size_t n = act_count(ed); n > 0 && c < l->len; n--) {
        copy[c] = flip_ascii(copy[c]);
        c = buffer_next_col(l, c);
    }
    buffer_set_line(b, b->cur.row, copy, l->len);
    free(copy);
    b->cur.col = c;
    buffer_clamp(b, 0);
}

/* ~ in VISUAL / V-LINE: toggle case of selected text. */
void act_visual_toggle_case(SoapEditor *ed)
{
    Buffer *b = editor_edit_buf(ed);
    Pos s, e;
    if (!b || !editor_visual_bounds(ed, &s, &e) || buffer_snapshot(b) < 0)
        return;
    int linewise = ed->mode == MODE_VLINE;
    for (size_t r = s.row; r <= e.row; r++) {
        const Line *l = &b->lines[r];
        if (!l->len)
            continue;
        size_t from = (!linewise && r == s.row) ? s.col : 0;
        size_t to = (!linewise && r == e.row) ? buffer_next_col(l, e.col) : l->len;
        if (to > l->len)
            to = l->len;
        if (from >= to)
            continue;
        char *copy = malloc(l->len + 1);
        if (!copy)
            break;
        memcpy(copy, l->s, l->len);
        for (size_t i = from; i < to; i++)
            copy[i] = flip_ascii(copy[i]);
        buffer_set_line(b, r, copy, l->len);
        free(copy);
    }
    b->cur = s;
    buffer_clamp(b, 0);
    editor_set_mode(ed, MODE_NORMAL);
}

/* Ctrl+a / Ctrl+x: increment or decrement the integer under/after cursor. */
static void adjust_number(SoapEditor *ed, long delta)
{
    Buffer *b = editor_edit_buf(ed);
    if (!b)
        return;
    const Line *l = buffer_line(b, b->cur.row);
    size_t i = b->cur.col;
    if (i >= l->len)
        return;
    if (isdigit((unsigned char)l->s[i])) {
        while (i > 0 && isdigit((unsigned char)l->s[i - 1]))
            i--;
        if (i > 0 && l->s[i - 1] == '-')
            i--;
    } else {
        while (i < l->len && !isdigit((unsigned char)l->s[i])) {
            if (l->s[i] == '-' && i + 1 < l->len && isdigit((unsigned char)l->s[i + 1]))
                break;
            i++;
        }
        if (i >= l->len)
            return;
    }
    size_t start = i;
    int neg = l->s[i] == '-';
    if (neg)
        i++;
    size_t end = i;
    while (end < l->len && isdigit((unsigned char)l->s[end]))
        end++;
    if (end == i || end - start > 18)
        return;
    char tmp[32], repl[32];
    memcpy(tmp, l->s + start, end - start);
    tmp[end - start] = '\0';
    long long v = strtoll(tmp, NULL, 10) + (long long)delta * (long long)act_count(ed);
    int rlen = snprintf(repl, sizeof repl, "%lld", v);
    if (rlen <= 0 || buffer_snapshot(b) < 0)
        return;
    buffer_delete_range(b, (Pos){ b->cur.row, start }, (Pos){ b->cur.row, end });
    buffer_insert_text(b, (Pos){ b->cur.row, start }, repl, (size_t)rlen, NULL);
    b->cur.col = start + (size_t)rlen - 1;
    buffer_clamp(b, 0);
}

void act_inc_number(SoapEditor *ed) { adjust_number(ed, 1); }
void act_dec_number(SoapEditor *ed) { adjust_number(ed, -1); }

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
