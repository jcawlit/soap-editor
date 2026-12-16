/* ai_sse.c — server-sent events, and the chat answers in them. See ai_sse.h. */
#include "ai_sse.h"

#include <string.h>

#include "ai_json.h"

/* ---- one event's JSON --------------------------------------------------------------- */

static void emit(AiEventFn fn, void *ctx, AiEventType type, const AiStrBuf *text)
{
    AiEvent ev = { .type = type, .text = ai_strbuf_str(text), .len = text->len };
    fn(ctx, &ev);
}

static void fail(AiEventFn fn, void *ctx, const char *why)
{
    AiEvent ev = { .type = AI_EV_ERROR, .text = why, .len = strlen(why) };
    fn(ctx, &ev);
}

/* Emit the string in token `tok`, if it is one and not empty. */
static void emit_string(const AiJson *j, long tok, AiEventType type, AiEventFn fn, void *ctx)
{
    AiStrBuf text = { 0 }; /* freed below */
    if (ai_json_string(j, tok, &text) == 0 && text.len)
        emit(fn, ctx, type, &text);
    if (text.oom)
        fail(fn, ctx, "out of memory");
    ai_strbuf_free(&text);
}

/* {"error": {"message": "..."}} or {"error": "..."}: its text; 0 if none. */
static int error_message(const AiJson *j, AiStrBuf *out)
{
    long e = ai_json_get(j, 0, "error");
    if (e < 0 || ai_json_is(j, e, AI_JSON_NULL))
        return 0;
    if (ai_json_string(j, e, out) < 0 &&
        ai_json_string(j, ai_json_get(j, e, "message"), out) < 0)
        ai_strbuf_puts(out, "the server reported an error");
    return 1;
}

static void take_chunk(const AiJson *j, AiEventFn fn, void *ctx)
{
    AiStrBuf err = { 0 }; /* freed below */
    if (error_message(j, &err))
        emit(fn, ctx, AI_EV_ERROR, &err);
    ai_strbuf_free(&err);
    long choice = ai_json_at(j, ai_json_get(j, 0, "choices"), 0);
    long delta = ai_json_get(j, choice, "delta");
    emit_string(j, ai_json_get(j, delta, "content"), AI_EV_TEXT, fn, ctx);
    emit_string(j, ai_json_get(j, choice, "finish_reason"), AI_EV_FINISH, fn, ctx);
    long usage = ai_json_get(j, 0, "usage");
    if (ai_json_is(j, usage, AI_JSON_OBJECT)) {
        AiEvent ev = { .type = AI_EV_USAGE, .text = "",
                       .tokens_in = ai_json_long(j, ai_json_get(j, usage, "prompt_tokens"), 0),
                       .tokens_out =
                           ai_json_long(j, ai_json_get(j, usage, "completion_tokens"), 0) };
        fn(ctx, &ev);
    }
}

/* ---- lines and events ---------------------------------------------------------------- */

/* A blank line: the event is complete. */
static void end_event(AiSse *p, AiEventFn fn, void *ctx)
{
    if (!p->has_data)
        return;
    p->has_data = 0;
    p->events++;
    AiJson j = { 0 };
    if (p->data.oom)
        fail(fn, ctx, "out of memory");
    else if (p->data.len == 0 || strcmp(p->data.s, "[DONE]") == 0)
        ; /* nothing in it, or: the end of the stream follows */
    else if (ai_json_parse(&j, ai_strbuf_str(&p->data), p->data.len) == 0)
        take_chunk(&j, fn, ctx);
    else
        fail(fn, ctx, "the server sent broken JSON");
    ai_json_free(&j);
    ai_strbuf_clear(&p->data);
}

static int has_field(const AiStrBuf *l, const char *name)
{
    size_t n = strlen(name);
    return l->len >= n && memcmp(l->s, name, n) == 0 && (l->len == n || l->s[n] == ':');
}

