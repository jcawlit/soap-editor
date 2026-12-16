/* ai_chat.c — the conversation as blocks, as text, as a request. See ai_chat.h. */
#include "ai_chat.h"

#include <stdlib.h>
#include <string.h>

#include "ai_json.h"
#include "buffer.h"

static const char system_text[] =
    "You are a programming assistant inside soap, a terminal text editor. "
    "Answer in Markdown, briefly; use fenced code blocks with a language. "
    "You cannot open files or run commands: you only see what the user sends. "
    "If you need to see something, ask for it.";

static const char interrupted[] = "[Interrupted by user]";

const char *ai_chat_system(void) { return system_text; }

/* ---- blocks ------------------------------------------------------------------------- */

int ai_chat_add(AiChat *c, AiBlockKind kind, const char *text, size_t len)
{
    if (c->n == c->cap) {
        size_t cap = c->cap ? c->cap * 2 : 16;
        AiBlock *p = realloc(c->blocks, cap * sizeof *p);
        if (!p)
            return -1;
        c->blocks = p;
        c->cap = cap;
    }
    AiBlock b = { .kind = kind };
    ai_strbuf_add(&b.text, text, len);
    if (b.text.oom) {
        ai_strbuf_free(&b.text);
        return -1;
    }
    c->blocks[c->n++] = b;
    return 0;
}

AiBlock *ai_chat_last(const AiChat *c) { return c->n ? &c->blocks[c->n - 1] : NULL; }

void ai_chat_truncate(AiChat *c, size_t n)
{
    while (c->n > n) {
        AiBlock *b = &c->blocks[--c->n];
        ai_strbuf_free(&b->text);
        ai_strbuf_free(&b->model);
    }
}

size_t ai_chat_last_user(const AiChat *c)
{
    for (size_t i = c->n; i-- > 0;)
        if (c->blocks[i].kind == AI_USER)
            return i;
    return c->n;
}

void ai_chat_free(AiChat *c)
{
    ai_chat_truncate(c, 0);
    free(c->blocks);
    *c = (AiChat){ 0 };
}

/* ---- the Transcript -------------------------------------------------------------------- */

/* "── who · model ─────" and a blank line. A long name gets no line after it. */
static void put_rule(AiStrBuf *out, const char *who, const AiStrBuf *model)
{
    AiStrBuf s = { 0 }; /* freed below */
    ai_strbuf_printf(&s, "── %s ", who);
    if (model->len) {
        ai_strbuf_puts(&s, "· ");
        ai_strbuf_add_clean(&s, model->s, model->len);
        ai_strbuf_puts(&s, " ");
    }
    for (int n = utf8_columns(ai_strbuf_str(&s)); n < AI_RULE_COLS; n++)
        ai_strbuf_puts(&s, "─");
    while (s.len && s.s[s.len - 1] == ' ')
        s.len--;
    ai_strbuf_add(out, ai_strbuf_str(&s), s.len);
    ai_strbuf_puts(out, "\n\n");
    out->oom |= s.oom;
    ai_strbuf_free(&s);
}

void ai_chat_block_text(const AiChat *c, size_t i, AiStrBuf *out)
{
    const AiBlock *b = &c->blocks[i];
    if (i)
        ai_strbuf_puts(out, "\n\n");
    if (b->kind == AI_USER)
        put_rule(out, "you", &b->model);
    else if (b->kind == AI_ASSISTANT)
        put_rule(out, "ai", &b->model);
    else
        ai_strbuf_puts(out, "> ");
    if (b->kind == AI_INTERRUPTED)
        ai_strbuf_puts(out, interrupted);
    else
        ai_strbuf_add_clean(out, ai_strbuf_str(&b->text), b->text.len);
}

void ai_chat_text(const AiChat *c, AiStrBuf *out)
{
    for (size_t i = 0; i < c->n; i++)
        ai_chat_block_text(c, i, out);
}

/* ---- the request --------------------------------------------------------------------------- */

static void put_message(AiStrBuf *out, const char *role, const char *text, size_t len)
{
    ai_strbuf_printf(out, "{\"role\":\"%s\",\"content\":", role);
    ai_json_put_string(out, text, len);
    ai_strbuf_add(out, "}", 1);
}

/* The user's side of a turn. Messages without an answer between them (it
 * failed, or was interrupted at once) become one: many servers insist that
 * roles alternate. Returns the first block after them. */
static size_t put_user(const AiChat *c, size_t i, int stopped, AiStrBuf *out)
{
    AiStrBuf text = { 0 }; /* freed below */
    for (; i < c->n && c->blocks[i].kind != AI_ASSISTANT; i++) {
        const AiBlock *b = &c->blocks[i];
        stopped |= b->kind == AI_INTERRUPTED;
        if (b->kind != AI_USER)
            continue;
        ai_strbuf_puts(&text, text.len ? "\n\n" : "");
        if (stopped)
            ai_strbuf_printf(&text, "%s\n\n", interrupted);
        ai_strbuf_add(&text, ai_strbuf_str(&b->text), b->text.len);
        stopped = 0;
    }
    put_message(out, "user", ai_strbuf_str(&text), text.len);
    out->oom |= text.oom;
    ai_strbuf_free(&text);
    return i;
}

void ai_chat_request(const AiChat *c, const AiConfig *conf, AiStrBuf *out)
{
    ai_strbuf_puts(out, "{\"model\":");
    ai_json_put_string(out, conf->model, strlen(conf->model));
    ai_strbuf_printf(out, ",\"max_tokens\":%ld,\"stream\":true,"
                          "\"stream_options\":{\"include_usage\":true},\"messages\":[",
                     conf->max_tokens);
    put_message(out, "system", system_text, strlen(system_text));
    int stopped = 0;
    for (size_t i = 0; i < c->n;) {
        const AiBlock *b = &c->blocks[i];
        stopped |= b->kind == AI_INTERRUPTED;
        if (b->kind == AI_USER) {
            ai_strbuf_add(out, ",", 1);
            i = put_user(c, i, stopped, out);
            stopped = 0;
            continue;
        }
        if (b->kind == AI_ASSISTANT) {
            ai_strbuf_add(out, ",", 1);
            put_message(out, "assistant", ai_strbuf_str(&b->text), b->text.len);
        }
        i++;
    }
    ai_strbuf_puts(out, "]}");
}

size_t ai_chat_bytes(const AiChat *c)
{
    size_t n = strlen(system_text);
    for (size_t i = 0; i < c->n; i++)
        if (c->blocks[i].kind == AI_USER || c->blocks[i].kind == AI_ASSISTANT)
            n += c->blocks[i].text.len;
    return n;
}
