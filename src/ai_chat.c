/* ai_chat.c — the conversation's blocks, and the tool calls among them. See
 * ai_chat.h. */
#include "ai_chat.h"

#include <stdlib.h>
#include <string.h>

#include "ai_json.h"

/* ---- blocks ------------------------------------------------------------------------- */

static void free_block(AiBlock *b)
{
    AiStrBuf *all[] = { &b->text, &b->model, &b->id, &b->name, &b->args, &b->title, &b->brief };
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++)
        ai_strbuf_free(all[i]);
}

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
    AiBlock b = { .kind = kind, .step = c->step, .index = -1, .folded = kind == AI_CALL };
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
    while (c->n > n)
        free_block(&c->blocks[--c->n]);
}

static void remove_block(AiChat *c, size_t i)
{
    free_block(&c->blocks[i]);
    memmove(&c->blocks[i], &c->blocks[i + 1], (c->n - i - 1) * sizeof *c->blocks);
    c->n--;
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

/* ---- tool calls ------------------------------------------------------------------------ */

static int in_step(const AiChat *c, size_t i)
{
    const AiBlock *b = &c->blocks[i];
    return (b->kind == AI_ASSISTANT || b->kind == AI_CALL) && b->step == c->step;
}

size_t ai_chat_step_start(const AiChat *c)
{
    for (size_t i = ai_chat_last_user(c); i < c->n; i++)
        if (in_step(c, i))
            return i;
    return c->n;
}

static AiBlock *new_call(AiChat *c, long index, const char *id)
{
    if (ai_chat_add(c, AI_CALL, "", 0) < 0)
        return NULL;
    AiBlock *b = ai_chat_last(c);
    b->index = index;
    ai_strbuf_puts(&b->id, id);
    return b;
}

AiBlock *ai_chat_call(AiChat *c, long index, const char *id, const char *name)
{
    AiBlock *found = NULL;
    size_t calls = 0;
    for (size_t i = c->n; i-- > 0 && in_step(c, i);) {
        AiBlock *b = &c->blocks[i];
        if (b->kind != AI_CALL)
            continue;
        calls++;
        int same_id = !*id || !b->id.len || strcmp(b->id.s, id) == 0;
        if (!found && same_id && (index < 0 || b->index == index))
            found = b; /* the newest: some servers give every call the index 0 */
    }
    if (!found && calls < AI_CALLS_MAX)
        found = new_call(c, index, id);
    if (!found)
        return NULL;
    if (!found->id.len)
        ai_strbuf_puts(&found->id, id);
    if (!found->name.len)
        ai_strbuf_puts(&found->name, name);
    return found->id.oom || found->name.oom ? NULL : found;
}

AiBlock *ai_chat_next_call(const AiChat *c)
{
    for (size_t i = ai_chat_step_start(c); i < c->n; i++)
        if (in_step(c, i) && c->blocks[i].kind == AI_CALL && !c->blocks[i].done)
            return &c->blocks[i];
    return NULL;
}

int ai_chat_name_calls(AiChat *c)
{
    int oom = 0;
    for (size_t i = ai_chat_step_start(c); i < c->n; i++) {
        AiBlock *b = &c->blocks[i];
        if (b->kind == AI_CALL && !b->id.len)
            ai_strbuf_printf(&b->id, "call_%zu_%zu", c->step, i);
        oom |= b->id.oom;
    }
    return oom ? -1 : 0;
}

int ai_chat_args_ok(const AiBlock *b)
{
    AiJson j;
    int ok = ai_json_parse(&j, ai_strbuf_str(&b->args), b->args.len) == 0 &&
             ai_json_is(&j, 0, AI_JSON_OBJECT);
    ai_json_free(&j);
    return ok;
}

void ai_chat_settle(AiChat *c, const char *result)
{
    ai_chat_name_calls(c);
    for (size_t i = ai_chat_step_start(c); i < c->n;) {
        AiBlock *b = &c->blocks[i];
        if (!in_step(c, i) || b->kind != AI_CALL || b->done) {
            i++;
        } else if (result && b->name.len && ai_chat_args_ok(b)) {
            ai_strbuf_puts(&b->text, result);
            ai_strbuf_puts(&b->brief, "not run");
            b->done = 1;
            i++;
        } else {
            remove_block(c, i);
        }
    }
}
