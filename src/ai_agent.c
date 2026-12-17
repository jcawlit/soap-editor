/* ai_agent.c — the model's side of a turn: its text and tool calls as they
 * arrive, running the calls, and asking again with their results until it
 * answers without any. See ai.h. */
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"
#include "editor_refresh.h"

void ai_add_note(SoapEditor *ed, AiBlockKind kind, const char *text)
{
    if (ai_chat_add(&ed->ai->chat, kind, text, strlen(text)) == 0)
        ai_ui_add_block(ed);
}

/* ---- receiving -------------------------------------------------------------------------------- */

/* The turn is lost; the first reason is the one that counts. */
static void set_error(AiSession *ai, const char *text, size_t len)
{
    if (!ai->error.len)
        ai_error_text(text, len, &ai->error);
}

static void give_up(AiSession *ai, const char *why)
{
    set_error(ai, why, strlen(why));
    ai_proc_stop(&ai->net.proc, now_ms());
}

/* A block was added for this answer: say who it is from, and show it. 0 or -1. */
static int show_new(SoapEditor *ed)
{
    AiStrBuf *who = &ai_chat_last(&ed->ai->chat)->model;
    ai_strbuf_puts(who, ai_config_model_name(&ed->ai->conf));
    ai_ui_add_block(ed);
    return who->oom ? -1 : 0;
}

/* Something else follows what the model thought: its line says how long it was. */
static void end_thought(SoapEditor *ed)
{
    AiChat *c = &ed->ai->chat;
    if (ai_chat_thought_done(c))
        ai_ui_update(ed, c->n - 1);
}

static void take_thought(SoapEditor *ed, const AiEvent *ev)
{
    AiSession *ai = ed->ai;
    AiChat *c = &ai->chat;
    size_t n = c->n;
    const AiBlock *last = ai_chat_last(c);
    if (last && last->kind == AI_THINK && last->index != ev->index)
        end_thought(ed);
    AiBlock *b = ai_chat_thought(c, ev->index);
    int ok = b && (c->n == n || show_new(ed) == 0);
    if (ok) {
        ai_strbuf_add(&b->text, ev->text, ev->len); /* as it came: it may have to go back */
        ai_strbuf_puts(&b->sig, ev->sig);
        b->hidden |= ev->hidden;
        ok = !b->text.oom && !b->sig.oom;
    }
    if (!ok)
        give_up(ai, "out of memory");
}

static void take_text(SoapEditor *ed, const AiEvent *ev)
{
    AiSession *ai = ed->ai;
    AiChat *c = &ai->chat;
    AiStrBuf raw = { 0 }, clean = { 0 }; /* both freed below */
    if (ai_request_delta(&ai->mw, ev->text, ev->len, &raw) < 0) {
        give_up(ai, "the filter for answers failed");
        ai_strbuf_clear(&raw);
    }
    ai_strbuf_add_clean(&clean, ai_strbuf_str(&raw), raw.len);
    const AiBlock *last = ai_chat_last(c);
    int ok = !raw.oom && !clean.oom;
    if (ok && clean.len)
        end_thought(ed);
    if (ok && clean.len && (!last || last->kind != AI_ASSISTANT || last->step != c->step))
        ok = ai_chat_add(c, AI_ASSISTANT, "", 0) == 0 && show_new(ed) == 0;
    if (ok && clean.len) {
        ai_strbuf_add(&ai_chat_last(c)->text, clean.s, clean.len);
        ai_ui_append(ed, ai->transcript, clean.s, clean.len);
        ok = !ai_chat_last(c)->text.oom;
    }
    if (!ok)
        give_up(ai, "out of memory");
    ai_strbuf_free(&raw);
    ai_strbuf_free(&clean);
}

static void take_call(SoapEditor *ed, const AiEvent *ev)
{
    AiSession *ai = ed->ai;
    end_thought(ed);
    size_t n = ai->chat.n;
    AiBlock *b = ai_chat_call(&ai->chat, ev->index, ev->id, ev->name);
    if (!b) {
        give_up(ai, "too many tool calls in one answer");
        return;
    }
    if (b->args.len + ev->len > AI_ARGS_MAX) {
        give_up(ai, "the arguments of a tool call are too long");
        return;
    }
    ai_strbuf_add(&b->args, ev->text, ev->len);
    int oom = b->args.oom;
    if (ai->chat.n > n)
        oom |= show_new(ed) < 0;
    else if (ev->name[0])
        ai_ui_update(ed, (size_t)(b - ai->chat.blocks));
    if (oom)
        give_up(ai, "out of memory");
}

/* Some servers count at the start and at the end: the larger numbers hold. */
static void take_usage(AiSession *ai, const AiEvent *ev)
{
    ai->in = ev->tokens_in > ai->in ? ev->tokens_in : ai->in;
    ai->cached = ev->tokens_cached > ai->cached ? ev->tokens_cached : ai->cached;
    ai->out = ev->tokens_out > ai->out ? ev->tokens_out : ai->out;
    ai->used = ai->in + ai->out;
    ai->used_bytes = ai_sent_bytes(ai);
}

