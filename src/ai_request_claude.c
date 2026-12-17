/* ai_request_claude.c — the conversation as Anthropic's POST /messages wants
 * it. See ai_request.h.
 *
 * A message holds a list of parts: text, what the model thought, tool calls,
 * results. Three places are marked for the server's cache: the tools, the
 * system text, and the last part from the user's side, so that the next
 * request only pays in full for what is new. */
#include <ctype.h>
#include <string.h>

#include "ai_json.h"
#include "ai_request.h"

#define CACHE ",\"cache_control\":{\"type\":\"ephemeral\"}"

static void put_text(AiStrBuf *out, const char *s, size_t len)
{
    ai_strbuf_puts(out, "{\"type\":\"text\",\"text\":");
    ai_json_put_string(out, s, len);
}

/* Only letters, digits, _ and - are taken. Another server, asked earlier in
 * the conversation, may have used others. */
static void put_id(AiStrBuf *out, const AiStrBuf *id)
{
    for (size_t i = 0; i < id->len; i++) {
        char c = isalnum((unsigned char)id->s[i]) || id->s[i] == '-' ? id->s[i] : '_';
        ai_strbuf_add(out, &c, 1);
    }
}

/* What the model thought goes back as it came, with its signature. The newer
 * models (those without a number of tokens) only take it if nothing before it
 * has changed since; the older ones insist on getting it. */
static int put_thought(const AiChat *c, const AiConfig *conf, const AiBlock *b, AiStrBuf *out)
{
    if (!b->sig.len || (conf->thinking <= 0 && b->epoch != c->epoch))
        return 0;
    if (b->hidden) {
        ai_strbuf_puts(out, "{\"type\":\"redacted_thinking\",\"data\":");
    } else {
        ai_strbuf_puts(out, "{\"type\":\"thinking\",\"thinking\":");
        ai_json_put_string(out, ai_strbuf_str(&b->text), b->text.len);
        ai_strbuf_puts(out, ",\"signature\":");
    }
    ai_json_put_string(out, b->sig.s, b->sig.len);
    ai_strbuf_puts(out, "}");
    return 1;
}

static int put_part(const AiChat *c, const AiConfig *conf, const AiBlock *b, AiStrBuf *out)
{
    if (b->kind == AI_THINK)
        return put_thought(c, conf, b, out);
    if (b->kind == AI_ASSISTANT) {
        if (strspn(ai_strbuf_str(&b->text), " \t\n") == b->text.len)
            return 0; /* a text with nothing in it is refused */
        put_text(out, b->text.s, b->text.len);
        ai_strbuf_puts(out, "}");
        return 1;
    }
    ai_strbuf_puts(out, "{\"type\":\"tool_use\",\"id\":\"");
    put_id(out, &b->id);
    ai_strbuf_puts(out, "\",\"name\":");
    ai_json_put_string(out, ai_strbuf_str(&b->name), b->name.len);
    ai_strbuf_printf(out, ",\"input\":%s}", ai_chat_args_ok(b) ? b->args.s : "{}");
    return 1;
}

/* The results of the calls in from..to, all in one message. *cache: where a
 * mark for the cache can go, before the last one's end. */
static void put_results(const AiChat *c, size_t from, size_t to, AiStrBuf *out, size_t *cache)
{
    const char *sep = ",{\"role\":\"user\",\"content\":[";
    for (size_t k = from; k < to; k++) {
        if (c->blocks[k].kind != AI_CALL)
            continue;
        AiStrBuf text = { 0 }; /* freed below */
        ai_request_result(c, k, &text);
        ai_strbuf_printf(out, "%s{\"type\":\"tool_result\",\"tool_use_id\":\"", sep);
        put_id(out, &c->blocks[k].id);
        ai_strbuf_puts(out, "\",\"content\":");
        ai_json_put_string(out, ai_strbuf_str(&text), text.len);
        *cache = out->len;
        ai_strbuf_puts(out, "}");
        out->oom |= text.oom;
        ai_strbuf_free(&text);
        sep = ",";
    }
    if (sep[1] == '\0')
        ai_strbuf_puts(out, "]}");
}

static size_t put_answer(const AiChat *c, const AiConfig *conf, size_t i, AiStrBuf *out,
                         size_t *cache)
{
    size_t end = i, step = c->blocks[i].step;
    const char *sep = ",{\"role\":\"assistant\",\"content\":[";
    for (; end < c->n && ai_request_answers(c, end) && c->blocks[end].step == step; end++) {
        AiStrBuf part = { 0 }; /* freed below */
        if (put_part(c, conf, &c->blocks[end], &part)) {
            ai_strbuf_puts(out, sep);
            ai_strbuf_add(out, ai_strbuf_str(&part), part.len);
            sep = ",";
        }
        out->oom |= part.oom;
        ai_strbuf_free(&part);
    }
    if (sep[1] == '\0')
        ai_strbuf_puts(out, "]}");
    put_results(c, i, end, out, cache);
    return end;
}

static void put_messages(const AiChat *c, const AiConfig *conf, AiStrBuf *out)
{
    AiStrBuf list = { 0 }; /* freed below; each message has a comma before it */
    size_t cache = 0;
    int stopped = 0;
    for (size_t i = c->from; i < c->n;) {
        stopped |= c->blocks[i].kind == AI_INTERRUPTED;
        if (c->blocks[i].kind == AI_USER) {
            AiStrBuf text = { 0 }; /* freed below */
            i = ai_request_user(c, i, stopped, &text);
            ai_strbuf_puts(&list, ",{\"role\":\"user\",\"content\":[");
            put_text(&list, ai_strbuf_str(&text), text.len);
            cache = list.len;
            ai_strbuf_puts(&list, "}]}");
            list.oom |= text.oom;
            ai_strbuf_free(&text);
            stopped = 0;
        } else if (ai_request_answers(c, i)) {
            i = put_answer(c, conf, i, &list, &cache);
        } else {
            i++;
        }
    }
    if (cache) {
        ai_strbuf_add(out, list.s + 1, cache - 1);
        ai_strbuf_puts(out, CACHE);
        ai_strbuf_add(out, list.s + cache, list.len - cache);
    }
    out->oom |= list.oom;
    ai_strbuf_free(&list);
}

void ai_request_claude(const AiChat *c, const AiConfig *conf, const AiExtras *x,
                       const AiStrBuf *system, AiStrBuf *out)
{
    ai_strbuf_puts(out, "{\"model\":");
    ai_json_put_string(out, conf->model, strlen(conf->model));
    ai_strbuf_printf(out, ",\"max_tokens\":%ld,\"stream\":true,", conf->max_tokens);
    if (conf->thinking > 0)
        ai_strbuf_printf(out, "\"thinking\":{\"type\":\"enabled\",\"budget_tokens\":%ld},",
                         conf->thinking);
    else if (conf->thinking == AI_THINK_ADAPTIVE)
        ai_strbuf_puts(out, "\"thinking\":{\"type\":\"adaptive\",\"display\":\"summarized\"},");
    if (x && x->tools) /* the last one has its mark: ai_tools_json() */
        ai_strbuf_printf(out, "\"tools\":%s,", x->tools);
    ai_strbuf_puts(out, "\"system\":[");
    put_text(out, ai_strbuf_str(system), system->len);
    ai_strbuf_puts(out, CACHE "}],\"messages\":[");
    put_messages(c, conf, out);
    ai_strbuf_puts(out, "]}");
}
