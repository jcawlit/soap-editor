/* ai_event.c — the events of a streamed answer, in OpenAI's format or in
 * Anthropic's, as AiEvents. See ai_event.h. */
#include "ai_event.h"

#include <string.h>

/* ---- events ------------------------------------------------------------------------- */

void ai_event_fail(AiEventFn fn, void *ctx, const char *why)
{
    AiEvent ev = { .type = AI_EV_ERROR, .text = why, .len = strlen(why) };
    fn(ctx, &ev);
}

/* The string in token `tok`, as the text of an event like `ev`. Nothing if it
 * is no string, or empty. 1 if there was one. */
static int emit_string(const AiJson *j, long tok, AiEvent ev, AiEventFn fn, void *ctx)
{
    AiStrBuf text = { 0 }; /* freed below */
    int any = ai_json_string(j, tok, &text) == 0 && text.len;
    ev.text = ai_strbuf_str(&text);
    ev.len = text.len;
    if (any)
        fn(ctx, &ev);
    if (text.oom)
        ai_event_fail(fn, ctx, "out of memory");
    ai_strbuf_free(&text);
    return any;
}

static long count(const AiJson *j, long obj, const char *key)
{
    return ai_json_long(j, ai_json_get(j, obj, key), 0);
}

int ai_event_error(const AiJson *j, AiStrBuf *out)
{
    long e = ai_json_get(j, 0, "error");
    if (e < 0 || ai_json_is(j, e, AI_JSON_NULL))
        return 0;
    if (ai_json_string(j, e, out) < 0 &&
        ai_json_string(j, ai_json_get(j, e, "message"), out) < 0)
        ai_strbuf_puts(out, "the server reported an error");
    return 1;
}

/* ---- OpenAI's format --------------------------------------------------------------------- */

/* One entry of delta.tool_calls. The arguments are a string that arrives in
 * pieces; a few servers send them whole, as an object. */
static void take_call(const AiJson *j, long call, AiEventFn fn, void *ctx)
{
    AiStrBuf id = { 0 }, name = { 0 }, args = { 0 }; /* all freed below */
    long f = ai_json_get(j, call, "function"), a = ai_json_get(j, f, "arguments");
    ai_json_string(j, ai_json_get(j, call, "id"), &id);
    ai_json_string(j, ai_json_get(j, f, "name"), &name);
    if (ai_json_is(j, a, AI_JSON_OBJECT))
        ai_strbuf_add(&args, j->s + j->toks[a].start, j->toks[a].end - j->toks[a].start);
    else
        ai_json_string(j, a, &args);
    AiEvent ev = { .type = AI_EV_CALL, .text = ai_strbuf_str(&args), .len = args.len,
                   .index = ai_json_long(j, ai_json_get(j, call, "index"), -1),
                   .id = ai_strbuf_str(&id), .name = ai_strbuf_str(&name) };
    if (id.oom || name.oom || args.oom)
        ai_event_fail(fn, ctx, "out of memory");
    else
        fn(ctx, &ev);
    ai_strbuf_free(&id);
    ai_strbuf_free(&name);
    ai_strbuf_free(&args);
}

static void take_chunk(const AiJson *j, AiEventFn fn, void *ctx)
{
    long choice = ai_json_at(j, ai_json_get(j, 0, "choices"), 0);
    long delta = ai_json_get(j, choice, "delta");
    AiEvent think = { .type = AI_EV_THINK, .index = -1, .sig = "" };
    if (!emit_string(j, ai_json_get(j, delta, "reasoning_content"), think, fn, ctx))
        emit_string(j, ai_json_get(j, delta, "reasoning"), think, fn, ctx); /* or so */
    emit_string(j, ai_json_get(j, delta, "content"), (AiEvent){ .type = AI_EV_TEXT }, fn, ctx);
    long calls = ai_json_get(j, delta, "tool_calls"), call;
    for (size_t i = 0; (call = ai_json_at(j, calls, i)) >= 0; i++)
        take_call(j, call, fn, ctx);
    emit_string(j, ai_json_get(j, choice, "finish_reason"), (AiEvent){ .type = AI_EV_FINISH },
                fn, ctx);
    long usage = ai_json_get(j, 0, "usage");
    if (ai_json_is(j, usage, AI_JSON_OBJECT)) {
        long more = ai_json_get(j, usage, "prompt_tokens_details");
        AiEvent ev = { .type = AI_EV_USAGE, .text = "",
                       .tokens_in = count(j, usage, "prompt_tokens"),
                       .tokens_cached = count(j, more, "cached_tokens"),
                       .tokens_out = count(j, usage, "completion_tokens") };
        fn(ctx, &ev);
    }
}

/* ---- Anthropic's format ------------------------------------------------------------------ */

/* Its counts leave out what came from the cache, or went into it. */
static void take_usage(const AiJson *j, long usage, AiEventFn fn, void *ctx)
{
    long cached = count(j, usage, "cache_read_input_tokens");
    AiEvent ev = { .type = AI_EV_USAGE, .text = "", .tokens_cached = cached,
                   .tokens_in = count(j, usage, "input_tokens") + cached +
                                count(j, usage, "cache_creation_input_tokens"),
                   .tokens_out = count(j, usage, "output_tokens") };
    if (ai_json_is(j, usage, AI_JSON_OBJECT))
        fn(ctx, &ev);
}

