/* actions_tools.c — key actions for C lookups and read-only tool tabs:
 * K (man), gd (definition), Enter (follow a :funcs / *output* line,
 * send the AI Prompt), q. */
#include "actions.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "commands.h"
#include "editor.h"
#include "editor_paths.h"
#include "jumps.h"
#include "editor_term.h"
#include "lookup.h"
#include "runner.h"
#include "wiki.h"

static int word_under_cursor(SoapEditor *ed, char *word, size_t cap)
{
    Buffer *b = editor_buf(ed);
    if (b && lookup_word_at(buffer_line(b, b->cur.row), b->cur.col, word, cap))
        return 1;
    editor_error(ed, "No identifier under the cursor");
    return 0;
}

/* Open `path` (relative to `base` unless absolute) at 1-based line/col. */
static int jump_to(SoapEditor *ed, const char *base, const char *path, size_t line, size_t col)
{
    char full[4200];
    jumps_record(ed); /* Ctrl+o comes back here */
    if (path[0] != '/' && base)
        snprintf(full, sizeof full, "%s/%s", base, path);
    else
        snprintf(full, sizeof full, "%s", path);
    if (editor_open(ed, full, 0) < 0)
        return -1;
    Buffer *b = editor_buf(ed);
    b->cur = (Pos){ line ? line - 1 : 0, col ? col - 1 : 0 };
    buffer_clamp(b, 0);
    editor_set_mode(ed, MODE_NORMAL);
    return 0;
}

void act_lookup_man(SoapEditor *ed)
{
    char word[128], name[160];
    char *text;
    size_t len;
    if (!word_under_cursor(ed, word, sizeof word))
        return;
    Geometry g;
    editor_geometry(ed, &g);
    if (lookup_man(word, g.pane_w[layout_ws(&ed->layout)->active] - 8, &text, &len) < 0) {
        editor_error(ed, "No manual entry for %s", word);
        return;
    }
    snprintf(name, sizeof name, "*man:%s*", word);
    if (editor_scratch(ed, BUF_MAN, name, text, len, NULL))
        editor_msg(ed, "man %s  ·  q closes", word);
    free(text);
}

void act_goto_def(SoapEditor *ed)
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

/* Use another pane for jumps out of a tool tab, so the tool stays visible:
 * the first one showing a file, else any other. */
static void focus_code_pane(SoapEditor *ed)
{
    Workspace *w = layout_ws(&ed->layout);
    size_t other = SIZE_MAX;
    for (size_t i = 0; w && i < w->npanes; i++) {
        const Pane *p = &w->panes[i];
        if (i == w->active)
            continue;
        if (p->view.buf && p->view.buf->kind == BUF_FILE) {
            other = i;
            break;
        }
        if (other == SIZE_MAX)
            other = i;
    }
    if (other != SIZE_MAX)
        layout_focus_pane(&ed->layout, other);
}

static void follow_output(SoapEditor *ed, const Buffer *b)
{
    const Line *l = buffer_line(b, b->cur.row);
    Diagnostic d;
    if (!parse_diagnostic_line(l->s, l->len, &d)) {
        editor_error(ed, "Not a file:line diagnostic");
        return;
    }
    char dir[4096];
    const char *from = b->link ? b->link : window_dir(ed, dir, sizeof dir) ? dir : NULL;
    char *base = from ? strdup(from) : NULL; /* b may be reused by the jump */
    focus_code_pane(ed);
    jump_to(ed, base, d.path, d.line, d.col);
    free(base);
}

static void follow_funcs(SoapEditor *ed, const Buffer *b)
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

/* Enter in a diff: the file, at the line under the cursor. */
static void follow_diff(SoapEditor *ed, const Buffer *b)
{
    char rel[2048], path[4200];
    size_t line;
    int found = git_diff_target(b, b->cur.row, rel, sizeof rel, &line);
    if (found)
        snprintf(path, sizeof path, "%s/%s", b->link ? b->link : "", rel);
    if (!found || access(path, F_OK) < 0) {
        editor_error(ed, "There is no file to open for this line");
        return;
    }
    focus_code_pane(ed);
    jump_to(ed, NULL, path, line, 1);
}

/* Enter on a wiki line with a link opens it; returns 0 if there is none. */
static int follow_wiki(SoapEditor *ed, const Buffer *b)
{
    const Line *l = buffer_line(b, b->cur.row);
    int is_list = strcmp(b->path, "*wiki*") == 0 || strncmp(b->path, "*wiki search", 12) == 0;
    size_t row;
    const WikiPage *p = wiki_link(l->s, l->len, is_list, &row);
    return p && wiki_show(ed, p->name, row, 1) == 0;
}

/* Enter: jump from a tool tab, send the AI Prompt; in a normal file, go to
 * the next line. (In INSERT, Enter is act_insert_newline() everywhere.) */
void act_follow(SoapEditor *ed)
{
    const Buffer *b = editor_buf(ed);
    if (!b)
        return;
    Diagnostic d;
    const Line *l = buffer_line(b, b->cur.row);
    if (b->kind == BUF_OUTPUT ||
        (b->kind == BUF_TERM && parse_diagnostic_line(l->s, l->len, &d)))
        follow_output(ed, b); /* file:line:col: in :make output or a terminal */
    else if (b->kind == BUF_FUNCS)
        follow_funcs(ed, b);
    else if (b->kind == BUF_DIFF)
        follow_diff(ed, b);
    else if (b->kind == BUF_AI_PROMPT)
        act_ai_send(ed);
    else if (b->kind == BUF_WIKI && follow_wiki(ed, b))
        return;
    else {
        act_down(ed);
        act_line_start(ed);
    }
}

/* gf: like Enter where a line names a file. The AI's diff never gets here:
 * ai_review.c does it. */
void act_goto_file(SoapEditor *ed)
{
    const Buffer *b = editor_buf(ed);
    if (b && (b->kind == BUF_DIFF || b->kind == BUF_OUTPUT || b->kind == BUF_FUNCS))
        act_follow(ed);
    else
        editor_msg(ed, "gf opens the file of a line in a diff or in :make output");
}

void act_close_tool(SoapEditor *ed)
{
    const Buffer *b = editor_buf(ed);
    const TermPane *tp = editor_term(ed);
    if (b && b->kind == BUF_WIKI && wiki_go_back(ed))
        return;
    if (b && b->kind == BUF_WIKI)
        ed->wiki_nback = 0;
    if (tp && !tp->exited) /* b is the terminal's text copy: never close a live shell */
        editor_msg(ed, "A running terminal closes with :q (or exit the shell)");
    else if ((b && b->readonly) || tp)
        editor_close_view(ed, 1);
    else if (b || tp)
        editor_msg(ed, "q closes read-only windows (wiki, man, output); :q closes files and terminals");
}

/* Ctrl+t: a shell in a split (the same as :term). */
void act_open_terminal(SoapEditor *ed)
{
    editor_term_open(ed, TERM_AUTO);
}

/* TERM -> NORMAL: the terminal stays open, and its text can be moved
 * through, searched and yanked like a file; i goes back to typing. */
void act_term_leave(SoapEditor *ed)
{
    ed->term_copy_of = NULL; /* recopy, cursor on the program's cursor */
    editor_set_mode(ed, MODE_NORMAL);
    editor_msg(ed, "NORMAL  ·  move, / search, v + y yank, p paste  ·  i: type again");
}
