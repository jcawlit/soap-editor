/* ai_work.c — the place where the AI works, as far as the editor has to do
 * with it: opening it, landing, dropping, resuming. ai_worktree.h does the
 * work; ai_review.c is for single hunks. See ai.h. */
#include <stdio.h>
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"
#include "editor_refresh.h"

#define CONFIRM_MS 5000 /* a second :ai drop within this time means it */

static const char *plural(size_t n) { return n == 1 ? "" : "s"; }

/* ---- opening ------------------------------------------------------------------------- */

/* Files with unsaved edits: "a.c, b.c". */
static void list_unsaved(const SoapEditor *ed, AiStrBuf *out)
{
    const Buffer *b;
    for (size_t it = 0; (b = layout_next_buffer(&ed->layout, &it)) != NULL;) {
        const char *rel = b->kind == BUF_FILE && b->path && buffer_unsaved(b)
                              ? ai_policy_inside(ed->ai->root, b->path) : NULL;
        if (!rel || strstr(ai_strbuf_str(out), rel))
            continue; /* (it can be in two windows) */
        ai_strbuf_puts(out, out->len ? ", " : "");
        ai_strbuf_add_line(out, rel, strlen(rel), 120);
    }
}

/* Tell the user, and the model with its next result. */
static void announce(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    const AiWorktree *w = &ai->work;
    AiStrBuf unsaved = { 0 }; /* freed below */
    ai_strbuf_clear(&ai->work_note);
    ai_strbuf_clear(&ai->work_told);
    if (w->kind == AI_WT_SNAPSHOT) {
        ai_strbuf_puts(&ai->work_note, "[soap: there is no git here, so your edits change the "
                                       "user's files directly]\n");
        ai_strbuf_puts(&ai->work_told, "There is no git repository with a commit here: the AI "
                       "changes your files directly. :ai diff shows the changes, gax takes them "
                       "back");
        return;
    }
    list_unsaved(ed, &unsaved);
    ai_strbuf_printf(&ai->work_told, "The AI works in a copy of your project: your files stay as "
                     "they are until you accept its edits%s%s%s%s",
                     w->missing.len ? ". Not in it, as git does not know them: " : "",
                     ai_strbuf_str(&w->missing), unsaved.len ? ". Without your unsaved edits in: " : "",
                     ai_strbuf_str(&unsaved));
    if (w->missing.len || unsaved.len)
        ai_strbuf_printf(&ai->work_note, "[soap: your copy of the project was made just now.%s%s%s%s]\n",
                         w->missing.len ? " Not in it, as git does not know them: " : "",
                         ai_strbuf_str(&w->missing),
                         unsaved.len ? " Without the user's unsaved edits in: " : "",
                         ai_strbuf_str(&unsaved));
    ai_strbuf_free(&unsaved);
}

int ai_work_begin(SoapEditor *ed, AiStrBuf *why)
{
    AiSession *ai = ed->ai;
    if (ai->work.kind != AI_WT_NONE)
        return 0;
    size_t asked = ai_chat_last_user(&ai->chat);
    const char *title = asked < ai->chat.n ? ai_strbuf_str(&ai->chat.blocks[asked].text) : "";
    if (ai_worktree_open(&ai->work, ai->root, title, ai->conf.links, ai->conf.nlinks, why) < 0)
        return -1;
    announce(ed);
    return 0;
}

void ai_work_tell(SoapEditor *ed)
{
    AiStrBuf *told = &ed->ai->work_told;
    if (told->len)
        ai_add_note(ed, AI_NOTE, told->s);
    ai_strbuf_clear(told);
}

/* Does the disk say that nothing in the worktree could be lost? What the diff
 * showed last can be older than what a command did. */
static int is_unchanged(AiWorktree *w)
{
    AiChanges cs;
    AiStrBuf why = { 0 }; /* freed below */
    int none = w->kind == AI_WT_GIT && ai_changes_read(w, &cs, &why) == 0 && !cs.n;
    if (w->kind == AI_WT_GIT)
        ai_changes_free(&cs);
    ai_strbuf_free(&why);
    return none;
}

