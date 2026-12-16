/* ai.c — the AI session: sending, receiving, stopping. See ai.h. */
#include "ai.h"

#include <stdlib.h>
#include <string.h>

#include "ai_ui.h"
#include "editor.h"
#include "editor_refresh.h"

#define REAP_MS 20 /* how often to ask whether an ending curl is gone */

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
    if (ai_ui_make_buffers(ai) == 0)
        return 0;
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
    ai_chat_free(&ai->chat);
    ai_strbuf_free(&ai->error);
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

/* Build the request for the conversation as it is. 0, or -1 + message. */
static int build(SoapEditor *ed, AiStrBuf *out)
{
    char err[200] = "";
    if (ai_request_build(&ed->ai->mw, &ed->ai->conf, &ed->ai->chat, out, err, sizeof err) == 0)
        return 0;
    editor_error(ed, "%s", err);
    return -1;
}

int ai_next_request(SoapEditor *ed, AiStrBuf *out)
{
    AiSession *ai = ed->ai;
    size_t len, before = ai->chat.n;
    char *text = NULL;
    int rc = -1;
    if (ai_config_load(ed, ai->root, &ai->conf) == 0 && (text = draft(ed, &len)) != NULL) {
        if (len && ai_chat_add(&ai->chat, AI_USER, text, len) < 0)
            editor_error(ed, "Out of memory");
        else
            rc = build(ed, out);
        if (ai->chat.n > before) /* only to see what it would look like */
            ai_chat_truncate(&ai->chat, before);
    }
    free(text);
    return rc;
}

/* Start curl for the conversation as it is. 0, or -1 + message. */
static int start_turn(SoapEditor *ed)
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
    ai->failed = ai->cut = 0;
    ai_strbuf_clear(&ai->error);
    editor_msg(ed, "Sent  ·  Ctrl+c stops the answer");
    return 0;
}

/* Send the last message again: what came back for it does not count. */
static int retry(SoapEditor *ed)
{
    AiChat *c = &ed->ai->chat;
    ai_chat_truncate(c, ai_chat_last_user(c) + 1);
    ai_ui_rebuild(ed);
    return start_turn(ed);
}

int ai_send(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (!ai) {
        editor_error(ed, ":ai opens AI mode");
        return -1;
    }
    if (ai->state != AI_IDLE) {
        editor_error(ed, "The AI is still answering (Ctrl+c stops it)");
        return -1;
    }
    AiConfig conf; /* read again, so that edits to ai.conf count at once */
    if (ai_config_load(ed, ai->root, &conf) < 0)
        return -1;
    ai->conf = conf;
    size_t len;
    char *text = draft(ed, &len); /* owned here */
    if (!text)
        return -1;
    int rc = -1, empty = len == 0;
    if (empty && ai->failed)
        rc = retry(ed);
    else if (empty)
        editor_error(ed, "The Prompt is empty: write something first");
    else if (ai_chat_add(&ai->chat, AI_USER, text, len) < 0)
        editor_error(ed, "Out of memory");
    else if ((rc = start_turn(ed)) < 0)
        ai_chat_truncate(&ai->chat, ai->chat.n - 1); /* the Prompt still has it */
    free(text);
    if (rc == 0 && !empty) {
        ai_ui_add_block(ed);
        ai_ui_clear_prompt(ed);
    }
    if (rc == 0)
        ai_ui_to_end(ed);
    return rc;
}

/* ---- receiving -------------------------------------------------------------------------------- */

static void add_note(SoapEditor *ed, AiBlockKind kind, const char *text)
{
    if (ai_chat_add(&ed->ai->chat, kind, text, strlen(text)) == 0)
        ai_ui_add_block(ed);
}

/* The turn is lost; the first reason is the one that counts. */
static void set_error(AiSession *ai, const char *text, size_t len)
{
    if (!ai->error.len)
        ai_error_text(text, len, &ai->error);
}

static void take_text(SoapEditor *ed, const AiEvent *ev)
{
    AiSession *ai = ed->ai;
    AiStrBuf raw = { 0 }, clean = { 0 }; /* both freed below */
    static const char gave_up[] = "the filter for answers failed";
    if (ai_request_delta(&ai->mw, ev->text, ev->len, &raw) < 0) {
        set_error(ai, gave_up, strlen(gave_up));
        ai_proc_stop(&ai->net.proc, now_ms());
        ai_strbuf_clear(&raw);
    }
    ai_strbuf_add_clean(&clean, ai_strbuf_str(&raw), raw.len);
    const AiBlock *last = ai_chat_last(&ai->chat);
    int ok = !raw.oom && !clean.oom;
    if (ok && clean.len && (!last || last->kind != AI_ASSISTANT)) {
        ok = ai_chat_add(&ai->chat, AI_ASSISTANT, "", 0) == 0;
        if (ok) {
            AiStrBuf *who = &ai_chat_last(&ai->chat)->model;
            ai_strbuf_puts(who, ai_config_model_name(&ai->conf));
            ok = !who->oom;
            ai_ui_add_block(ed);
        }
    }
    if (ok && clean.len) {
        ai_strbuf_add(&ai_chat_last(&ai->chat)->text, clean.s, clean.len);
        ai_ui_append(ed, clean.s, clean.len);
        ok = !ai_chat_last(&ai->chat)->text.oom;
    }
    if (!ok)
        set_error(ai, "out of memory", strlen("out of memory"));
    ai_strbuf_free(&raw);
    ai_strbuf_free(&clean);
}

