/* review.c — see review.h. The window's text is `git diff`'s; which change a
 * row belongs to is read from it again for each key. */
#include "review.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "editor.h"
#include "editor_changes.h"
#include "editor_paths.h"
#include "editor_refresh.h"
#include "git.h"
#include "syntax.h"
#include "turn.h"

/* ---- changes in the text ----------------------------------------------------------- */

/* One change: a hunk, or a file that has none (binary, empty, only its mode). */
typedef struct {
    size_t nth, file;          /* from 0: of all changes; which file */
    size_t file_row, file_end; /* the file's part: rows [file_row, file_end) */
    size_t head_end;           /* where its first hunk starts; file_end without one */
    size_t row, end;           /* the change itself */
    int binary;
} Change;

static int starts(const Buffer *b, size_t row, const char *with)
{
    size_t n = strlen(with);
    return b->lines[row].len >= n && memcmp(b->lines[row].s, with, n) == 0;
}

/* The change after c (a zeroed one: the first). 1, or 0 at the end. */
static int next_change(const Buffer *b, Change *c)
{
    size_t r = c->end;
    int first = c->end == 0;
    if (first || r >= c->file_end) { /* on to a file */
        while (r < b->nlines && !starts(b, r, "diff --git "))
            r++;
        if (r >= b->nlines)
            return 0;
        c->file += !first;
        c->file_row = r++;
        c->head_end = 0;
        c->binary = 0;
        for (; r < b->nlines && !starts(b, r, "diff --git "); r++) {
            if (!c->head_end && starts(b, r, "@@ "))
                c->head_end = r;
            c->binary |= !c->head_end && starts(b, r, "Binary files ");
        }
        c->file_end = r;
        c->head_end = c->head_end ? c->head_end : r;
        c->row = c->head_end < r ? c->head_end : c->file_row;
    } else {
        c->row = r;
    }
    for (c->end = c->row + 1; c->end < c->file_end; c->end++)
        if (c->head_end < c->file_end && starts(b, c->end, "@@ "))
            break;
    c->nth += !first;
    return 1;
}

/* The change `row` is in; above the first one, that. 0 if there is none. */
static int change_at(const Buffer *b, size_t row, Change *c)
{
    Change next = { 0 };
    int found = 0;
    while (next_change(b, &next) && (!found || next.file_row <= row)) {
        if (found && next.file_row == c->file_row && next.row > row)
            break;
        *c = next;
        found = 1;
    }
    return found;
}

static size_t count_changes(const Buffer *b)
{
    Change c = { 0 };
    size_t n = 0;
    while (next_change(b, &c))
        n++;
    return n;
}

static void go_to(Buffer *b, size_t nth)
{
    Change c = { 0 };
    size_t row = 0;
    while (next_change(b, &c)) {
        row = c.row;
        if (c.nth == nth)
            break;
    }
    b->cur = (Pos){ row, 0 };
}

/* ---- the window ------------------------------------------------------------------------ */

static void fail(SoapEditor *ed, const char *what, AiStrBuf *why)
{
    char first[200];
    snprintf(first, sizeof first, "%.*s", (int)strcspn(ai_strbuf_str(why), "\n"), ai_strbuf_str(why));
    editor_error(ed, "%s: %s", what, first);
    ai_strbuf_free(why);
}

/* Show what is to be reviewed now; the cursor goes to the nth change. */
static int show(SoapEditor *ed, Turn *t, size_t nth)
{
    AiStrBuf diff = { 0 }, names = { 0 }, text = { 0 }, why = { 0 }; /* freed below */
    int rc = turn_diff(t, &diff, &names, &why);
    ai_strbuf_free(&names);
    if (rc < 0 || diff.oom) {
        ai_strbuf_free(&diff);
        fail(ed, "Cannot show the changes", &why);
        return -1;
    }
    if (t->changed)
        ai_strbuf_printf(&text, "Changed since %s, when you last wrote to %s:\n\n", t->since, t->who);
    else
        ai_strbuf_puts(&text, "Nothing left to review.");
    ai_strbuf_add(&text, ai_strbuf_str(&diff), diff.len);
    Buffer *b = editor_scratch(ed, BUF_REVIEW, "*review*", ai_strbuf_str(&text), text.len, t->top);
    ai_strbuf_free(&diff);
    ai_strbuf_free(&text);
    ai_strbuf_free(&why);
    if (!b)
        return -1;
    b->syntax = syntax_named("diff");
    editor_set_mode(ed, MODE_NORMAL);
    go_to(b, nth);
    return 0;
}