void ai_work_end(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (is_unchanged(&ai->work))
        ai_worktree_drop(&ai->work, NULL); /* what cannot be removed is found later */
    ai_worktree_free(&ai->work);
    ai_changes_free(&ai->changes);
    ai_strbuf_free(&ai->work_note);
    ai_strbuf_free(&ai->work_told);
}

void ai_work_renew(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (is_unchanged(&ai->work))
        ai_work_end(ed);
}

/* ---- landing ------------------------------------------------------------------------------ */

/* Nothing may change under a command or a tool. 1 + message. */
static int busy(SoapEditor *ed)
{
    if (ed->ai->state == AI_IDLE)
        return 0;
    editor_error(ed, "The AI is still at work (Ctrl+c stops it)");
    return 1;
}

int ai_work_unsaved(SoapEditor *ed, const char *path)
{
    const AiWorktree *w = &ed->ai->work;
    AiStrBuf full = { 0 }; /* freed below */
    ai_strbuf_printf(&full, "%s/%s", strcmp(w->top, "/") == 0 ? "" : w->top, path);
    const Buffer *b = full.oom ? NULL : layout_find_buffer(&ed->layout, full.s);
    int unsaved = b && b->kind == BUF_FILE && b->dirty;
    if (unsaved)
        editor_error(ed, "%s has unsaved edits: :w them first  ·  nothing changed", path);
    ai_strbuf_free(&full);
    return unsaved;
}

int ai_land(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (busy(ed))
        return -1;
    ai_review_refresh(ed); /* as it is now */
    size_t files = ai->changes.n;
    if (!files) {
        editor_error(ed, "No edits are waiting for your review");
        return -1;
    }
    int git = ai->work.kind == AI_WT_GIT;
    for (size_t i = 0; git && i < files; i++)
        if (ai_work_unsaved(ed, ai->changes.c[i].path))
            return -1;
    AiStrBuf names = { 0 }, why = { 0 }; /* both freed below */
    int rc = ai_land_all(&ai->work, &names, &why);
    if (rc == 0 && git)
        ai_worktree_drop(&ai->work, NULL); /* the next edit starts from what is there now */
    editor_refresh_soon(ed);
    ai_review_refresh(ed);
    if (rc < 0)
        editor_error(ed, "Nothing was landed: %s", ai_strbuf_str(&why));
    else if (rc)
        editor_error(ed, "Landed with conflicts: resolve <<<<<<< in %s  ·  the AI's copy is kept, "
                         ":ai drop removes it", ai_strbuf_str(&names));
    else
        editor_msg(ed, git ? "Landed %zu file%s: they are changed on disk, not staged"
                           : "Kept the edits in %zu file%s", files, plural(files));
    ai_strbuf_free(&names);
    ai_strbuf_free(&why);
    return rc ? -1 : 0;
}

/* ---- dropping -------------------------------------------------------------------------------- */

static int drop_now(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiStrBuf names = { 0 }, why = { 0 }; /* both freed below */
    int git = ai->work.kind == AI_WT_GIT;
    int rc = git ? ai_worktree_drop(&ai->work, &why) : ai_snapshot_revert(&ai->work, &names, &why);
    if (!git)
        editor_refresh_soon(ed);
    ai_review_refresh(ed);
    if (rc < 0)
        editor_error(ed, "%s", ai_strbuf_str(&why));
    else if (names.len)
        editor_error(ed, "Not taken back, as they were changed since: %s  ·  x in :ai diff takes "
                         "back one hunk", names.s);
    else
        editor_msg(ed, git ? "Dropped the AI's copy and its edits  ·  your files are as they were"
                           : "Your files are as they were before the AI's edits");
    rc = rc < 0 || names.len ? -1 : 0;
    ai_strbuf_free(&names);
    ai_strbuf_free(&why);
    return rc;
}

