/* ai_age.c — what of the conversation is sent once more, and what only in
 * one line. See ai_chat.h.
 *
 * Servers keep the start of a request in a cache: what is the same as last
 * time costs a tenth or less. Replacing an old result by one line makes the
 * request shorter, but everything behind it has to be read anew. So results
 * do not age one by one as new ones come: several do at once. */
#include <string.h>

#include "ai_chat.h"

/* The tools whose results can be had again. The rest is kept: what an edit
 * did cannot be asked for twice. */
static const struct {
    const char *tool, *again;
} ageing[] = {
    { "read_file",    "re-read if needed" },
    { "search_grep",  "search again if needed" },
    { "list_files",   "list again if needed" },
    { "file_outline", "ask again if needed" },
    { "run_cmd",      "full output in :ai log" },
};

static const char *again(const AiBlock *b)
{
    for (size_t i = 0; i < sizeof ageing / sizeof ageing[0]; i++)
        if (b->kind == AI_CALL && b->done && strcmp(ageing[i].tool, ai_strbuf_str(&b->name)) == 0)
            return ageing[i].again;
    return NULL;
}

/* "[Earlier read_file src/a.c:1-80 (80 lines) omitted — re-read if needed]" */
static int tombstone(const AiBlock *b, AiStrBuf *out)
{
    AiStrBuf s = { 0 }; /* freed below */
    const char *how = again(b), *quote = strcmp(ai_strbuf_str(&b->name), "run_cmd") ? "" : "\"";
    if (!how)
        return 0;
    ai_strbuf_printf(&s, "[Earlier %s", b->name.s);
    if (b->title.len) {
        ai_strbuf_printf(&s, " %s", quote);
        ai_strbuf_add_line(&s, b->title.s, b->title.len, 120);
        ai_strbuf_puts(&s, quote);
    }
    if (b->brief.len) {
        ai_strbuf_puts(&s, " (");
        ai_strbuf_add_line(&s, b->brief.s, b->brief.len, 80);
        ai_strbuf_puts(&s, ")");
    }
    ai_strbuf_printf(&s, " omitted — %s]", how);
    int shorter = s.len < b->text.len;
    if (shorter && out)
        ai_strbuf_add(out, ai_strbuf_str(&s), s.len);
    if (out)
        out->oom |= s.oom;
    ai_strbuf_free(&s);
    return shorter;
}

void ai_chat_result(const AiChat *c, size_t i, AiStrBuf *out)
{
    const AiBlock *b = &c->blocks[i];
    if (i >= c->aged || !tombstone(b, out))
        ai_strbuf_add(out, ai_strbuf_str(&b->text), b->text.len);
}

/* Results before this block may age: the `keep` newest do not, nor do those
 * the model has not answered to, however many it asked for at once. */
static size_t limit(const AiChat *c, size_t keep)
{
    size_t at = c->n, kept = 0, last = 0;
    for (size_t i = c->n; i-- > 0;)
        if (c->blocks[i].kind == AI_CALL || c->blocks[i].kind == AI_ASSISTANT) {
            last = c->blocks[i].step;
            break;
        }
    for (size_t i = c->n; i-- > 0;) {
        const AiBlock *b = &c->blocks[i];
        if (b->kind != AI_CALL)
            continue;
        if (kept >= keep && b->step != last)
            break;
        kept++;
        at = i;
    }
    return at;
}

void ai_chat_prepare(AiChat *c, unsigned long long prefix)
{
    size_t due = 0, to = limit(c, AI_AGED_KEEP);
    int fresh = prefix != c->prefix; /* the cache is of no use now: use the chance */
    c->prefix = prefix;
    for (size_t i = c->aged; i < to; i++)
        due += tombstone(&c->blocks[i], NULL);
    if (due >= (fresh ? 1 : AI_AGED_BATCH))
        c->aged = to;
    if (fresh || due >= AI_AGED_BATCH)
        c->epoch++;
}

size_t ai_chat_compact(AiChat *c)
{
    size_t due = 0, to = limit(c, 0);
    for (size_t i = c->aged; i < to; i++)
        due += tombstone(&c->blocks[i], NULL);
    if (to > c->aged) {
        c->aged = to;
        c->epoch++;
    }
    return due;
}
