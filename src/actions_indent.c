/* actions_indent.c — '=' (VISUAL) and '==' (NORMAL): reindent lines. */
#include "actions.h"

#include <stdlib.h>
#include <string.h>

#include "editor.h"
#include "indent.h"
#include "syntax.h"

/* Is the anchor line (start state for the indenter) inside a block comment? */
static int comment_state(Buffer *b, size_t row)
{
    if (!b->syntax)
        return 0;
    syntax_update(b, row + 1);
    return row < b->hl_valid ? b->lines[row].in_comment : 0;
}

/* Rewrite one line's leading whitespace to `cols` spaces (-1 = blank line). */
static int set_indent(Buffer *b, size_t row, int cols)
{
    const Line *l = &b->lines[row];
    size_t body = 0;
    while (body < l->len && (l->s[body] == ' ' || l->s[body] == '\t'))
        body++;
    size_t want = cols < 0 ? 0 : (size_t)cols, rest = cols < 0 ? 0 : l->len - body;
    if (body == want && body + rest == l->len && memchr(l->s, '\t', body) == NULL)
        return 0; /* already right */
    char *s = malloc(want + rest + 1); /* temporary; buffer_set_line copies it */
    if (!s)
        return -1;
    memset(s, ' ', want);
    memcpy(s + want, l->s + body, rest);
    int rc = buffer_set_line(b, row, s, want + rest);
    free(s);
    return rc < 0 ? -1 : 1;
}

static void reindent(TrimEditor *ed, size_t first, size_t last)
{
    Buffer *b = editor_edit_buf(ed);
    if (!b)
        return;
    if (!indent_supported(b->path)) {
        editor_error(ed, "= reindents C-style (brace) files only");
        return;
    }
    size_t anchor = first;
    while (anchor > 0 && buffer_line(b, anchor - 1)->len == 0)
        anchor--;
    IndentState st;
    const Line *a = anchor > 0 ? buffer_line(b, anchor - 1) : NULL;
    indent_begin(&st, a ? a->s : NULL, a ? a->len : 0, a ? comment_state(b, anchor - 1) : 0,
                 TRIM_TAB_WIDTH);
    if (buffer_snapshot(b) < 0)
        return;
    size_t changed = 0;
    for (size_t r = first; r <= last && r < b->nlines; r++) {
        const Line *l = buffer_line(b, r);
        int rc = set_indent(b, r, indent_next(&st, l->s, l->len));
        changed += rc > 0;
    }
    if (!changed)
        buffer_undo_drop(b); /* nothing to undo */
    const Line *l = buffer_line(b, first);
    size_t col = 0;
    while (col < l->len && l->s[col] == ' ')
        col++;
    b->cur = (Pos){ first, col };
    buffer_clamp(b, 0);
    size_t n = last - first + 1;
    editor_msg(ed, "%zu line%s reindented", n, n == 1 ? "" : "s");
}

void act_visual_reindent(TrimEditor *ed)
{
    Pos s, e;
    if (!editor_visual_bounds(ed, &s, &e))
        return;
    editor_set_mode(ed, MODE_NORMAL);
    reindent(ed, s.row, e.row);
}

void act_reindent_lines(TrimEditor *ed)
{
    const Buffer *b = editor_buf(ed);
    if (!b)
        return;
    size_t n = act_count(ed), left = b->nlines - b->cur.row;
    reindent(ed, b->cur.row, b->cur.row + (n < left ? n : left) - 1);
}
