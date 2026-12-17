/* ai_chat_text.c — what the conversation looks like in the Transcript. See
 * ai_chat.h. */
#include <string.h>

#include "ai_chat.h"
#include "buffer.h"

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

/* Shown as one line that za opens. */
static int folds(const AiBlock *b) { return b->kind == AI_CALL || b->kind == AI_THINK; }

/* What comes before a block's own text. An answer gets one line with the
 * model's name, however many steps it takes. */
static void put_head(const AiChat *c, size_t i, AiStrBuf *out)
{
    const AiBlock *b = &c->blocks[i], *before = i ? b - 1 : NULL;
    if (before) /* calls in a row stay together */
        ai_strbuf_puts(out, folds(b) && folds(before) ? "\n" : "\n\n");
    if (b->kind == AI_USER)
        put_rule(out, "you", &b->model);
    else if (ai_from_model(b) && !(before && ai_from_model(before)))
        put_rule(out, "ai", &b->model);
}

/* Indented by four: code in Markdown, and nothing in it can pass for a line
 * of ours or end the block. */
static void put_indented(AiStrBuf *out, const AiStrBuf *text)
{
    AiStrBuf clean = { 0 }; /* freed below */
    ai_strbuf_add_clean(&clean, ai_strbuf_str(text), text->len);
    while (clean.len && clean.s[clean.len - 1] == '\n')
        clean.len--;
    for (size_t i = 0; i < clean.len;) {
        const char *nl = memchr(clean.s + i, '\n', clean.len - i);
        size_t end = nl ? (size_t)(nl - clean.s) : clean.len;
        ai_strbuf_puts(out, "\n    ");
        ai_strbuf_add(out, clean.s + i, end - i);
        i = end + 1;
    }
    out->oom |= clean.oom;
    ai_strbuf_free(&clean);
}

/* "▸ read_file src/main.c:1-80 (80 lines)", and below it the result. Or
 * "▸ thinking (12 lines)", and what the model thought. */
static void put_call(AiStrBuf *out, const AiBlock *b)
{
    int open = b->done && !b->folded;
    ai_strbuf_puts(out, open ? "▾ " : "▸ ");
    ai_strbuf_puts(out, b->kind == AI_THINK ? "thinking" : "");
    ai_strbuf_add_line(out, ai_strbuf_str(&b->name), b->name.len, 40);
    if (b->title.len) {
        ai_strbuf_puts(out, " ");
        ai_strbuf_add_line(out, b->title.s, b->title.len, 120);
    }
    if (!b->done)
        ai_strbuf_puts(out, " …");
    else if (b->brief.len) {
        ai_strbuf_puts(out, " (");
        ai_strbuf_add_line(out, b->brief.s, b->brief.len, 160);
        ai_strbuf_puts(out, ")");
    }
    if (b->intent.len) {
        ai_strbuf_puts(out, " · ");
        ai_strbuf_add_line(out, b->intent.s, b->intent.len, 80);
    }
    if (open)
        put_indented(out, &b->text);
}

void ai_chat_block_text(const AiChat *c, size_t i, AiStrBuf *out)
{
    const AiBlock *b = &c->blocks[i];
    put_head(c, i, out);
    if (folds(b)) {
        put_call(out, b);
        return;
    }
    if (b->kind == AI_NOTE || b->kind == AI_INTERRUPTED)
        ai_strbuf_puts(out, "> ");
    if (b->kind == AI_INTERRUPTED)
        ai_strbuf_puts(out, AI_INTERRUPTED_TEXT);
    else
        ai_strbuf_add_clean(out, ai_strbuf_str(&b->text), b->text.len);
}

void ai_chat_text(const AiChat *c, AiStrBuf *out)
{
    for (size_t i = 0; i < c->n; i++)
        ai_chat_block_text(c, i, out);
}

static size_t line_breaks(const AiStrBuf *s, size_t from)
{
    size_t n = 0;
    for (size_t i = from; i < s->len; i++)
        n += s->s[i] == '\n';
    return n;
}

size_t ai_chat_call_at(const AiChat *c, size_t row, size_t *first)
{
    AiStrBuf text = { 0 }; /* freed below */
    size_t at = 0, found = c->n;
    for (size_t i = 0; i < c->n && at <= row; i++) {
        ai_strbuf_clear(&text);
        put_head(c, i, &text);
        size_t head = line_breaks(&text, 0);
        ai_strbuf_clear(&text);
        ai_chat_block_text(c, i, &text);
        size_t last = at + line_breaks(&text, 0);
        if (folds(&c->blocks[i]) && row >= at + head && row <= last) {
            found = i;
            *first = at + head;
        }
        at = last;
    }
    ai_strbuf_free(&text);
    return found;
}
