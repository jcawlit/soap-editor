/* ai_review.c — the diff window: the AI's edits, hunk by hunk, and the keys
 * that accept and reject them. The window's text is all there is to say where
 * a hunk is: ai_diff_at() reads it. See ai.h. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "ai.h"
#include "ai_review_text.h"
#include "ai_ui.h"
#include "editor.h"
#include "editor_changes.h"
#include "editor_refresh.h"

/* ---- the window's text --------------------------------------------------------------------- */

/* Put the cursor of every window on the diff, and of one opened later, there. */
static void set_cursor(SoapEditor *ed, Pos to)
{
    Buffer *b = ed->ai->diff;
    b->cur = to;
    buffer_clamp(b, 0);
    for (size_t w = 0; w < ed->layout.nws; w++)
        for (size_t p = 0; p < ed->layout.ws[w].npanes; p++)
            if (ed->layout.ws[w].panes[p].view.buf == b)
                ed->layout.ws[w].panes[p].view.cur = b->cur;
}

void ai_review_refresh(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiStrBuf shown = { 0 }, why = { 0 }; /* both freed below */
    ai->review_due = 0;
    ai_changes_free(&ai->changes);
    int rc = ai_changes_read(&ai->work, &ai->changes, &why);
    ai->hunks = ai_changes_text(&ai->changes, &shown);
    ai->drawn = ai_hash(AI_HASH_START, ai_strbuf_str(&shown), shown.len);
    Pos cur = ai->diff->cur;
    ai_ui_set_text(ed, ai->diff, ai_strbuf_str(&shown), shown.len);
    set_cursor(ed, ai->hunks ? cur : (Pos){ 0, 0 }); /* it does not follow the end */
    if (rc < 0)
        editor_error(ed, "Cannot see what the AI changed: %s", ai_strbuf_str(&why));
    else if (shown.oom)
        editor_error(ed, "Out of memory: %s is incomplete", ai->diff->path);
    ai_strbuf_free(&shown);
    ai_strbuf_free(&why);
}

void ai_review_edited(SoapEditor *ed) { ed->ai->review_due = 1; }

void ai_review_flush(SoapEditor *ed)
{
    unsigned long long before = ed->ai->drawn;
    if (!ed->ai->review_due)
        return;
    ai_review_refresh(ed);
    ed->ai->staged |= ed->ai->drawn != before;
    if (ed->ai->work.kind == AI_WT_SNAPSHOT)
        editor_refresh_soon(ed); /* these are the user's files */
}

/* The window's text: malloc'd, or NULL + message. */
static char *shown_text(SoapEditor *ed, size_t *len)
{
    const Buffer *b = ed->ai->diff;
    char *s = buffer_get_range(b, (Pos){ 0, 0 },
                               (Pos){ b->nlines - 1, b->lines[b->nlines - 1].len }, len);
    if (!s)
        editor_error(ed, "Out of memory");
    return s;
}

/* ---- moving ----------------------------------------------------------------------------------- */

/* Put the cursor on hunk i, or the last one. */
static void go_to_hunk(SoapEditor *ed, size_t i)
{
    size_t len, row = 0;
    char *s = shown_text(ed, &len); /* freed below */
    AiDiffReader r = { .s = s, .len = len };
    AiDiffPart p;
    for (size_t k = 0; s && k <= i && ai_diff_next(&r, &p) == 1; k++)
        row = p.row;
    free(s);
    set_cursor(ed, (Pos){ row, 0 });
}

static void move(SoapEditor *ed, int dir)
{
    size_t len, row = ed->ai->diff->cur.row, to = SIZE_MAX;
    char *s = shown_text(ed, &len); /* freed below */
    AiDiffReader r = { .s = s, .len = len };
    AiDiffPart p;
    while (s && ai_diff_next(&r, &p) == 1) {
        if (dir > 0 ? p.row > row : p.row >= row) {
            to = dir > 0 ? p.row : to;
            break;
        }
        to = dir < 0 ? p.row : to;
    }
    free(s);
    if (to == SIZE_MAX)
        editor_msg(ed, "No %s hunk", dir < 0 ? "earlier" : "later");
    else
        set_cursor(ed, (Pos){ to, 0 });
}

static void next_hunk(SoapEditor *ed) { move(ed, 1); }
static void prev_hunk(SoapEditor *ed) { move(ed, -1); }

/* ---- the hunk under the cursor ------------------------------------------------------------------ */

