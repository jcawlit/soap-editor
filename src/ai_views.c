/* ai_views.c — the windows in AI mode's right column that are its own: the
 * Plan, the context drawer, the log; and the keys that mean something else
 * in them. See ai_ui.h. */
#include <stdint.h>
#include <string.h>

#include "actions.h"
#include "ai.h"
#include "ai_ui.h"
#include "editor.h"

/* ---- the Plan ----------------------------------------------------------------------------- */

/* Is the user in the middle of something in the Plan? */
static int busy_in_plan(const SoapEditor *ed)
{
    return layout_buf(&ed->layout) == ed->ai->plan &&
           ((ed->mode != MODE_NORMAL && ed->mode != MODE_TREE) || ed->op || ed->await ||
            ed->npending);
}

int ai_ui_plan(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (busy_in_plan(ed))
        return 0;
    if (ai_ui_replace(ed, ai->plan, ai_strbuf_str(&ai->plan_due), ai->plan_due.len) == 0)
        ai->plan_edits = ai->plan->edits;
    ai_strbuf_clear(&ai->plan_due);
    return 1;
}

int ai_show_plan(SoapEditor *ed)
{
    ed->ai->mode = AI_PLAN;
    if (ai_ui_show(ed, ed->ai->plan) < 0)
        return -1;
    editor_set_mode(ed, MODE_NORMAL);
    editor_msg(ed, "PLAN: the AI only reads, the plan is yours to edit  ·  gam: STAGE");
    return 0;
}

int ai_show_stage(SoapEditor *ed)
{
    ed->ai->mode = AI_STAGE;
    if (ai_review_show(ed) < 0)
        return -1;
    if (!ed->ai->hunks)
        editor_msg(ed, "STAGE: the AI can propose edits, you review them here  ·  q closes");
    return 0;
}

/* ---- the log --------------------------------------------------------------------------------- */

int ai_show_log(SoapEditor *ed)
{
    if (ai_ui_show(ed, ed->ai->log) < 0)
        return -1;
    editor_set_mode(ed, MODE_NORMAL);
    editor_msg(ed, "Every tool call with its full output  ·  q closes");
    return 0;
}

/* ---- the drawer --------------------------------------------------------------------------------- */

void ai_ui_drawer_refresh(SoapEditor *ed)
{
    AiStrBuf text = { 0 }; /* freed below */
    ai_context_drawer(&ed->ai->pins, &text);
    ai_ui_set_text(ed, ed->ai->drawer, ai_strbuf_str(&text), text.len);
    ai_strbuf_free(&text);
}

static void drop_under(AiSession *ai)
{
    if (ai->under && --ai->under->refs <= 0)
        buffer_free(ai->under);
    ai->under = NULL;
}

static int open_drawer(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    Layout *L = &ed->layout;
    ai_ui_drawer_refresh(ed);
    if (ai_ui_open(ed) < 0 || ai_ui_tool_window(ed) < 0)
        return -1;
    drop_under(ai);
    ai->under = layout_buf(L);
    if (ai->under)
        ai->under->refs++; /* ours: showing the drawer gives the window's back */
    layout_show_buffer(L, ai->drawer);
    ai->drawer->cur = (Pos){ ai->pins.n ? 2 : 0, 0 };
    editor_set_mode(ed, MODE_NORMAL);
    return 0;
}

/* The drawer has the focus: what was there before comes back. */
static void close_drawer(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (!ai->under) {
        editor_close_view(ed, 1);
        return;
    }
    layout_show_buffer(&ed->layout, ai->under);
    drop_under(ai);
}

int ai_toggle_drawer(SoapEditor *ed)
{
    const Workspace *w = layout_ws(&ed->layout);
    for (size_t i = 0; i < w->npanes; i++) {
        if (w->panes[i].view.buf != ed->ai->drawer)
            continue;
        layout_focus_pane(&ed->layout, i);
        close_drawer(ed);
        return 0;
    }
    return open_drawer(ed);
}

static void drop_pin(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    size_t i = ai_context_at(&ai->pins, ai->drawer->cur.row);
    if (i == ai->pins.n) {
        editor_msg(ed, "No pinned item on this line");
        return;
    }
    if (ai->pins.pins[i].sent)
        ai_pins_withdraw(ai);
    ai_context_drop(&ai->pins, i);
    ai_ui_drawer_refresh(ed);
    editor_msg(ed, "Dropped: it is no longer sent");
}

static void second_key(SoapEditor *ed, int key)
{
    if (key == ed->await_key)
        drop_pin(ed); /* dd */
}

/* ---- keys ---------------------------------------------------------------------------------------- */

int ai_view_action(SoapEditor *ed, void (*fn)(SoapEditor *))
{
    const AiSession *ai = ed->ai;
    const Buffer *b = layout_buf(&ed->layout);
    if (!ai || !b || ed->mode != MODE_NORMAL)
        return 0;
    if (b == ai->plan && fn == act_close_tool) {
        editor_close_view(ed, 1); /* the session keeps the text */
        return 1;
    }
    if (b == ai->diff)
        return ai_review_action(ed, fn);
    if (b != ai->drawer)
        return 0;
    if (fn == act_close_tool) {
        close_drawer(ed);
    } else if (fn == act_delete_line) {
        drop_pin(ed);
    } else if (fn == act_op_delete) {
        ed->await = second_key;
        ed->await_key = ed->pending[0];
    } else {
        return 0;
    }
    return 1;
}

static int no_session(SoapEditor *ed)
{
    if (!ed->ai)
        editor_error(ed, ":ai opens AI mode");
    return !ed->ai;
}

void act_ai_mode(SoapEditor *ed)
{
    if (no_session(ed))
        return;
    if (ed->ai->mode == AI_PLAN)
        ai_show_stage(ed);
    else
        ai_show_plan(ed);
}

void act_ai_context(SoapEditor *ed)
{
    if (!no_session(ed))
        ai_toggle_drawer(ed);
}

void act_ai_fold(SoapEditor *ed)
{
    const Buffer *b = layout_buf(&ed->layout);
    size_t first = 0;
    if (!ed->ai || !b || b != ed->ai->transcript) {
        editor_msg(ed, "za opens and closes a tool call or a thought in the AI Transcript");
        return;
    }
    AiChat *c = &ed->ai->chat;
    size_t i = ai_chat_call_at(c, b->cur.row, &first);
    if (i == c->n || !c->blocks[i].done) {
        editor_msg(ed, i == c->n ? "No tool call on this line" : "It has no result yet");
        return;
    }
    c->blocks[i].folded = !c->blocks[i].folded;
    ed->ai->transcript->cur = (Pos){ first, 0 };
    ai_ui_update(ed, i);
    ed->ai->transcript->cur = (Pos){ first, 0 }; /* also if it was following the end */
}
