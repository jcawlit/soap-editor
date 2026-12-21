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
#include "keymap.h"
#include "lookup.h"
#include "results.h"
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
    if (jumps_go_to(ed, NULL, path, row + 1, col + 1) == 0)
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

static void follow_term(SoapEditor *ed, const Diagnostic *d)
{
    char dir[4096];
    const char *base = window_dir(ed, dir, sizeof dir) ? dir : NULL;
    focus_code_pane(ed);
    jumps_go_to(ed, base, d->path, d->line, d->col);
}

static void follow_funcs(SoapEditor *ed, const Buffer *b)
{
    size_t line = strtoul(buffer_line(b, b->cur.row)->s, NULL, 10);
    if (line == 0 || !b->link)
        return;
    char *path = strdup(b->link);
    focus_code_pane(ed);
    if (path)
        jumps_go_to(ed, NULL, path, line, 1);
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
    if (b->kind == BUF_REVIEW)
        layout_ws(&ed->layout)->zoom = 0;
    focus_code_pane(ed);
    jumps_go_to(ed, NULL, path, line, 1);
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
    if (b->kind == BUF_OUTPUT)
        results_follow(ed); /* :grep, :make */
    else if (b->kind == BUF_TERM && parse_diagnostic_line(l->s, l->len, &d))
        follow_term(ed, &d); /* file:line:col: in a terminal */
    else if (b->kind == BUF_FUNCS)
        follow_funcs(ed, b);
    else if (b->kind == BUF_DIFF || b->kind == BUF_REVIEW)
        follow_diff(ed, b);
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
    if (b && (b->kind == BUF_DIFF || b->kind == BUF_REVIEW || b->kind == BUF_OUTPUT || b->kind == BUF_FUNCS))
        act_follow(ed);
    else
        editor_msg(ed, "gf opens the file of a line in a diff or in :make output");
}

static void got_macro_reg(SoapEditor *ed, int ch)
{
    if (ch == ':') {
        act_command_prompt(ed);
        return;
    }
    if (ch < 'a' || ch > 'z') {
        editor_error(ed, "Macro register must be a-z");
        return;
    }
    int idx = ch - 'a';
    ed->macro.len[idx] = 0;
    ed->macro.rec = ch;
    editor_msg(ed, "Recording @%c  (press q to stop)", ch);
}

static void play_macro_reg(SoapEditor *ed, int reg, size_t count)
{
    if (ed->macro.replaying || reg < 'a' || reg > 'z')
        return;
    int idx = reg - 'a';
    size_t n = ed->macro.len[idx];
    if (!n || !ed->macro.buf[idx]) {
        editor_error(ed, "Macro @%c is empty", reg);
        return;
    }
    int *copy = malloc(n * sizeof *copy); /* snapshot in case macro edits state */
    if (!copy)
        return;
    memcpy(copy, ed->macro.buf[idx], n * sizeof *copy);
    ed->macro.last = reg;
    ed->macro.replaying = 1;
    for (size_t c = 0; c < count; c++)
        for (size_t i = 0; i < n; i++)
            keymap_handle(ed, copy[i]);
    ed->macro.replaying = 0;
    free(copy);
}

static void got_macro_play(SoapEditor *ed, int ch)
{
    int reg = ch == '@' ? ed->macro.last : ch;
    if (reg < 'a' || reg > 'z') {
        editor_error(ed, ch == '@' ? "No previous macro" : "Macro register must be a-z");
        return;
    }
    play_macro_reg(ed, reg, ed->await_count ? ed->await_count : 1);
}

void act_macro_play(SoapEditor *ed)
{
    if (ed->macro.replaying)
        return;
    ed->await = got_macro_play;
    ed->await_key = '@';
    ed->await_count = act_count(ed);
}

void act_close_tool(SoapEditor *ed)
{
    if (ed->macro.rec) {
        int r = ed->macro.rec;
        int idx = r - 'a';
        /* Drop the trailing 'q' that ended recording. */
        if (ed->macro.len[idx] > 0 && ed->macro.buf[idx][ed->macro.len[idx] - 1] == 'q')
            ed->macro.len[idx]--;
        ed->macro.rec = 0;
        editor_msg(ed, "Recorded @%c (%zu keys)", r, ed->macro.len[idx]);
        return;
    }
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
    else if (b) {
        ed->await = got_macro_reg;
        ed->await_key = 'q';
        ed->await_count = 0;
    }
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
    editor_set_mode(ed, MODE_NORMAL);
    editor_msg(ed, "NORMAL  ·  move, / search, v + y yank, p paste  ·  i: type again");
}

/* Alt+e: out of whatever is being typed; on a terminal, also back into it. */
void act_stop_typing(SoapEditor *ed)
{
    switch (ed->mode) {
    case MODE_TERM:   act_term_leave(ed); break;
    case MODE_INSERT: act_insert_escape(ed); break;
    case MODE_TREE:   focus_arrive(ed); break;
    case MODE_NORMAL: editor_term_enter(ed); break; /* does nothing on a file */
    default:          act_to_normal(ed); break;
    }
}