typedef struct {
    AiChange *file;
    AiHunks all;   /* of the file; free it. None: only the file as a whole */
    size_t i;      /* which of them */
    size_t before; /* hunks in the files above */
    size_t old_line, new_line; /* from 0 */
} Target;

/* 1, or 0 + message. */
static int find_target(SoapEditor *ed, Target *t)
{
    size_t len, row = ed->ai->diff->cur.row;
    char *s = shown_text(ed, &len); /* freed below */
    AiStrBuf base = { 0 }, now = { 0 }; /* both freed below */
    AiDiffPart p, q;
    *t = (Target){ 0 };
    int found = s && ai_diff_at(s, len, row, &p) && (t->file = ai_changes_at(&ed->ai->changes, &p)) != NULL &&
                ai_change_hunks(t->file, &base, &now, &t->all) == 0;
    while (found && t->i < t->all.n && memcmp(&t->all.h[t->i], &p.h, sizeof p.h) != 0)
        t->i++;
    found = found && (p.note ? !t->all.n : t->i < t->all.n);
    if (found) {
        t->old_line = p.note ? 0 : ai_diff_old_line(&p, row);
        t->new_line = p.note ? 0 : ai_diff_new_line(&p, row);
        AiDiffReader r = { .s = s, .len = len };
        while (ai_diff_next(&r, &q) == 1 && q.row < p.row)
            t->before++;
        t->before -= t->i;
    } else if (s) {
        editor_msg(ed, "There is no edit on this line");
    }
    free(s);
    ai_strbuf_free(&base);
    ai_strbuf_free(&now);
    if (!found)
        ai_hunks_free(&t->all);
    return found;
}

/* A command may be changing the same files right now. 1 + message. */
static int is_running(SoapEditor *ed)
{
    if (ed->ai->state != AI_RUNNING && ed->ai->state != AI_STOPPING)
        return 0;
    editor_error(ed, "A command is running (Ctrl+c stops it)");
    return 1;
}

static void accept(SoapEditor *ed, int whole_file)
{
    Target t;
    AiSession *ai = ed->ai;
    AiStrBuf text = { 0 }, names = { 0 }, why = { 0 }; /* all freed below */
    if (is_running(ed) || !find_target(ed, &t))
        return;
    int git = ai->work.kind == AI_WT_GIT, part = !whole_file && t.all.n > 1;
    size_t to = t.before + (whole_file ? 0 : t.i);
    char what[SOAP_MSG_MAX];
    snprintf(what, sizeof what, "%.200s", t.file->path);
    if (part)
        ai_diff_apply_one(&t.file->base, &t.file->now, t.all.h[t.i], &text);
    ai_hunks_free(&t.all);
    if (git && ai_work_unsaved(ed, t.file->path)) {
        ai_strbuf_free(&text);
        return;
    }
    int rc = -1;
    if (text.oom)
        ai_strbuf_puts(&why, "out of memory");
    else
        rc = ai_land_file(&ai->work, t.file, part ? &text : NULL, &names, &why);
    if (git)
        editor_refresh_soon(ed);
    ai_review_refresh(ed); /* (t.file is gone) */
    go_to_hunk(ed, to);
    if (rc < 0)
        editor_error(ed, "%s: %s  ·  nothing changed", what, ai_strbuf_str(&why));
    else if (rc && names.len)
        editor_error(ed, "Conflict: resolve <<<<<<< in %s, then x removes the edit here", names.s);
    else if (rc)
        editor_error(ed, "Accepted into %s, but it is still shown: %s", what, ai_strbuf_str(&why));
    else
        editor_msg(ed, git ? "Accepted into %s, on disk" : "Accepted in %s", what);
    ai_strbuf_free(&text);
    ai_strbuf_free(&names);
    ai_strbuf_free(&why);
}

static void accept_hunk(SoapEditor *ed) { accept(ed, 0); }
static void accept_file(SoapEditor *ed) { accept(ed, 1); }

/* Undo the hunk where the AI works. 0, or -1 + message. */
static int reject(SoapEditor *ed, const Target *t)
{
    AiSession *ai = ed->ai;
    AiStrBuf text = { 0 }, why = { 0 }; /* both freed below */
    int direct = ai->work.kind == AI_WT_SNAPSHOT, part = t->all.n > 1;
    if (is_running(ed) || (direct && ai_work_unsaved(ed, t->file->path)))
        return -1;
    if (part)
        ai_diff_apply_one(&t->file->now, &t->file->base, ai_hunk_reversed(t->all.h[t->i]), &text);
    int rc = text.oom ? -1 : ai_unchange(&ai->work, t->file, part ? &text : NULL, &why);
    if (direct)
        editor_refresh_soon(ed);
    ai_review_refresh(ed); /* (t->file is gone) */
    go_to_hunk(ed, t->before + t->i);
    if (rc < 0)
        editor_error(ed, "Not rejected: %s", why.len ? why.s : "out of memory");
    ai_strbuf_free(&text);
    ai_strbuf_free(&why);
    return rc;
}