int ai_drop(SoapEditor *ed, int force)
{
    AiSession *ai = ed->ai;
    if (busy(ed))
        return -1;
    ai_review_refresh(ed);
    if (ai->work.kind == AI_WT_NONE || (ai->work.kind == AI_WT_SNAPSHOT && !ai->changes.n)) {
        editor_msg(ed, "There are no edits of the AI to drop");
        return 0;
    }
    if (ai->changes.n && !force && now_ms() > ai->drop_until) {
        ai->drop_until = now_ms() + CONFIRM_MS;
        editor_msg(ed, "This drops %zu edit%s in %zu file%s for good: once more to do it",
                   ai->hunks, plural(ai->hunks), ai->changes.n, plural(ai->changes.n));
        return 0;
    }
    ai->drop_until = 0;
    return drop_now(ed);
}

/* ---- what earlier sessions left ------------------------------------------------------------------ */

void ai_work_find_saved(SoapEditor *ed)
{
    AiSaved s; /* freed below */
    ai_saved_find(ed->ai->root, &ed->ai->work, &s);
    ed->ai->saved = s.n;
    ai_saved_free(&s);
}

int ai_resume(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiSaved s; /* freed below */
    AiStrBuf why = { 0 }; /* freed below */
    if (busy(ed))
        return -1;
    ai_review_refresh(ed);
    if (ai->changes.n) {
        editor_error(ed, "First land (:ai land) or drop (:ai drop) the edits that are here");
        return -1;
    }
    ai_saved_find(ai->root, &ai->work, &s);
    if (!s.n) {
        editor_msg(ed, "No earlier session has left edits in this repository");
        ai->saved = 0;
        return 0;
    }
    ai_work_end(ed);
    int rc = ai_saved_resume(&ai->work, ai->root, s.manifests[s.n - 1], &why); /* the newest */
    ai_saved_free(&s);
    ai_work_find_saved(ed);
    if (rc < 0) {
        editor_error(ed, "Cannot resume: %s", ai_strbuf_str(&why));
    } else {
        ai_review_refresh(ed);
        rc = ai_review_show(ed);
        editor_msg(ed, "%zu edit%s from \"%s\"  ·  a accept  x reject  gal land all  gax drop",
                   ai->hunks, plural(ai->hunks), ai_strbuf_str(&ai->work.title));
    }
    ai_strbuf_free(&why);
    return rc;
}

/* Remove one. 1 if it has edits and was kept, -1 if it cannot be removed. */
static int clean(SoapEditor *ed, const char *manifest, int force)
{
    AiWorktree w;
    AiChanges cs = { 0 };
    AiStrBuf why = { 0 }; /* freed below */
    int rc = ai_saved_resume(&w, ed->ai->root, manifest, &why);
    int readable = rc == 0 && ai_changes_read(&w, &cs, &why) == 0;
    if (rc == 0 && (force || (readable && !cs.n)))
        rc = ai_worktree_drop(&w, &why);
    else if (rc == 0)
        rc = 1;
    ai_changes_free(&cs);
    ai_worktree_free(&w);
    ai_strbuf_free(&why);
    return rc;
}

int ai_cleanup(SoapEditor *ed, int force)
{
    AiSaved s; /* freed below */
    size_t gone = 0, kept = 0, bad = 0;
    ai_saved_find(ed->ai->root, &ed->ai->work, &s);
    for (size_t i = 0; i < s.n; i++) {
        int rc = clean(ed, s.manifests[i], force);
        gone += rc == 0;
        kept += rc == 1;
        bad += rc < 0;
    }
    ai_saved_free(&s);
    ai_work_find_saved(ed);
    if (kept)
        editor_error(ed, "Removed %zu; %zu still ha%s edits: :ai resume shows them, :ai! cleanup "
                         "deletes them", gone, kept, kept == 1 ? "s" : "ve");
    else if (bad)
        editor_error(ed, "Removed %zu; %zu cannot be removed", gone, bad);
    else
        editor_msg(ed, "Removed %zu saved worktree%s", gone, plural(gone));
    return kept || bad ? -1 : 0;
}
