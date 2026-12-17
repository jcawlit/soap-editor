/* ai_review_text.c — the AI's changes as a diff to read. See ai_review_text.h. */
#include "ai_review_text.h"

#include <string.h>

/* As ai_strbuf_add_clean(), but a \r can be seen: it can be all that changes. */
static void add_shown(AiStrBuf *out, const char *s, size_t len)
{
    for (size_t i = 0; i < len;) {
        const char *cr = memchr(s + i, '\r', len - i);
        size_t n = cr ? (size_t)(cr - s) - i : len - i;
        ai_strbuf_add_clean(out, s + i, n);
        ai_strbuf_puts(out, cr ? "␍" : "");
        i += n + (cr != NULL);
    }
}

/* A file's name on one line, as the diff has it. */
static void add_name(AiStrBuf *out, const AiChange *c)
{
    size_t from = out->len;
    ai_strbuf_add_clean(out, c->path, strlen(c->path));
    for (size_t i = from; i < out->len; i++)
        if (out->s[i] == '\n')
            out->s[i] = '?';
}

AiChange *ai_changes_at(const AiChanges *cs, const AiDiffPart *p)
{
    AiChange *found = NULL;
    size_t n = 0;
    for (size_t i = 0; i < cs->n; i++) {
        AiStrBuf name = { 0 }; /* freed below */
        add_name(&name, &cs->c[i]);
        if (name.len == p->path_len && memcmp(ai_strbuf_str(&name), p->path, name.len) == 0) {
            found = &cs->c[i];
            n++;
        }
        ai_strbuf_free(&name);
    }
    return n == 1 ? found : NULL;
}

int ai_change_hunks(const AiChange *c, AiStrBuf *base, AiStrBuf *now, AiHunks *hs)
{
    *hs = (AiHunks){ 0 };
    ai_strbuf_add(base, ai_strbuf_str(&c->base), c->base.len);
    ai_strbuf_add(now, ai_strbuf_str(&c->now), c->now.len);
    ai_text_whole(base);
    ai_text_whole(now);
    return base->oom || now->oom ? -1 : ai_diff_hunks(base, now, hs);
}

/* What the lines of the diff cannot say. NULL = nothing. */
static const char *note_on(const AiChange *c, const AiHunks *hs)
{
    if (c->gone)
        return "The file is deleted";
    if (c->opaque)
        return c->is_new ? "New, and no text" : "Changed, and no text";
    if (hs->n)
        return NULL;
    return c->is_new ? "New and empty" : "Only its mode, or the line break at its end, has changed";
}

/* Add one file's diff; how many places to review it has. */
static size_t draw_change(const AiChange *c, AiStrBuf *text)
{
    AiStrBuf base = { 0 }, now = { 0 }, name = { 0 }, all = { 0 }; /* all freed below */
    AiHunks hs; /* freed below */
    if (ai_change_hunks(c, &base, &now, &hs) < 0)
        text->oom = 1;
    const char *note = note_on(c, &hs);
    size_t n = hs.n;
    add_name(&name, c);
    ai_diff_text(ai_strbuf_str(&name), c->is_new, &base, &now, &hs, &all);
    const char *at = strstr(ai_strbuf_str(&all), "\n+++ "); /* the note goes behind this line */
    at = at ? strchr(at + 1, '\n') + 1 : ai_strbuf_str(&all);
    size_t head = (size_t)(at - ai_strbuf_str(&all));
    ai_strbuf_add(text, ai_strbuf_str(&all), head);
    if (note)
        ai_strbuf_printf(text, "\\ %s\n", note);
    ai_strbuf_add(text, at, all.len - head);
    text->oom |= all.oom || name.oom;
    ai_hunks_free(&hs);
    ai_strbuf_free(&base);
    ai_strbuf_free(&now);
    ai_strbuf_free(&name);
    ai_strbuf_free(&all);
    return n ? n : 1;
}

size_t ai_changes_text(const AiChanges *cs, AiStrBuf *out)
{
    AiStrBuf text = { 0 }; /* freed below */
    size_t places = 0;
    for (size_t i = 0; i < cs->n; i++)
        places += draw_change(&cs->c[i], &text);
    if (!cs->n)
        ai_strbuf_puts(&text, "No edits are waiting for your review.");
    else if (text.len)
        text.len--; /* a Buffer has no \n after its last line */
    add_shown(out, ai_strbuf_str(&text), text.len);
    out->oom |= text.oom;
    ai_strbuf_free(&text);
    return places;
}