void ai_agent_event(void *ctx, const AiEvent *ev)
{
    static const char filtered[] = "the provider's content filter ended the answer";
    SoapEditor *ed = ctx;
    AiSession *ai = ed->ai;
    if (ai->state != AI_STREAMING || ai->error.len)
        return;
    switch (ev->type) {
    case AI_EV_TEXT:
        take_text(ed, ev);
        break;
    case AI_EV_THINK:
        take_thought(ed, ev);
        break;
    case AI_EV_CALL:
        take_call(ed, ev);
        break;
    case AI_EV_FINISH:
        ai->cut = strcmp(ev->text, "length") == 0;
        if (strcmp(ev->text, "content_filter") == 0)
            set_error(ai, filtered, strlen(filtered));
        break;
    case AI_EV_USAGE:
        take_usage(ai, ev);
        break;
    case AI_EV_ERROR:
        set_error(ai, ev->text, ev->len);
        break;
    }
}

/* ---- the end of a step, and of a turn ------------------------------------------------------------- */

/* Calls that did not run go: there is no answer to send their results to. */
static void fail_turn(SoapEditor *ed, const char *why)
{
    AiSession *ai = ed->ai;
    AiStrBuf note = { 0 }; /* freed below */
    ai->state = AI_IDLE;
    ai->failed = 1;
    if (ai_chat_next_call(&ai->chat)) {
        ai_chat_settle(&ai->chat, NULL);
        ai_ui_rebuild(ed);
    }
    ai_strbuf_printf(&note, "Error: %s", why);
    ai_add_note(ed, AI_NOTE, ai_strbuf_str(&note));
    if (ai->agent_no) /* not the one the user sees, perhaps */
        editor_error(ed, "AI #%zu %s: %s", ai->agent_no + 1, ai->name, ai_strbuf_str(&note) + 7);
    else
        editor_error(ed, "AI: %s  (send again with an empty Prompt)", ai_strbuf_str(&note) + 7);
    ai_strbuf_free(&note);
    ai_steer_return(ed);
    ai_ui_notify(ed, 1);
}

/* At the end of a turn that staged something. */
static void tell_staged(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiStrBuf note = { 0 }; /* freed below */
    ai_review_flush(ed);
    if (ai->staged && ai->hunks) {
        ai_strbuf_printf(&note, "%zu edit%s to review in %zu file%s: :ai diff shows them",
                         ai->hunks, ai->hunks == 1 ? "" : "s", ai->changes.n,
                         ai->changes.n == 1 ? "" : "s");
        ai_add_note(ed, AI_NOTE, ai_strbuf_str(&note));
    }
    ai->staged = 0;
    ai_strbuf_free(&note);
}

/* An answer without tool calls: the turn is over. */
static void end_turn(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    const AiBlock *last = ai_chat_last(&ai->chat);
    int answered = last && last->kind == AI_ASSISTANT && last->step == ai->chat.step;
    if (ai->cut)
        ai_add_note(ed, AI_NOTE, "Cut off: the answer reached max_tokens (see ai.conf)");
    else if (!answered)
        ai_add_note(ed, AI_NOTE, "The model answered with no text");
    tell_staged(ed);
    if (ai->steer.len) { /* the user said more meanwhile: the next turn */
        ai->chat.step++;
        ai->steps = 0;
        if (ai_agent_step(ed) == 0)
            return;
        char why[SOAP_MSG_MAX];
        memcpy(why, ed->msg, sizeof why);
        why[sizeof why - 1] = '\0';
        fail_turn(ed, why);
        return;
    }
    ai_ui_notify(ed, 0);
}

void ai_agent_step_done(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    int stopped = ai->state == AI_STOPPING;
    ai_budget_count(ai);
    if (!stopped && !ai->error.len)
        ai_transport_error(&ai->net, &ai->error);
    ai_transport_free(&ai->net);
    ai->state = AI_IDLE;
    end_thought(ed);
    if (stopped)
        return; /* ai_interrupt() said so already */
    if (!ai->error.len && ai_chat_name_calls(&ai->chat) < 0)
        ai_strbuf_puts(&ai->error, "out of memory");
    if (ai->error.len)
        fail_turn(ed, ai->error.s);
    else if (ai_chat_next_call(&ai->chat))
        ai->state = AI_TOOLS;
    else
        end_turn(ed);
}

/* ---- tools ---------------------------------------------------------------------------------------- */

