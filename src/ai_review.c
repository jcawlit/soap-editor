/* ai_review.c — the diff window: the AI's edits, hunk by hunk, and the keys
 * that accept and reject them. The window's text is all there is to say where
 * a hunk is: ai_diff_at() reads it. See ai.h. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "ai.h"
#include "ai_accept.h"
#include "ai_diff.h"
#include "ai_ui.h"
#include "editor.h"
#include "editor_changes.h"

/* ---- the window's text --------------------------------------------------------------------- */

/* As ai_strbuf_add_clean(), but a \r can be seen: it can be all that changes. */
static void add_shown(AiStrBuf *out, const char *s, size_t len)
{
    for (size_t i = 0; i < len;) {
        const char *cr = memchr(s + i, '\r', len - i);
        size_t n = cr ? (size_t)(cr - s) - i : len - i;
        ai_strbuf_add_clean(out, s + i, n);
        ai_strbuf_puts(out, cr ? "␍" : "");
        i += n + (cr != NULL);
    }
}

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
    AiStrBuf text = { 0 }, shown = { 0 }; /* both freed below */
    ai->hunks = 0;
    for (size_t i = 0; i < ai->overlay.n; i++) {
        const AiStaged *s = &ai->overlay.files[i];
        AiHunks hs;
        if (ai_diff_hunks(&s->base, &s->staged, &hs) < 0) {
            text.oom = 1;
            break;
        }
        ai_diff_text(s->path, s->is_new, &s->base, &s->staged, &hs, &text);
        ai->hunks += hs.n;
        ai_hunks_free(&hs);
    }
    if (!ai->overlay.n)
        ai_strbuf_puts(&text, "No edits are waiting for your review.");
    else if (text.len)
        text.len--; /* a Buffer has no \n after its last line */
    add_shown(&shown, ai_strbuf_str(&text), text.len);
    Pos cur = ai->diff->cur;
    ai_ui_set_text(ed, ai->diff, ai_strbuf_str(&shown), shown.len);
    set_cursor(ed, ai->hunks ? cur : (Pos){ 0, 0 }); /* it does not follow the end */
    if (text.oom || shown.oom)
        editor_error(ed, "Out of memory: %s is incomplete", ai->diff->path);
    ai_strbuf_free(&text);
    ai_strbuf_free(&shown);
}

void ai_review_edited(SoapEditor *ed)
{
    ed->ai->staged = 1;
    ai_review_refresh(ed);
}

void ai_review_discard(SoapEditor *ed)
{
    ai_overlay_free(&ed->ai->overlay);
    ai_review_refresh(ed);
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
    AiStaged *file;
    AiHunks all;   /* of the file; free it */
    size_t i;      /* which of them */
    size_t before; /* hunks in the files above */
    size_t line;   /* in the live file, from 0 */
} Target;

/* 1, or 0 + message. */
static int find_target(SoapEditor *ed, Target *t)
{
    size_t len, row = ed->ai->diff->cur.row;
    char *s = shown_text(ed, &len), *path = NULL; /* both freed below */
    AiDiffPart p, q;
    *t = (Target){ 0 };
    int found = s && ai_diff_at(s, len, row, &p);
    if (found && (path = strndup(p.path, p.path_len)) != NULL)
        t->file = ai_overlay_find(&ed->ai->overlay, path);
    if (t->file && ai_diff_hunks(&t->file->base, &t->file->staged, &t->all) == 0) {
        while (t->i < t->all.n && memcmp(&t->all.h[t->i], &p.h, sizeof p.h) != 0)
            t->i++;
        t->line = ai_diff_old_line(&p, row);
    }
    if (found && t->i < t->all.n) {
        AiDiffReader r = { .s = s, .len = len };
        while (ai_diff_next(&r, &q) == 1 && q.row < p.row)
            t->before++;
        t->before -= t->i;
    } else if (s) {
        editor_msg(ed, "There is no edit on this line");
    }
    found = found && t->i < t->all.n;
    free(s);
    free(path);
    if (!found)
        ai_hunks_free(&t->all);
    return found;
}

/* The overlay has changed: draw it, and go to what is now in hunk i's place. */
static void settle(SoapEditor *ed, AiStaged *s, size_t i)
{
    if (ai_overlay_settled(s))
        ai_overlay_drop(&ed->ai->overlay, s);
    ai_review_refresh(ed);
    go_to_hunk(ed, i);
}