static void reject_hunk(SoapEditor *ed)
{
    Target t;
    if (find_target(ed, &t) && reject(ed, &t) == 0)
        editor_msg(ed, "Rejected  ·  r also tells the AI why");
    ai_hunks_free(&t.all);
}

/* r: reject, and go on writing in the Prompt. */
static void reject_note(SoapEditor *ed)
{
    Target t;
    AiStrBuf note = { 0 }; /* freed below */
    if (!find_target(ed, &t))
        return;
    const Buffer *b = ed->ai->prompt;
    ai_strbuf_puts(&note, b->lines[b->nlines - 1].len ? "\n" : "");
    ai_strbuf_printf(&note, "%s:%zu rejected: ", t.file->path, t.old_line + 1);
    if (reject(ed, &t) == 0) {
        if (note.oom || ai_ui_add_to_prompt(ed, note.s, note.len) < 0)
            editor_error(ed, "Out of memory");
        else if (ai_ui_open(ed) == 0)
            act_append_end(ed); /* type the reason there */
    }
    ai_strbuf_free(&note);
    ai_hunks_free(&t.all);
}

/* gf, Enter: the user's own file takes the diff's place. With a worktree its
 * lines are the old side of the diff; without, it has the edits already. */
/* Is the file in a window here? Then that one has the focus: 1. */
static int shown(SoapEditor *ed, const char *path)
{
    const Buffer *b = layout_find_buffer(&ed->layout, path);
    size_t at = b ? ai_ui_pane_of(layout_ws(&ed->layout), b) : SIZE_MAX;
    return at != SIZE_MAX && layout_focus_pane(&ed->layout, at) == 0;
}

static void go_to_file(SoapEditor *ed)
{
    Target t;
    AiStrBuf full = { 0 }; /* freed below */
    if (!find_target(ed, &t))
        return;
    const AiWorktree *w = &ed->ai->work;
    int direct = w->kind == AI_WT_SNAPSHOT;
    ai_strbuf_printf(&full, "%s/%s", strcmp(w->top, "/") == 0 ? "" : w->top, t.file->path);
    if (!direct && t.file->is_new) {
        editor_msg(ed, "%s is new: it is there once you accept it (a)", t.file->path);
    } else if (direct && t.file->gone) {
        editor_msg(ed, "%s is deleted: x brings it back", t.file->path);
    } else if (!full.oom && (shown(ed, full.s) || editor_open(ed, full.s, 0) == 0)) {
        Buffer *b = editor_buf(ed);
        b->cur = (Pos){ direct ? t.new_line : t.old_line, 0 };
        buffer_clamp(b, 0);
        editor_msg(ed, "Line %zu  ·  :ai diff goes back to the review", b->cur.row + 1);
    }
    ai_strbuf_free(&full);
    ai_hunks_free(&t.all);
}

int ai_review_action(SoapEditor *ed, void (*fn)(SoapEditor *))
{
    static const struct {
        void (*usual)(SoapEditor *), (*here)(SoapEditor *);
    } keys[] = {
        { act_append,       accept_hunk },
        { act_append_end,   accept_file },
        { act_delete_char,  reject_hunk },
        { act_replace_char, reject_note },
        { act_change_next,  next_hunk },
        { act_change_prev,  prev_hunk },
        { act_follow,       go_to_file },
        { act_goto_file,    go_to_file },
    };
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++)
        if (keys[i].usual == fn) {
            ed->count = 0; /* one at a time */
            keys[i].here(ed);
            return 1;
        }
    return 0;
}

/* ---- commands --------------------------------------------------------------------------------------- */

int ai_review_show(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (ai->state != AI_RUNNING)
        ai_review_refresh(ed); /* the user may have been in the files, too */
    if (ai_ui_show(ed, ai->diff) < 0)
        return -1;
    editor_set_mode(ed, MODE_NORMAL);
    if (ai->hunks)
        editor_msg(ed, "%zu to review  ·  a accept  x reject  r reject + say why  A whole file  "
                       "]c next  ·  L land all  X drop all", ai->hunks);
    else
        editor_msg(ed, "No edits are waiting for your review  ·  q closes");
    return 0;
}