void ai_agent_result(SoapEditor *ed, AiBlock *b, const AiToolResult *r)
{
    AiStrBuf *note = &ed->ai->work_note;
    ai_strbuf_add(&b->text, ai_strbuf_str(note), note->len);
    ai_truncate(ai_strbuf_str(&r->text), r->text.len, r->most ? r->most : AI_RESULT_MAX, &b->text);
    ai_strbuf_add(&b->brief, ai_strbuf_str(&r->brief), r->brief.len);
    if (b->text.len < note->len + r->text.len)
        ai_strbuf_puts(&b->brief, ", cut: see :ai log");
    if (b->text.oom) { /* a call must have some result */
        ai_strbuf_free(&b->text);
        ai_strbuf_puts(&b->text, "Error: out of memory");
    }
    ai_strbuf_clear(note);
    b->done = 1;
    ai_ui_log(ed, b, &r->text);
    ai_ui_update(ed, (size_t)(b - ed->ai->chat.blocks));
}

/* A tool that changes something needs a place for it. 0, or -1: it cannot run. */
static int have_place(SoapEditor *ed, AiBlock *b)
{
    AiSession *ai = ed->ai;
    int stage = ai->mode == AI_RUN;
    AiToolResult r = { .failed = 1 }; /* both freed below */
    AiStrBuf why = { 0 };
    if (!ai_tool_works(ai_strbuf_str(&b->name), stage, ai_tools_exec(&ai->conf, &ai->brief, stage)) ||
        ai_work_begin(ed, &why) == 0)
        return 0;
    ai_strbuf_printf(&r.text, "Error: the copy of the project to work in cannot be made: %s",
                     ai_strbuf_str(&why));
    ai_strbuf_add(&r.brief, ai_strbuf_str(&why), why.len);
    ai_agent_result(ed, b, &r);
    ai_tool_result_free(&r);
    ai_strbuf_free(&why);
    return -1;
}

static void run_call(SoapEditor *ed, AiBlock *b)
{
    if (have_place(ed, b) < 0)
        return;
    ai_brief_sync(ed); /* what the user changed in the Brief counts */
    AiToolEnv env = ai_tool_env(ed);
    AiToolResult r; /* freed below */
    ai_tool_run(&env, ai_strbuf_str(&b->name), ai_strbuf_str(&b->args), b->args.len, &r);
    ai_strbuf_add(&b->title, ai_strbuf_str(&r.title), r.title.len);
    ai_strbuf_add(&b->intent, ai_strbuf_str(&r.intent), r.intent.len);
    ai_allowed_secrets(ed, &r.secrets);
    if (r.cmd) { /* the result comes later */
        ai_mission_trail(ed, 'T', r.cmd, strlen(r.cmd), 0);
        ai_ui_update(ed, (size_t)(b - ed->ai->chat.blocks));
        ai_run_call(ed, &r);
    } else {
        ai_agent_result(ed, b, &r);
    }
    if (!r.cmd)
        ai_spot_tool(ed, b, r.failed);
    if (r.edited)
        ai_review_edited(ed);
    if (r.briefed)
        ai_brief_changed(ed, 1);
    ai_tool_result_free(&r);
}

void ai_agent_tool(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiBlock *b = ai_chat_next_call(&ai->chat);
    if (b) {
        run_call(ed, b);
        return;
    }
    ai->chat.step++; /* all have their results */
    ai_review_flush(ed);
    ai_work_tell(ed);
    ai_tell_secrets(ed);
    if (ai->steps >= AI_STEPS_MAX) {
        ai->state = AI_IDLE;
        ai->failed = 1; /* an empty Prompt goes on */
        ai_add_note(ed, AI_NOTE, "Paused after 50 steps: send with an empty Prompt to go on, "
                                 "or say what to do instead");
        ai_ui_notify(ed, 1);
    } else if (ai_agent_step(ed) < 0) {
        char why[SOAP_MSG_MAX];
        memcpy(why, ed->msg, sizeof why); /* what it could not do */
        why[sizeof why - 1] = '\0';
        fail_turn(ed, why);
    }
}

/* ---- files the user allowed ------------------------------------------------------------------------- */

void ai_allowed_secrets(SoapEditor *ed, const AiStrBuf *paths)
{
    AiSession *ai = ed->ai;
    for (size_t i = 0; i < paths->len;) {
        const char *nl = memchr(paths->s + i, '\n', paths->len - i);
        size_t n = nl ? (size_t)(nl - paths->s) - i : paths->len - i;
        if (!ai_strbuf_has_line(&ai->allowed, paths->s + i, n)) {
            AiStrBuf *both[] = { &ai->allowed, &ai->allowed_due };
            for (int k = 0; k < 2; k++) {
                ai_strbuf_add(both[k], paths->s + i, n);
                ai_strbuf_add(both[k], "\n", 1);
            }
        }
        i += n + 1;
    }
}

void ai_tell_secrets(SoapEditor *ed)
{
    AiStrBuf *due = &ed->ai->allowed_due, note = { 0 }; /* note: freed below */
    if (!due->len)
        return;
    ai_strbuf_puts(&note, "Sent because .aiignore allows it, though such files often hold "
                          "secrets: ");
    ai_strbuf_add_line(&note, due->s, due->len - 1, 300);
    ai_add_note(ed, AI_NOTE, ai_strbuf_str(&note));
    ai_strbuf_free(&note);
    ai_strbuf_clear(due);
}
