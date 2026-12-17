/* ai.c — the AI session: sending and stopping. What comes back is in
 * ai_agent.c, the event loop's side in ai_poll.c. See ai.h. */
#include "ai.h"

#include <stdlib.h>
#include <string.h>

#include "ai_ui.h"
#include "editor.h"
#include "editor_alert.h"
#include "editor_refresh.h" /* now_ms() */

/* ---- lifecycle ------------------------------------------------------------------------ */

int ai_session_start(SoapEditor *ed)
{
    if (ed->ai)
        return 0;
    AiConfig conf;
    char *root = layout_normalize_path(ed->tree.root.path);
    if (!root || ai_config_load(ed, root, &conf) < 0) {
        if (!root)
            editor_error(ed, "Out of memory");
        free(root);
        return -1;
    }
    AiSession *ai = calloc(1, sizeof *ai);
    ed->ai = ai;
    if (!ai) {
        free(root);
        editor_error(ed, "Out of memory");
        return -1;
    }
    ai->root = root;
    ai->conf = conf;
    ai->curl = "curl";
    ai->mode = AI_STAGE;
    if (ai_ui_make_buffers(ai) == 0) {
        ai_review_refresh(ed);
        ai->plan_edits = ai->plan->edits;
        return 0;
    }
    ai_free(ed);
    editor_error(ed, "Out of memory");
    return -1;
}

void ai_free(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (!ai)
        return;
    ai_transport_free(&ai->net);
    ai_run_free(&ai->run);
    ai_chat_free(&ai->chat);
    ai_context_free(&ai->pins);
    ai_overlay_free(&ai->overlay);
    ai_strbuf_free(&ai->error);
    ai_strbuf_free(&ai->plan_due);
    ai_strbuf_free(&ai->allowed);
    ai_strbuf_free(&ai->allowed_due);
    ai_ui_drop_buffers(ai);
    free(ai->root);
    free(ai);
    ed->ai = NULL;
}

/* ---- sending ------------------------------------------------------------------------------ */

/* The Prompt's text without blanks at its end: malloc'd, or NULL + message. */
static char *draft(SoapEditor *ed, size_t *len)
{
    const Buffer *b = ed->ai->prompt;
    Pos end = { b->nlines - 1, buffer_line(b, b->nlines - 1)->len };
    char *s = buffer_get_range(b, (Pos){ 0, 0 }, end, len);
    if (!s)
        editor_error(ed, "Out of memory");
    while (s && *len && strchr(" \t\n", s[*len - 1]))
        (*len)--;
    return s;
}

/* What the model can do now. The buffers hold the texts: free them. */
static AiExtras extras(const AiSession *ai, AiStrBuf *tools, AiStrBuf *commands)
{
    int stage = ai->mode == AI_STAGE;
    if (ai->conf.tools) {
        ai_tools_json(tools, stage, ai_tools_exec(&ai->conf, stage));
        ai_policy_commands(&ai->conf, !stage, commands);
    }
    return (AiExtras){ .tools = tools->s, .stage = stage, .commands = commands->s };
}

/* Build the request for the conversation as it is. 0, or -1 + message. */
static int build(SoapEditor *ed, AiStrBuf *out)
{
    AiSession *ai = ed->ai;
    AiStrBuf tools = { 0 }, context = { 0 }, commands = { 0 }; /* all freed below */
    char err[200] = "Out of memory";
    int rc = ai_context_text(ed, &context);
    if (rc == 0) {
        AiExtras x = extras(ai, &tools, &commands);
        x.context = context.s;
        rc = tools.oom || commands.oom || context.oom ? -1
             : ai_request_build(&ai->mw, &ai->conf, &ai->chat, &x, out, err, sizeof err);
        if (rc < 0)
            editor_error(ed, "%s", err);
    }
    ai_strbuf_free(&tools);
    ai_strbuf_free(&commands);
    ai_strbuf_free(&context);
    return rc;
}

int ai_next_request(SoapEditor *ed, AiStrBuf *out)
{
    AiSession *ai = ed->ai;
    AiContext pins = { 0 }; /* as they are now: put back below */
    size_t len, before = ai->chat.n;
    char *text = NULL;
    int rc = -1;
    if (ai_config_load(ed, ai->root, &ai->conf) == 0 && (text = draft(ed, &len)) != NULL &&
        ai_pin_mentions(ed, text, len, &pins) == 0) {
        if (len && ai_chat_add(&ai->chat, AI_USER, text, len) < 0)
            editor_error(ed, "Out of memory");
        else
            rc = build(ed, out);
        if (ai->chat.n > before) /* only to see what it would look like */
            ai_chat_truncate(&ai->chat, before);
        ai_unpin(ed, &pins);
    }
    free(text);
    return rc;
}

int ai_agent_step(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiStrBuf payload = { 0 }; /* the transport takes it; freed here if not */
    char err[200];
    int rc = build(ed, &payload);
    if (rc == 0 &&
        (rc = ai_transport_start(&ai->net, ai->curl, &ai->conf, &payload, err, sizeof err)) < 0)
        editor_error(ed, "%s", err);
    ai_strbuf_free(&payload);
    if (rc < 0)
        return -1;
    ai->state = AI_STREAMING;
    ai->steps++;
    ai->failed = ai->cut = 0;
    ai_strbuf_clear(&ai->error);
    return 0;
}

/* Go on from where the turn failed: what came back of the step that did not
 * end does not count, the results of earlier ones do. */