static void take_signature(const AiJson *j, long tok, long index, int hidden, AiEventFn fn,
                           void *ctx)
{
    AiStrBuf sig = { 0 }; /* freed below */
    AiEvent ev = { .type = AI_EV_THINK, .text = "", .index = index, .hidden = hidden };
    ai_json_string(j, tok, &sig);
    ev.sig = ai_strbuf_str(&sig);
    if (sig.oom)
        ai_event_fail(fn, ctx, "out of memory");
    else if (sig.len)
        fn(ctx, &ev);
    ai_strbuf_free(&sig);
}

/* A part of the answer starts: a text, a thought, a tool call. */
static void take_start(const AiJson *j, long index, AiEventFn fn, void *ctx)
{
    long part = ai_json_get(j, 0, "content_block"), id = ai_json_get(j, part, "id");
    AiEvent think = { .type = AI_EV_THINK, .index = index, .sig = "" };
    emit_string(j, ai_json_get(j, part, "text"), (AiEvent){ .type = AI_EV_TEXT }, fn, ctx);
    emit_string(j, ai_json_get(j, part, "thinking"), think, fn, ctx);
    take_signature(j, ai_json_get(j, part, "signature"), index, 0, fn, ctx);
    take_signature(j, ai_json_get(j, part, "data"), index, 1, fn, ctx);
    if (!ai_json_is(j, id, AI_JSON_STRING))
        return;
    AiStrBuf ids = { 0 }, name = { 0 }; /* both freed below */
    ai_json_string(j, id, &ids);
    ai_json_string(j, ai_json_get(j, part, "name"), &name);
    AiEvent ev = { .type = AI_EV_CALL, .text = "", .index = index, .id = ai_strbuf_str(&ids),
                   .name = ai_strbuf_str(&name) };
    if (ids.oom || name.oom)
        ai_event_fail(fn, ctx, "out of memory");
    else
        fn(ctx, &ev);
    ai_strbuf_free(&ids);
    ai_strbuf_free(&name);
}

static void take_delta(const AiJson *j, long index, AiEventFn fn, void *ctx)
{
    long delta = ai_json_get(j, 0, "delta");
    AiEvent think = { .type = AI_EV_THINK, .index = index, .sig = "" };
    AiEvent call = { .type = AI_EV_CALL, .index = index, .id = "", .name = "" };
    emit_string(j, ai_json_get(j, delta, "text"), (AiEvent){ .type = AI_EV_TEXT }, fn, ctx);
    emit_string(j, ai_json_get(j, delta, "thinking"), think, fn, ctx);
    take_signature(j, ai_json_get(j, delta, "signature"), index, 0, fn, ctx);
    emit_string(j, ai_json_get(j, delta, "partial_json"), call, fn, ctx);
}

/* Why it ended, in OpenAI's words: only ai_event.c knows of two formats. */
static void take_stop(const AiJson *j, AiEventFn fn, void *ctx)
{
    static const char *const words[][2] = {
        { "end_turn", "stop" },    { "stop_sequence", "stop" },     { "tool_use", "tool_calls" },
        { "max_tokens", "length" }, { "refusal", "content_filter" },
    };
    AiStrBuf why = { 0 }; /* freed below */
    if (ai_json_string(j, ai_json_get(j, ai_json_get(j, 0, "delta"), "stop_reason"), &why) == 0) {
        const char *word = ai_strbuf_str(&why);
        for (size_t i = 0; i < sizeof words / sizeof words[0]; i++)
            if (strcmp(word, words[i][0]) == 0) {
                word = words[i][1];
                break;
            }
        AiEvent ev = { .type = AI_EV_FINISH, .text = word, .len = strlen(word) };
        if (strcmp(word, "model_context_window_exceeded") == 0)
            ai_event_fail(fn, ctx, "the conversation is too long for the model (:ai clear)");
        else
            fn(ctx, &ev);
    }
    ai_strbuf_free(&why);
}

static void take_claude(const AiJson *j, const char *type, AiEventFn fn, void *ctx)
{
    long index = ai_json_long(j, ai_json_get(j, 0, "index"), -1);
    if (strcmp(type, "message_start") == 0) {
        take_usage(j, ai_json_get(j, ai_json_get(j, 0, "message"), "usage"), fn, ctx);
    } else if (strcmp(type, "content_block_start") == 0) {
        take_start(j, index, fn, ctx);
    } else if (strcmp(type, "content_block_delta") == 0) {
        take_delta(j, index, fn, ctx);
    } else if (strcmp(type, "message_delta") == 0) {
        take_stop(j, fn, ctx);
        take_usage(j, ai_json_get(j, 0, "usage"), fn, ctx);
    }
}

void ai_event_take(const AiJson *j, AiEventFn fn, void *ctx)
{
    AiStrBuf err = { 0 }, type = { 0 }; /* both freed below */
    if (ai_event_error(j, &err))
        ai_event_fail(fn, ctx, ai_strbuf_str(&err));
    ai_json_string(j, ai_json_get(j, 0, "type"), &type); /* OpenAI's have "choices" */
    if (type.len && ai_json_get(j, 0, "choices") < 0)
        take_claude(j, type.s, fn, ctx);
    else
        take_chunk(j, fn, ctx);
    ai_strbuf_free(&err);
    ai_strbuf_free(&type);
}