static void on_event(void *ctx, const AiEvent *ev)
{
    static const char filtered[] = "the provider's content filter ended the answer";
    SoapEditor *ed = ctx;
    AiSession *ai = ed->ai;
    switch (ev->type) {
    case AI_EV_TEXT:
        if (!ai->error.len)
            take_text(ed, ev);
        break;
    case AI_EV_FINISH:
        ai->cut = strcmp(ev->text, "length") == 0;
        if (strcmp(ev->text, "content_filter") == 0)
            set_error(ai, filtered, strlen(filtered));
        break;
    case AI_EV_USAGE:
        ai->used = ev->tokens_in + ev->tokens_out;
        ai->used_bytes = ai_chat_bytes(&ai->chat);
        break;
    case AI_EV_ERROR:
        set_error(ai, ev->text, ev->len);
        break;
    }
}

/* curl is gone: say how it went, where the user is looking. */
static void finish_turn(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    int stopped = ai->state == AI_STOPPING;
    if (!stopped && !ai->error.len)
        ai_transport_error(&ai->net, &ai->error);
    ai_transport_free(&ai->net);
    ai->state = AI_IDLE;
    if (stopped)
        return; /* ai_interrupt() said so already */
    ai->failed = ai->error.len > 0;
    if (ai->failed) {
        AiStrBuf note = { 0 }; /* freed below */
        ai_strbuf_printf(&note, "Error: %s", ai->error.s);
        add_note(ed, AI_NOTE, ai_strbuf_str(&note));
        editor_error(ed, "AI: %s  (send again with an empty Prompt)", ai->error.s);
        ai_strbuf_free(&note);
    } else if (ai->cut) {
        add_note(ed, AI_NOTE, "Cut off: the answer reached max_tokens (see ai.conf)");
    } else if (ai_chat_last(&ai->chat)->kind != AI_ASSISTANT) {
        add_note(ed, AI_NOTE, "The model answered with no text");
    }
    ai_ui_notify(ed, ai->failed);
}

/* ---- stopping ---------------------------------------------------------------------------------- */

int ai_interrupt(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (!ai || ai->state == AI_IDLE)
        return 0;
    if (ai->state == AI_STREAMING) {
        ai->state = AI_STOPPING;
        ai_proc_stop(&ai->net.proc, now_ms());
        add_note(ed, AI_INTERRUPTED, "");
    }
    if (ai_ui_on_screen(ed)) {
        ai_ui_focus_prompt(ed);
        editor_msg(ed, "Interrupted  ·  say how to go on, then send");
    } else {
        editor_msg(ed, "The AI was interrupted  ·  :ai goes there");
    }
    return 1;
}

int ai_clear(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (ai->state != AI_IDLE) {
        editor_error(ed, "The AI is still answering (Ctrl+c stops it)");
        return -1;
    }
    ai_chat_free(&ai->chat);
    ai->failed = 0;
    ai->used = 0;
    ai->used_bytes = 0;
    ai_ui_rebuild(ed);
    editor_msg(ed, "Conversation cleared");
    return 0;
}

long ai_tokens(const AiSession *ai)
{
    size_t bytes = ai_chat_bytes(&ai->chat); /* 4 bytes are about one token */
    return bytes < ai->used_bytes ? (long)(bytes / 4)
                                  : ai->used + (long)((bytes - ai->used_bytes) / 4);
}

/* ---- the event loop's side ------------------------------------------------------------------------ */

void ai_poll_fill(const SoapEditor *ed, struct pollfd fds[AI_POLL_FDS])
{
    const AiProc *p = ed->ai ? &ed->ai->net.proc : NULL;
    int on = p && p->pid;
    fds[0] = (struct pollfd){ .fd = on ? p->in : -1, .events = POLLOUT };
    fds[1] = (struct pollfd){ .fd = on ? p->out : -1, .events = POLLIN };
    fds[2] = (struct pollfd){ .fd = on ? p->err : -1, .events = POLLIN };
}

int ai_timeout(const SoapEditor *ed)
{
    const AiProc *p = ed->ai ? &ed->ai->net.proc : NULL;
    return p && p->pid && (p->kill_at || ai_proc_ended(p)) ? REAP_MS : -1;
}

int ai_pump(SoapEditor *ed, const struct pollfd fds[AI_POLL_FDS])
{
    AiSession *ai = ed->ai;
    if (!ai || !ai->net.proc.pid)
        return 0;
    int ready[AI_POLL_FDS];
    for (int i = 0; i < AI_POLL_FDS; i++)
        ready[i] = fds[i].revents != 0;
    if (!ai_transport_pump(&ai->net, ready, on_event, ed))
        return 0;
    ai->spin++;
    return ai_ui_on_screen(ed); /* elsewhere nothing of it shows */
}

int ai_tick(SoapEditor *ed, long long now)
{
    if (ai_timeout(ed) < 0 || !ai_proc_tick(&ed->ai->net.proc, now))
        return 0;
    finish_turn(ed);
    return 1;
}
