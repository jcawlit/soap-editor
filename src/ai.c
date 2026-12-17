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
    ai->mode = AI_SCOPE; /* questions are answered, changes become a Brief */
    ai_brief_init(&ai->brief);
    if (ai_ui_make_buffers(ai) == 0) {
        ai_review_refresh(ed);
        ai_work_find_saved(ed);
        ai->brief_edits = ai->brief_buf->edits;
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
    ai_brief_free(&ai->brief);
    ai_chat_free(&ai->chat);
    ai_context_free(&ai->pins);
    ai_work_end(ed);
    ai_strbuf_free(&ai->error);
    ai_strbuf_free(&ai->allowed);
    ai_strbuf_free(&ai->steer);
    ai_strbuf_free(&ai->spot_path);
    ai_strbuf_free(&ai->spot_intent);
    ai_strbuf_free(&ai->trail);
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
    int stage = ai->mode == AI_RUN;
    if (ai->conf.tools) {
        ai_tools_json(tools, ai->conf.api, stage, ai_tools_exec(&ai->conf, &ai->brief, stage));
        ai_policy_commands(&ai->conf, !stage, commands);
        if (stage && ai->brief.run.len) {
            ai_strbuf_puts(commands, commands->len ? ", " : "");
            ai_brief_list(&ai->brief.run, commands);
        }
    }
    return (AiExtras){ .tools = tools->s, .stage = stage, .commands = commands->s };
}

/* What comes before the conversation in a request: if it is another than last
 * time, the server's cache is of no use. */
static unsigned long long prefix(const AiConfig *conf, const AiExtras *x)
{
    AiStrBuf s = { 0 }; /* freed below */
    ai_strbuf_printf(&s, "%d %s %s ", (int)conf->api, conf->base_url, conf->model);
    ai_strbuf_puts(&s, x->tools ? x->tools : "");
    ai_chat_system(x, &s);
    unsigned long long h = ai_hash(AI_HASH_START, ai_strbuf_str(&s), s.len);
    ai_strbuf_free(&s);
    return h;
}

/* Build the request for the conversation as it is. 0, or -1 + message. */
static int build(SoapEditor *ed, AiStrBuf *out)
{
    AiSession *ai = ed->ai;
    AiStrBuf tools = { 0 }, commands = { 0 }; /* both freed below */
    char err[200] = "Out of memory";
    ai_brief_sync(ed); /* the user may have edited it */
    if (ai_pick_model(ed) < 0)
        return -1;
    AiExtras x = extras(ai, &tools, &commands);
    ai_chat_prepare(&ai->chat, prefix(&ai->conf, &x));
    int rc = tools.oom || commands.oom ? -1
             : ai_request_build(&ai->mw, &ai->conf, &ai->chat, &x, out, err, sizeof err);
    if (rc < 0)
        editor_error(ed, "%s", err);
    ai_strbuf_free(&tools);
    ai_strbuf_free(&commands);
    return rc;
}

int ai_add_message(SoapEditor *ed, const char *text, size_t len)
{
    AiChat *c = &ed->ai->chat;
    if (ai_chat_add(c, AI_USER, text, len) < 0) {
        editor_error(ed, "Out of memory");
        return -1;
    }
    AiStrBuf *pinned = &ai_chat_last(c)->pinned;
    int rc = ai_context_text(ed, pinned);
    if (rc == 0 && pinned->oom) {
        editor_error(ed, "Out of memory");
        rc = -1;
    }
    if (rc < 0)
        ai_chat_truncate(c, c->n - 1);
    return rc;
}

/* What the model has, as far as a message that may not go out changes it. */
typedef struct {
    AiContext pins;
    unsigned long long brief;
    unsigned withdrawn;
} Sent;

/* The message did not go: it took nothing along. */
static void unsend(SoapEditor *ed, Sent *was)
{
    AiSession *ai = ed->ai;
    ai_unpin(ed, &was->pins);
    ai->brief_sent = was->brief;
    if (ai->withdrawn == was->withdrawn)
        return;
    ai_context_forget(&ai->pins); /* the earlier messages have lost theirs too */
    ai->brief_sent = 0;
}

int ai_next_request(SoapEditor *ed, AiStrBuf *out)
{
    AiSession *ai = ed->ai;
    AiChat *c = &ai->chat, was = *c; /* what build() decides: put back below */
    Sent sent = { .brief = ai->brief_sent, .withdrawn = ai->withdrawn }; /* put back too */
    size_t len;
    char *text = NULL;
    int rc = -1;
    if (ai_config_load(ed, ai->root, &ai->conf) == 0 && (text = draft(ed, &len)) != NULL &&
        ai_pin_mentions(ed, text, len, &sent.pins) == 0) {
        if (!len || ai_add_message(ed, text, len) == 0)
            rc = build(ed, out);
        ai_chat_truncate(c, was.n); /* only to see what it would look like */
        c->aged = was.aged;
        c->prefix = was.prefix;
        c->epoch = was.epoch + (ai->withdrawn != sent.withdrawn);
        unsend(ed, &sent);
    }
    free(text);
    return rc;
}