int review_open(SoapEditor *ed)
{
    const Buffer *b = editor_buf(ed);
    Change c;
    size_t nth = 0;
    Turn *t = NULL;
    if (b && b->kind == BUF_REVIEW) { /* again: what is there by now? */
        t = turn_of(ed, b->link);
        nth = change_at(b, b->cur.row, &c) ? c.nth : 0;
    }
    if (!t)
        t = turn_here(ed);
    if (!t) {
        editor_error(ed, "Nothing to review: it starts when you send something to an agent in a "
                     "terminal, in a git repository");
        return -1;
    }
    if (show(ed, t, nth) < 0)
        return -1;
    Workspace *w = layout_ws(&ed->layout);
    w->zoom = w->npanes > 1; /* reading needs room; q and Enter show the others again */
    editor_msg(ed, t->changed ? "a accepts, x rejects  ·  A the file, L everything  ·  n p next, "
                                "previous  ·  u undoes"
                              : "No changes since your last message to %s", t->who);
    return 0;
}

void act_review(SoapEditor *ed)
{
    Mode was = ed->mode;
    focus_leave(ed);
    if (review_open(ed) < 0)
        editor_set_mode(ed, was == MODE_TERM ? MODE_TERM : MODE_NORMAL);
}

int review_start(SoapEditor *ed)
{
    char dir[4096];
    if (!window_dir(ed, dir, sizeof dir))
        snprintf(dir, sizeof dir, "%s", ed->tree.root.path ? ed->tree.root.path : ".");
    if (turn_start(ed, dir, "the agent") < 0) {
        editor_error(ed, "Not in a git repository: %s", dir);
        return -1;
    }
    editor_msg(ed, "Reviews now show what changes from here on");
    return 0;
}

/* ---- accepting and rejecting --------------------------------------------------------------- */

static void add_rows(const Buffer *b, size_t from, size_t to, AiStrBuf *out)
{
    for (size_t r = from; r < to; r++) {
        ai_strbuf_add(out, b->lines[r].s, b->lines[r].len);
        ai_strbuf_add(out, "\n", 1);
    }
}

/* The file's path below the repository's top: the window does not show odd
 * names as they are. malloc'd, or NULL. */
static char *path_of(Turn *t, size_t file, AiStrBuf *why)
{
    AiStrBuf diff = { 0 }, names = { 0 }; /* freed below */
    char *path = NULL;
    size_t at = 0;
    if (turn_diff(t, &diff, &names, why) == 0) {
        for (; file && at < names.len; file--)
            at += strlen(names.s + at) + 1;
        if (at < names.len)
            path = strdup(names.s + at);
    }
    ai_strbuf_free(&diff);
    ai_strbuf_free(&names);
    return path;
}

static int add_file(Turn *t, const Buffer *b, const Change *c, AiStrBuf *patch, AiStrBuf *why)
{
    if (!c->binary) {
        add_rows(b, c->file_row, c->file_end, patch);
        return 0;
    }
    char *path = path_of(t, c->file, why); /* freed below */
    int rc = path ? turn_file_patch(t, path, patch, why) : -1;
    free(path);
    return rc;
}

/* A file of the review that has unsaved edits here, or NULL. */
static const char *unsaved_in(const SoapEditor *ed, const Buffer *b, const Change *only)
{
    Change c = { 0 };
    while (next_change(b, &c)) {
        char rel[2048], path[4200];
        size_t line;
        if ((only && c.file != only->file) ||
            !git_diff_target(b, c.row, rel, sizeof rel, &line))
            continue;
        snprintf(path, sizeof path, "%s/%s", b->link, rel);
        const Buffer *open = layout_find_buffer(&ed->layout, path);
        if (open && open->dirty)
            return open->path;
    }
    return NULL;
}

enum { ONE, FILE_OF_IT, ALL };