static int retry(SoapEditor *ed)
{
    AiChat *c = &ed->ai->chat;
    size_t keep = ai_chat_step_start(c);
    while (keep && c->blocks[keep - 1].kind == AI_NOTE)
        keep--;
    ai_chat_truncate(c, keep);
    ai_ui_rebuild(ed);
    ed->ai->steps = 0;
    return ai_agent_step(ed);
}

/* Send `text` as a new message. 0, or -1 + message: nothing has changed. */
static int send_text(SoapEditor *ed, const char *text, size_t len)
{
    AiSession *ai = ed->ai;
    AiContext pins; /* as they were; freed or put back here */
    if (ai_pin_mentions(ed, text, len, &pins) < 0)
        return -1;
    int added = ai_chat_add(&ai->chat, AI_USER, text, len) == 0, rc = -1;
    if (added) {
        ai->chat.step++;
        ai->steps = 0;
        rc = ai_agent_step(ed);
    } else {
        editor_error(ed, "Out of memory");
    }
    if (rc < 0) { /* the Prompt still has it */
        ai_chat_truncate(&ai->chat, ai->chat.n - (size_t)added);
        ai_unpin(ed, &pins);
        return -1;
    }
    ai_context_free(&pins);
    ai_ui_drawer_refresh(ed); /* the sizes */
    ai_ui_add_block(ed);
    ai_ui_clear_prompt(ed);
    ai_tell_secrets(ed);
    return 0;
}

static int busy(SoapEditor *ed)
{
    switch (ed->ai->state) {
    case AI_IDLE:
        return 0;
    case AI_STOPPING:
        editor_error(ed, "Still stopping: try again in a moment");
        break;
    case AI_APPROVE:
        editor_error(ed, "The AI waits for an answer about a command (Ctrl+c stops it)");
        break;
    default:
        editor_error(ed, "The AI is still answering (Ctrl+c stops it)");
    }
    return 1;
}

int ai_send(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (!ai) {
        editor_error(ed, ":ai opens AI mode");
        return -1;
    }
    if (busy(ed))
        return -1;
    AiConfig conf; /* read again, so that edits to ai.conf count at once */
    if (ai_config_load(ed, ai->root, &conf) < 0)
        return -1;
    ai->conf = conf;
    size_t len;
    char *text = draft(ed, &len); /* owned here */
    if (!text)
        return -1;
    int rc = -1;
    if (len)
        rc = send_text(ed, text, len);
    else if (ai->failed)
        rc = retry(ed);
    else
        editor_error(ed, "The Prompt is empty: write something first");
    free(text);
    if (rc == 0) {
        ai_ui_to_end(ed);
        editor_msg(ed, "Sent  ·  Ctrl+c stops the answer");
    }
    return rc;
}

/* ---- stopping ---------------------------------------------------------------------------------- */

int ai_interrupt(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (!ai || ai->state == AI_IDLE)
        return 0;
    ai_approve_close(ed);
    ai_ui_mark(ed, ALERT_NONE); /* no question any more */
    if (ai->state != AI_STOPPING) {
        AiState was = ai->state;
        ai->state = was == AI_STREAMING || was == AI_RUNNING ? AI_STOPPING : AI_IDLE;
        if (was == AI_STREAMING)
            ai_proc_stop(&ai->net.proc, now_ms());
        else if (was == AI_RUNNING)
            ai_run_interrupt(ed);
        ai_chat_settle(&ai->chat, AI_INTERRUPTED_TEXT);
        ai_ui_rebuild(ed);
        ai_add_note(ed, AI_INTERRUPTED, "");
    }
    if (ai_ui_on_screen(ed)) {
        ai_ui_focus_prompt(ed);
        editor_msg(ed, "Interrupted  ·  i: say how to go on, then send  ·  nothing is forgotten");
    } else {
        editor_msg(ed, "The AI was interrupted  ·  :ai goes there");
    }
    return 1;
}

int ai_clear(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (busy(ed))
        return -1;
    if (ai->hunks) {
        editor_error(ed, "%zu edit%s still to review (:ai diff, :ai apply), or :ai! clear to "
                         "drop them too", ai->hunks, ai->hunks == 1 ? " is" : "s are");
        return -1;
    }
    ai_chat_free(&ai->chat);
    ai_strbuf_free(&ai->run.granted); /* a new session, as far as the user can tell */
    ai->failed = 0;
    ai->used = 0;
    ai->used_bytes = 0;
    ai_ui_rebuild(ed);
    editor_msg(ed, ai->pins.n ? "Conversation cleared  ·  the pinned items stay (gac)"
                              : "Conversation cleared");
    return 0;
}

size_t ai_sent_bytes(const AiSession *ai)
{
    AiStrBuf tools = { 0 }, commands = { 0 }, system = { 0 }; /* all freed below */
    AiExtras x = extras(ai, &tools, &commands);
    ai_chat_system(&x, &system);
    size_t n = system.len + tools.len + ai_chat_bytes(&ai->chat) + ai_context_bytes(&ai->pins);
    ai_strbuf_free(&tools);
    ai_strbuf_free(&commands);
    ai_strbuf_free(&system);
    return n;
}

long ai_tokens(const AiSession *ai)
{
    size_t bytes = ai_sent_bytes(ai); /* 4 bytes are about one token */
    return bytes < ai->used_bytes ? (long)(bytes / 4)
                                  : ai->used + (long)((bytes - ai->used_bytes) / 4);
}