int ai_agent_step(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiStrBuf payload = { 0 }; /* the transport takes it; freed here if not */
    char err[200];
    if (ai_budget_spent(ed) || ai_steer_take(ed) < 0)
        return -1;
    int rc = build(ed, &payload);
    if (rc == 0 &&
        (rc = ai_transport_start(&ai->net, ai->curl, &ai->conf, &payload, err, sizeof err)) < 0)
        editor_error(ed, "%s", err);
    ai_strbuf_free(&payload);
    if (rc < 0)
        return -1;
    ai->state = AI_STREAMING;
    ai->steps++;
    ai->mission_steps += ai->launched;
    ai->failed = ai->cut = 0;
    ai->in = ai->cached = ai->out = 0;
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
    AiBlock *last = ai_chat_last(c); /* no answer yet: the pins as they are now */
    if (last && last->kind == AI_USER && ai_context_text(ed, &last->pinned) < 0)
        return -1;
    ed->ai->steps = 0;
    return ai_agent_step(ed);
}

/* Send `text` as a new message. 0, or -1 + message: nothing has changed. */
static int send_text(SoapEditor *ed, const char *text, size_t len)
{
    AiSession *ai = ed->ai;
    Sent sent = { .brief = ai->brief_sent, .withdrawn = ai->withdrawn }; /* freed or put back here */
    if (ai_pin_mentions(ed, text, len, &sent.pins) < 0)
        return -1;
    int added = ai_add_message(ed, text, len) == 0, rc = -1;
    if (added) {
        ai->chat.step++;
        ai->steps = 0;
        rc = ai_agent_step(ed);
    }
    if (rc < 0) { /* the Prompt still has it */
        ai_chat_truncate(&ai->chat, ai->chat.n - (size_t)added);
        unsend(ed, &sent);
        return -1;
    }
    ai_context_free(&sent.pins);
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

/* Sent while the AI works: it goes with the next request. */
static int queue(SoapEditor *ed)
{
    size_t len;
    char *text = draft(ed, &len); /* owned here */
    int rc = -1;
    if (text && !ai_slash(ed, text, len, &rc))
        rc = len ? ai_steer_queue(ed, text, len) : (busy(ed), -1);
    free(text);
    return rc;
}

int ai_send(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (!ai) {
        editor_error(ed, ":ai opens AI mode");
        return -1;
    }
    if (ai_steer_busy(ai->state))
        return queue(ed);
    if (busy(ed))
        return -1;
    AiConfig conf; /* read again, so that edits to ai.conf count at once */
    if (ai_config_load(ed, ai->root, &conf) < 0)
        return -1;
    ai->conf = conf;
    ai_work_renew(ed); /* the user may have changed files meanwhile */
    size_t len;
    char *text = draft(ed, &len); /* owned here */
    if (!text)
        return -1;
    int rc = -1, said = ai_slash(ed, text, len, &rc); /* then it said what it did */
    int go = !said && !len && !ai->failed && ai->mode == AI_SCOPE && ai_brief_ready(ai);
    if (go)
        rc = ai_go(ed); /* Enter on an empty Prompt */
    else if (!said && len)
        rc = send_text(ed, text, len);
    else if (!said && ai->failed)
        rc = retry(ed);
    else if (!said)
        editor_error(ed, "The Prompt is empty: write something first");
    free(text);
    if (rc == 0) {
        ai_ui_to_end(ed);
        if (!said && !go) /* else it said what it did */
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
    ai_steer_return(ed);
    if (ai->state != AI_STOPPING) {
        AiState was = ai->state;
        ai->state = was == AI_STREAMING || was == AI_RUNNING ? AI_STOPPING : AI_IDLE;
        if (was == AI_STREAMING)
            ai_proc_stop(&ai->net.proc, now_ms());
        else if (was == AI_RUNNING)
            ai_run_interrupt(ed);
        ai_chat_settle(&ai->chat, AI_INTERRUPTED_TEXT);
        ai_ui_rebuild(ed);
        ai_work_tell(ed);
        ai_add_note(ed, AI_INTERRUPTED, "");
        if (ai->state == AI_IDLE)
            ai_review_flush(ed);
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
        editor_error(ed, "%zu edit%s still to review (:ai diff, :ai land), or :ai! clear to "
                         "drop them too", ai->hunks, ai->hunks == 1 ? " is" : "s are");
        return -1;
    }
    ai_work_end(ed); /* (there are no edits) */
    ai_chat_free(&ai->chat);
    ai_context_forget(&ai->pins);
    ai->brief_sent = 0;
    ai->failed = 0;
    ai->launched = 0;
    ai_strbuf_free(&ai->steer);
    ai_strbuf_free(&ai->trail);
    ai->in = ai->cached = ai->out = ai->used = 0;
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