static void decide(SoapEditor *ed, int scope, int reject)
{
    Buffer *b = editor_buf(ed);
    Turn *t = turn_of(ed, b->link);
    AiStrBuf patch = { 0 }, why = { 0 }; /* freed below, or taken over */
    Change c;
    int rc = 0;
    if (!t || !change_at(b, b->cur.row, &c)) {
        editor_msg(ed, "Nothing left to review");
        return;
    }
    const char *unsaved = reject ? unsaved_in(ed, b, scope == ALL ? NULL : &c) : NULL;
    if (unsaved) {
        editor_error(ed, "%s has unsaved edits: save or undo them first",
                     editor_display_path(ed, unsaved));
        return;
    }
    size_t nth = c.nth;
    if (scope == ALL) {
        Change each = { 0 };
        for (size_t last = SIZE_MAX; rc == 0 && next_change(b, &each); last = each.file)
            if (each.file != last)
                rc = add_file(t, b, &each, &patch, &why);
    } else if (scope == FILE_OF_IT || c.binary || c.head_end == c.file_end) {
        for (nth = 0, rc = add_file(t, b, &c, &patch, &why); c.row > c.head_end; c.row--)
            nth += starts(b, c.row, "@@ ") != 0;
        nth = c.nth - nth; /* the file's first change: the next file takes its place */
    } else {
        add_rows(b, c.file_row, c.head_end, &patch);
        add_rows(b, c.row, c.end, &patch);
    }
    if (rc == 0 && patch.oom)
        rc = -1;
    if (rc == 0)
        rc = turn_apply(t, &patch, reject, &why);
    ai_strbuf_free(&patch);
    if (rc < 0) {
        show(ed, t, nth);
        fail(ed, reject ? "Not rejected, the file has changed there since" : "Not accepted", &why);
        return;
    }
    if (reject)
        editor_refresh_soon(ed);
    if (show(ed, t, nth) < 0)
        return;
    size_t left = count_changes(editor_buf(ed));
    const char *did = reject ? "Rejected" : "Accepted";
    if (left)
        editor_msg(ed, "%s  ·  %zu left  ·  u undoes", did, left);
    else
        editor_msg(ed, "%s  ·  all reviewed  ·  u undoes, q closes", did);
}

static void undo(SoapEditor *ed)
{
    const Buffer *b = editor_buf(ed);
    Turn *t = turn_of(ed, b->link);
    AiStrBuf why = { 0 }; /* freed by fail(), else empty */
    Change c;
    size_t nth = change_at(b, b->cur.row, &c) ? c.nth : 0;
    int rejected = 0, rc = t ? turn_undo(t, &rejected, &why) : 0;
    if (rc == 0) {
        editor_msg(ed, "Nothing to undo in this review");
        return;
    }
    if (rc < 0) {
        fail(ed, "Cannot undo that, the file has changed there since", &why);
        return;
    }
    if (rejected)
        editor_refresh_soon(ed);
    if (show(ed, t, nth) == 0)
        editor_msg(ed, "Undone: it is %s again", rejected ? "in the file" : "to be reviewed");
}

/* ---- keys -------------------------------------------------------------------------------------- */

static void step(SoapEditor *ed, int dir)
{
    Buffer *b = editor_buf(ed);
    Change c = { 0 };
    size_t to = SIZE_MAX, n = 0, nth = 0;
    while (next_change(b, &c)) {
        n++;
        if (dir > 0 ? to == SIZE_MAX && c.row > b->cur.row : c.row < b->cur.row) {
            to = c.row;
            nth = c.nth;
        }
    }
    if (to == SIZE_MAX) {
        editor_msg(ed, dir > 0 ? "No more changes" : "No earlier changes");
        return;
    }
    b->cur = (Pos){ to, 0 };
    editor_msg(ed, "%zu of %zu", nth + 1, n);
}

void act_review_accept_all(SoapEditor *ed) { (void)ed; }
void act_review_reject_all(SoapEditor *ed) { (void)ed; }

int review_view_action(SoapEditor *ed, void (*fn)(SoapEditor *))
{
    const Buffer *b = layout_buf(&ed->layout);
    if (ed->mode != MODE_NORMAL || !b || b->kind != BUF_REVIEW || editor_sidebar_focused(ed))
        return 0;
    if (fn == act_append)
        decide(ed, ONE, 0);
    else if (fn == act_delete_char)
        decide(ed, ONE, 1);
    else if (fn == act_append_end)
        decide(ed, FILE_OF_IT, 0);
    else if (fn == act_review_accept_all)
        decide(ed, ALL, 0);
    else if (fn == act_review_reject_all)
        decide(ed, ALL, 1);
    else if (fn == act_close_tool)
        focus_close(ed);
    else if (fn == act_undo)
        undo(ed);
    else if (fn == act_change_next || (fn == act_search_next && !ed->search_on))
        step(ed, 1);
    else if (fn == act_change_prev || fn == act_paste || (fn == act_search_prev && !ed->search_on))
        step(ed, -1);
    else
        return 0;
    ed->count = 0;
    return 1;
}