static void accept(SoapEditor *ed, int whole_file)
{
    Target t;
    AiStrBuf why = { 0 }; /* freed below */
    if (!find_target(ed, &t))
        return;
    size_t n = whole_file ? t.all.n : 1, first = whole_file ? 0 : t.i;
    int rc = ai_accept(ed, t.file, t.all.h + first, n, &why);
    if (rc < 0) {
        editor_error(ed, "%s: %s  ·  nothing changed; x rejects the edit", t.file->path,
                     ai_strbuf_str(&why));
    } else {
        char what[SOAP_MSG_MAX];
        snprintf(what, sizeof what, "%.200s", t.file->path);
        settle(ed, t.file, t.before + first);
        editor_msg(ed, rc ? "Accepted into %s (not open)  ·  :e shows it, :wa saves it"
                          : "Accepted into %s  ·  u there undoes it, :w saves it", what);
    }
    ai_hunks_free(&t.all);
    ai_strbuf_free(&why);
}

static void accept_hunk(SoapEditor *ed) { accept(ed, 0); }
static void accept_file(SoapEditor *ed) { accept(ed, 1); }

/* Take the hunk out of what is staged. 0, or -1 + message. */
static int reject(SoapEditor *ed, const Target *t)
{
    AiStaged *s = t->file;
    AiStrBuf staged = { 0 }; /* s takes it; freed here if not */
    AiHunk back = ai_hunk_reversed(t->all.h[t->i]);
    ai_diff_apply(&s->staged, &s->base, &back, 1, &staged);
    ai_text_normalize(&staged);
    if (staged.oom) {
        ai_strbuf_free(&staged);
        editor_error(ed, "Out of memory");
        return -1;
    }
    ai_strbuf_free(&s->staged);
    s->staged = staged;
    settle(ed, s, t->before + t->i);
    return 0;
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
    ai_strbuf_printf(&note, "%s:%zu rejected: ", t.file->path, t.line + 1);
    if (reject(ed, &t) == 0) {
        if (note.oom || ai_ui_add_to_prompt(ed, note.s, note.len) < 0)
            editor_error(ed, "Out of memory");
        else if (ai_ui_open(ed) == 0)
            act_append_end(ed); /* type the reason there */
    }
    ai_strbuf_free(&note);
    ai_hunks_free(&t.all);
}

/* gf, Enter: the live file takes the diff's place. Its lines are the old side
 * of the diff, however many hunks above are still waiting. */
static void go_to_file(SoapEditor *ed)
{
    Target t;
    AiStrBuf full = { 0 }; /* freed below */
    if (!find_target(ed, &t))
        return;
    const char *root = ed->ai->root;
    ai_strbuf_printf(&full, "%s/%s", strcmp(root, "/") == 0 ? "" : root, t.file->path);
    if (t.file->is_new) {
        editor_msg(ed, "%s is new: it is there once you accept it (a)", t.file->path);
    } else if (!full.oom && editor_open(ed, full.s, 0) == 0) {
        Buffer *b = editor_buf(ed);
        b->cur = (Pos){ t.line, 0 };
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
    if (ai_ui_show(ed, ai->diff) < 0)
        return -1;
    editor_set_mode(ed, MODE_NORMAL);
    if (ai->hunks)
        editor_msg(ed, "%zu to review  ·  a accept  x reject  r reject + say why  A whole file  "
                       "]c next", ai->hunks);
    else
        editor_msg(ed, "No edits are waiting for your review  ·  q closes");
    return 0;
}

/* Every file whose live text is still what the AI read. */
int ai_review_apply(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiStrBuf why = { 0 }, first = { 0 }; /* both freed below */
    size_t done = 0, files = 0, left = 0;
    if (!ai->overlay.n) {
        editor_error(ed, "No edits are waiting for your review");
        return -1;
    }
    for (size_t i = 0; i < ai->overlay.n;) {
        AiStaged *s = &ai->overlay.files[i];
        AiHunks hs;
        ai_strbuf_clear(&why);
        if (ai_diff_hunks(&s->base, &s->staged, &hs) < 0)
            ai_strbuf_puts(&why, "out of memory");
        else if (ai_accept(ed, s, hs.h, hs.n, &why) >= 0)
            done += hs.n, files++;
        if (why.len && !left++)
            ai_strbuf_printf(&first, "%s: %s", s->path, why.s);
        ai_hunks_free(&hs);
        if (!why.len && ai_overlay_settled(s))
            ai_overlay_drop(&ai->overlay, s);
        else
            i++;
    }
    ai_review_refresh(ed);
    if (left)
        editor_error(ed, "Accepted %zu hunk%s; %zu file%s left out  ·  %s", done,
                     done == 1 ? "" : "s", left, left == 1 ? "" : "s", ai_strbuf_str(&first));
    else
        editor_msg(ed, "Accepted %zu hunk%s in %zu file%s  ·  :wa saves them, u undoes them",
                   done, done == 1 ? "" : "s", files, files == 1 ? "" : "s");
    ai_strbuf_free(&why);
    ai_strbuf_free(&first);
    return left ? -1 : 0;
}
