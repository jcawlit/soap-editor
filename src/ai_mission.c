/* ai_mission.c — the Mission Brief in the editor: its window, *ai:brief*,
 * which the user edits as any text and update_brief rewrites. ai->brief is
 * what counts; the window's text is read into it before it is used. See
 * ai_ui.h and ai_brief.h. */
#include <stdlib.h>
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"

/* The window's text: malloc'd, or NULL. */
static char *window_text(const Buffer *b, size_t *len)
{
    return buffer_get_range(b, (Pos){ 0, 0 },
                            (Pos){ b->nlines - 1, b->lines[b->nlines - 1].len }, len);
}

int ai_brief_sync(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    const Buffer *b = ai->brief_buf;
    if (ai->agent_no) /* an agent of several: the Brief's window is the lead's */
        return 0;
    if (b->edits == ai->brief_edits || ai->brief_due)
        return 0; /* unchanged, or the model's text is still to go in */
    size_t len;
    char *text = window_text(b, &len); /* freed below */
    AiBrief fresh;
    AiBriefError err = { 0, "out of memory" };
    int rc = text ? ai_brief_parse(&fresh, text, len, &err) : -1;
    free(text);
    if (rc < 0) {
        if (err.line)
            editor_error(ed, "The Brief, line %d: %s  ·  the last good one counts", err.line,
                         err.msg);
        else
            editor_error(ed, "The Brief: %s  ·  the last good one counts", err.msg);
        return -1;
    }
    ai_brief_free(&ai->brief);
    ai->brief = fresh;
    ai->brief_edits = b->edits;
    return 0;
}

/* ai->brief as the window's lines: without the last line break. */
static void brief_lines(const AiSession *ai, AiStrBuf *text)
{
    ai_brief_text(&ai->brief, text);
    if (text->len && text->s[text->len - 1] == '\n')
        text->s[--text->len] = '\0';
}

/* Is the user in the middle of something in the Brief? */
static int busy_in_brief(const SoapEditor *ed)
{
    return layout_buf(&ed->layout) == ed->ai->brief_buf &&
           ((ed->mode != MODE_NORMAL && ed->mode != MODE_TREE) || ed->op || ed->await ||
            ed->npending);
}

int ai_ui_brief(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (busy_in_brief(ed) || ai->agent_no)
        return 0;
    AiStrBuf text = { 0 }; /* freed below */
    brief_lines(ai, &text);
    if (!text.oom && ai_ui_replace(ed, ai->brief_buf, ai_strbuf_str(&text), text.len) == 0)
        ai->brief_edits = ai->brief_buf->edits;
    ai_strbuf_free(&text);
    ai->brief_due = 0;
    return 1;
}

void ai_brief_changed(SoapEditor *ed, int by_model)
{
    AiSession *ai = ed->ai;
    if (ai->agent_no)
        return; /* its own steps: the Mission shows them */
    if (by_model) { /* it need not be told what it wrote */
        AiStrBuf text = { 0 }; /* freed below */
        brief_lines(ai, &text);
        ai->brief_sent = text.oom ? 0 : ai_hash(AI_HASH_START, text.s, text.len);
        ai_strbuf_free(&text);
    }
    ai->brief_due = 1;
    ai_ui_brief(ed);
}

void ai_put_brief(SoapEditor *ed, AiStrBuf *out)
{
    AiSession *ai = ed->ai;
    const Buffer *b = ai->brief_buf;
    size_t len;
    if (ai->agent_no || ai->brief_due || (b->nlines == 1 && !b->lines[0].len))
        return;
    char *s = window_text(b, &len); /* freed below */
    unsigned long long h = s ? ai_hash(AI_HASH_START, s, len) : 0;
    if (s && h != ai->brief_sent)
        ai_context_put(out, "The Mission Brief, as the user sees it", s, len);
    ai->brief_sent = h;
    out->oom |= !s;
    free(s);
}

/* ---- showing it ------------------------------------------------------------------------ */

int ai_show_brief(SoapEditor *ed)
{
    if (ai_ui_show(ed, ed->ai->brief_buf) < 0)
        return -1;
    editor_set_mode(ed, MODE_NORMAL);
    editor_msg(ed, "The Mission Brief: edit it as you like  ·  q closes");
    return 0;
}

int ai_show_scope(SoapEditor *ed)
{
    ed->ai->mode = AI_SCOPE;
    if (ai_ui_show(ed, ed->ai->brief_buf) < 0)
        return -1;
    editor_set_mode(ed, MODE_NORMAL);
    editor_msg(ed, "SCOPE: the AI reads and writes the Brief, which is yours to edit  ·  gam: RUN");
    return 0;
}

int ai_show_run(SoapEditor *ed)
{
    ed->ai->mode = AI_RUN;
    if (ai_review_show(ed) < 0)
        return -1;
    if (!ed->ai->hunks)
        editor_msg(ed, "RUN: the AI edits its copy within the Brief's scope, you review it "
                       "here  ·  q closes");
    return 0;
}
