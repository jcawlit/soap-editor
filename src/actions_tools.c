/* actions_tools.c — key actions for C lookups and read-only tool tabs:
 * K (man), gd (definition), Enter (follow a :funcs / *output* line), q. */
#include "actions.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "editor.h"
#include "editor_term.h"
#include "lookup.h"
#include "runner.h"

static int word_under_cursor(TrimEditor *ed, char *word, size_t cap)
{
    Buffer *b = editor_buf(ed);
    if (b && lookup_word_at(buffer_line(b, b->cur.row), b->cur.col, word, cap))
        return 1;
    editor_error(ed, "No identifier under the cursor");
    return 0;
}

/* Open `path` (relative to `base` unless absolute) at 1-based line/col. */
static int jump_to(TrimEditor *ed, const char *base, const char *path, size_t line, size_t col)
{
    char full[4200];
    if (path[0] != '/' && base)
        snprintf(full, sizeof full, "%s/%s", base, path);
    else
        snprintf(full, sizeof full, "%s", path);
    if (editor_open(ed, full) < 0)
        return -1;
    Buffer *b = editor_buf(ed);
    b->cur = (Pos){ line ? line - 1 : 0, col ? col - 1 : 0 };
    buffer_clamp(b, 0);
    editor_set_mode(ed, MODE_NORMAL);
    return 0;
}

void act_lookup_man(TrimEditor *ed)
{
    char word[128], name[160];
    char *text;
    size_t len;
    if (!word_under_cursor(ed, word, sizeof word))
        return;
    Geometry g;
    editor_geometry(ed, &g);
    if (lookup_man(word, g.pane_w[0] - 8, &text, &len) < 0) {
        editor_error(ed, "No manual entry for %s", word);
        return;
    }
    snprintf(name, sizeof name, "*man:%s*", word);
    if (editor_scratch(ed, BUF_MAN, name, text, len, NULL))
        editor_msg(ed, "man %s  ·  q closes", word);
    free(text);
}

void act_goto_def(TrimEditor *ed)
{
    char word[128], *path;
    size_t row, col;
    if (!word_under_cursor(ed, word, sizeof word))
        return;
    const Buffer *b = editor_buf(ed);
    const char *first = b->kind == BUF_FILE ? b->path : NULL;
    if (lookup_find_def(ed->tree.root.path, first, word, &path, &row, &col) < 0) {
        editor_error(ed, "No definition found for %s", word);
        return;
    }
    if (jump_to(ed, NULL, path, row + 1, col + 1) == 0)
        editor_msg(ed, "%s:%zu: %s", editor_display_path(ed, path), row + 1, word);
    free(path);
}

/* Use the other pane for jumps out of a tool tab, so the tool stays visible. */
static void focus_code_pane(TrimEditor *ed)
{
    Workspace *w = layout_ws(&ed->layout);
    if (w && w->npanes == 2)
        layout_focus_pane(&ed->layout, 1 - w->active);
}

static void follow_output(TrimEditor *ed, const Buffer *b)
{
    const Line *l = buffer_line(b, b->cur.row);
    Diagnostic d;
    if (!parse_diagnostic_line(l->s, l->len, &d)) {
        editor_error(ed, "Not a file:line diagnostic");
        return;
    }
    char *base = b->link ? strdup(b->link) : NULL; /* b may be reused by the jump */
    focus_code_pane(ed);
    jump_to(ed, base, d.path, d.line, d.col);
    free(base);
}

static void follow_funcs(TrimEditor *ed, const Buffer *b)
{
    size_t line = strtoul(buffer_line(b, b->cur.row)->s, NULL, 10);
    if (line == 0 || !b->link)
        return;
    char *path = strdup(b->link);
    focus_code_pane(ed);
    if (path)
        jump_to(ed, NULL, path, line, 1);
    free(path);
}

/* Enter: jump from a tool tab; in a normal file, go to the next line. */
void act_follow(TrimEditor *ed)
{
    const Buffer *b = editor_buf(ed);
    if (!b)
        return;
    if (b->kind == BUF_OUTPUT)
        follow_output(ed, b);
    else if (b->kind == BUF_FUNCS)
        follow_funcs(ed, b);
    else {
        act_down(ed);
        act_line_start(ed);
    }
}

void act_close_tool(TrimEditor *ed)
{
    const Buffer *b = editor_buf(ed);
    const TermPane *tp = editor_term(ed);
    if ((b && b->readonly) || (tp && tp->exited))
        editor_close_tab(ed, 1);
    else if (b || tp)
        editor_msg(ed, "q closes read-only tabs; use :q for files and terminals");
}

/* Ctrl+t: a shell in a split (the same as :term). */
void act_open_terminal(TrimEditor *ed)
{
    editor_term_open(ed, 0);
}

/* TERM -> NORMAL: the terminal stays open; i re-enters, Ctrl+u/d scroll. */
void act_term_leave(TrimEditor *ed)
{
    editor_set_mode(ed, MODE_NORMAL);
    editor_msg(ed, "NORMAL  ·  i: back to the terminal, Ctrl+u/Ctrl+d: scroll, :q: close it");
}
