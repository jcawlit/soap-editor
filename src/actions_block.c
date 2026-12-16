/* actions_block.c — VISUAL J K H L: move the selected lines. J and K swap
 * them with the line below / above; H and L take off / add one indent. The
 * selection stays, so the keys can be pressed again. */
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
static long shift_line(Buffer *b, size_t row, int dir, int tabs)
{
    const Line *l = &b->lines[row];
    size_t cut = 0, add = dir > 0 && l->len ? tabs ? 1 : SOAP_TAB_WIDTH : 0;
    if (dir < 0 && l->len && l->s[0] == '\t')
        cut = 1;
    else if (dir < 0)
        while (cut < SOAP_TAB_WIDTH && cut < l->len && l->s[cut] == ' ')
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

static void shift_rows(SoapEditor *ed, int dir)
{
    Buffer *b = editor_edit_buf(ed);
    Pos s, e;
    if (!b || !editor_visual_bounds(ed, &s, &e) || snapshot_once(ed, b) < 0)
        return;
    int tabs = b->syntax && b->syntax == syntax_named("make");
    for (size_t r = s.row; r <= e.row && !tabs; r++)
        tabs = b->lines[r].len && b->lines[r].s[0] == '\t';
    for (size_t n = act_count(ed); n; n--)
        for (size_t r = s.row; r <= e.row; r++) {
            long by = shift_line(b, r, dir, tabs);
            if (r == b->cur.row)
                b->cur.col = moved_col(b->cur.col, by);
            if (r == ed->vanchor.row)
                ed->vanchor.col = moved_col(ed->vanchor.col, by);
        }
    ed->block_edits = b->edits;
}

void act_block_right(SoapEditor *ed) { shift_rows(ed, 1); }
void act_block_left(SoapEditor *ed)  { shift_rows(ed, -1); }