static void add_data(AiSse *p, AiEventFn fn, void *ctx)
{
    size_t skip = 5; /* "data:", then one optional space */
    if (p->line.len > skip && p->line.s[skip] == ' ')
        skip++;
    if (p->data.len + p->line.len > AI_SSE_LINE_MAX) {
        ai_strbuf_clear(&p->data);
        p->has_data = 0;
        fail(fn, ctx, "the server sent an event over 1 MiB");
        return;
    }
    if (p->has_data)
        ai_strbuf_add(&p->data, "\n", 1);
    if (p->line.len > skip)
        ai_strbuf_add(&p->data, p->line.s + skip, p->line.len - skip);
    p->has_data = 1;
}

static void end_line(AiSse *p, AiEventFn fn, void *ctx)
{
    const AiStrBuf *l = &p->line;
    if (p->skipping)
        fail(fn, ctx, "the server sent a line over 1 MiB");
    else if (l->oom)
        fail(fn, ctx, "out of memory");
    else if (l->len == 0)
        end_event(p, fn, ctx);
    else if (has_field(l, "data"))
        add_data(p, fn, ctx);
    else if (l->s[0] != ':' && !has_field(l, "event") && !has_field(l, "id") &&
             !has_field(l, "retry") && p->other.len < AI_SSE_OTHER_MAX) {
        size_t room = AI_SSE_OTHER_MAX - p->other.len;
        ai_strbuf_add(&p->other, l->s, l->len < room ? l->len : room);
        ai_strbuf_add(&p->other, "\n", 1);
    }
    p->skipping = 0;
    ai_strbuf_clear(&p->line);
}

void ai_sse_feed(AiSse *p, const char *s, size_t n, AiEventFn fn, void *ctx)
{
    for (size_t i = 0; i < n;) {
        if (p->after_cr && s[i] == '\n') { /* the second half of CR LF */
            p->after_cr = 0;
            i++;
            continue;
        }
        p->after_cr = 0;
        size_t end = i;
        while (end < n && s[end] != '\n' && s[end] != '\r')
            end++;
        if (p->line.len + (end - i) > AI_SSE_LINE_MAX)
            p->skipping = 1;
        if (!p->skipping)
            ai_strbuf_add(&p->line, s + i, end - i);
        i = end;
        if (i < n) {
            p->after_cr = s[i++] == '\r';
            end_line(p, fn, ctx);
        }
    }
}

void ai_sse_end(AiSse *p, AiEventFn fn, void *ctx)
{
    if (p->line.len || p->skipping)
        end_line(p, fn, ctx);
    end_event(p, fn, ctx);
}

void ai_sse_free(AiSse *p)
{
    ai_strbuf_free(&p->line);
    ai_strbuf_free(&p->data);
    ai_strbuf_free(&p->other);
    *p = (AiSse){ 0 };
}

/* ---- error bodies -------------------------------------------------------------------- */

void ai_error_text(const char *body, size_t len, AiStrBuf *out)
{
    AiJson j = { 0 };
    AiStrBuf raw = { 0 }, clean = { 0 }; /* both freed below */
    if (ai_json_parse(&j, body, len) < 0 || !error_message(&j, &raw)) {
        ai_strbuf_clear(&raw);
        ai_strbuf_add(&raw, body, len < 300 ? len : 300);
    }
    ai_strbuf_add_clean(&clean, ai_strbuf_str(&raw), raw.len);
    int space = 1; /* runs of blanks and line breaks become one space */
    for (size_t i = 0; i < clean.len; i++) {
        char c = clean.s[i];
        int blank = c == ' ' || c == '\n' || c == '\t';
        if (!blank)
            ai_strbuf_add(out, &c, 1);
        else if (!space && i + 1 < clean.len)
            ai_strbuf_add(out, " ", 1);
        space = blank;
    }
    ai_json_free(&j);
    ai_strbuf_free(&raw);
    ai_strbuf_free(&clean);
}
