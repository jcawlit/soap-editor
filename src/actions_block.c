/* actions_block.c — VISUAL J K H L > < and NORMAL >> <<: move and indent lines.
 * J and K swap selected lines with the line below/above; > / < (and H / L)
 * take off or add one indent respecting the buffer's tab width and tab mode. */
#include "actions.h"

#include <stdlib.h>
#include <string.h>

#include "editor.h"
#include "syntax.h"

/* One undo step for a run of block moves: u puts the block back at once. */
static int snapshot_once(SoapEditor *ed, Buffer *b)
{
    if (ed->block_edits == b->edits && b->undo.len)
        return 0;
    return buffer_snapshot(b);
}

static void move_rows(SoapEditor *ed, int dir)
{
    Buffer *b = editor_edit_buf(ed);
    Pos s, e;
    if (!b || !editor_visual_bounds(ed, &s, &e))
        return;
    if (dir < 0 ? s.row == 0 : e.row + 1 >= b->nlines) {
        editor_msg(ed, "The block is at the %s of the file", dir < 0 ? "top" : "end");
        return;
    }
    if (snapshot_once(ed, b) < 0)
        return;
    for (size_t n = act_count(ed); n && buffer_move_lines(b, s.row, e.row, dir); n--) {
        s.row += (size_t)dir; /* dir -1 wraps around to one less */
        e.row += (size_t)dir;
        b->cur.row += (size_t)dir;
        ed->vanchor.row += (size_t)dir;
    }
    ed->block_edits = b->edits;
}

void act_block_down(SoapEditor *ed) { move_rows(ed, 1); }
void act_block_up(SoapEditor *ed)   { move_rows(ed, -1); }

static size_t moved_col(size_t col, long by)
{
    return by < 0 && (size_t)-by > col ? 0 : (size_t)((long)col + by);
}

/* Add (dir 1) or take off (-1) one indent. Returns how far the text moved. */
static long shift_line(Buffer *b, size_t row, int dir, int tabs, size_t tw)
{
    const Line *l = &b->lines[row];
    size_t cut = 0, add = dir > 0 && l->len ? (tabs ? 1 : tw) : 0;
    if (dir < 0 && l->len && l->s[0] == '\t')
        cut = 1;
    else if (dir < 0)
        while (cut < tw && cut < l->len && l->s[cut] == ' ')
            cut++;
    if (!cut && !add)
        return 0;
    char *s = malloc(l->len + add + 1); /* buffer_set_line copies it */
    if (!s)
        return 0;
    memset(s, tabs ? '\t' : ' ', add);
    memcpy(s + add, l->s + cut, l->len - cut);
    int rc = buffer_set_line(b, row, s, l->len - cut + add);
    free(s);
    return rc < 0 ? 0 : (long)add - (long)cut;
}

static int use_tabs_for(const SoapEditor *ed, const Buffer *b, size_t first, size_t last)
{
    if (b->use_tabs || (!b->tab_width && ed->opts.use_tabs))
        return 1;
    if (b->syntax && b->syntax == syntax_named("make"))
        return 1;
    for (size_t r = first; r <= last; r++)
        if (b->lines[r].len && b->lines[r].s[0] == '\t')
            return 1;
    return 0;
}

static void shift_rows(SoapEditor *ed, int dir)
{
    Buffer *b = editor_edit_buf(ed);
    Pos s, e;
    if (!b || !editor_visual_bounds(ed, &s, &e) || snapshot_once(ed, b) < 0)
        return;
    size_t tw = editor_tab_width(ed, b);
    int tabs = use_tabs_for(ed, b, s.row, e.row);
    for (size_t n = act_count(ed); n; n--)
        for (size_t r = s.row; r <= e.row; r++) {
            long by = shift_line(b, r, dir, tabs, tw);
            if (r == b->cur.row)
                b->cur.col = moved_col(b->cur.col, by);
            if (r == ed->vanchor.row)
                ed->vanchor.col = moved_col(ed->vanchor.col, by);
        }
    ed->block_edits = b->edits;
}

void act_block_right(SoapEditor *ed) { shift_rows(ed, 1); }
void act_block_left(SoapEditor *ed)  { shift_rows(ed, -1); }

/* >> and << in NORMAL mode: indent/dedent `count` lines starting at cursor. */
static void shift_normal_lines(SoapEditor *ed, int dir)
{
    Buffer *b = editor_edit_buf(ed);
    if (!b || buffer_snapshot(b) < 0)
        return;
    size_t count = act_count(ed);
    size_t first = b->cur.row;
    size_t last = first + count - 1;
    if (last >= b->nlines)
        last = b->nlines - 1;
    size_t tw = editor_tab_width(ed, b);
    int tabs = use_tabs_for(ed, b, first, last);
    for (size_t r = first; r <= last; r++) {
        long by = shift_line(b, r, dir, tabs, tw);
        if (r == b->cur.row)
            b->cur.col = moved_col(b->cur.col, by);
    }
    buffer_clamp(b, 0);
}

void act_indent_line(SoapEditor *ed) { shift_normal_lines(ed, 1); }
void act_dedent_line(SoapEditor *ed) { shift_normal_lines(ed, -1); }
