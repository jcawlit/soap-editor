/* ai_overlay.c — files as the AI wants them. See ai_overlay.h. */
#include "ai_overlay.h"

#include <stdlib.h>
#include <string.h>

/* ---- the files ---------------------------------------------------------------------- */

static void free_staged(AiStaged *s)
{
    free(s->path);
    ai_strbuf_free(&s->base);
    ai_strbuf_free(&s->staged);
}

AiStaged *ai_overlay_find(const AiOverlay *o, const char *path)
{
    for (size_t i = 0; i < o->n; i++)
        if (strcmp(o->files[i].path, path) == 0)
            return &o->files[i];
    return NULL;
}

AiStaged *ai_overlay_add(AiOverlay *o, const char *path, const AiStrBuf *base, int is_new,
                         AiStrBuf *why)
{
    if (o->n == AI_STAGED_MAX) {
        ai_strbuf_printf(why, "%d files have edits waiting: the user must review some first",
                         AI_STAGED_MAX);
        return NULL;
    }
    if (o->n == o->cap) {
        size_t cap = o->cap ? o->cap * 2 : 8;
        AiStaged *p = realloc(o->files, cap * sizeof *p);
        if (!p) {
            ai_strbuf_puts(why, "out of memory");
            return NULL;
        }
        o->files = p;
        o->cap = cap;
    }
    AiStaged s = { .path = strdup(path), .is_new = is_new };
    ai_strbuf_add(&s.base, ai_strbuf_str(base), base->len);
    ai_strbuf_add(&s.staged, ai_strbuf_str(base), base->len);
    if (!s.path || s.base.oom || s.staged.oom) {
        free_staged(&s);
        ai_strbuf_puts(why, "out of memory");
        return NULL;
    }
    o->files[o->n] = s;
    return &o->files[o->n++];
}

void ai_overlay_drop(AiOverlay *o, AiStaged *s)
{
    size_t i = (size_t)(s - o->files);
    free_staged(s);
    memmove(s, s + 1, (o->n - i - 1) * sizeof *s);
    o->n--;
}

void ai_overlay_free(AiOverlay *o)
{
    for (size_t i = 0; i < o->n; i++)
        free_staged(&o->files[i]);
    free(o->files);
    *o = (AiOverlay){ 0 };
}

int ai_overlay_settled(const AiStaged *s)
{
    return s->base.len == s->staged.len &&
           memcmp(ai_strbuf_str(&s->base), ai_strbuf_str(&s->staged), s->base.len) == 0;
}

/* ---- editing ---------------------------------------------------------------------------- */

void ai_text_normalize(AiStrBuf *text)
{
    if (text->len && text->s[text->len - 1] != '\n')
        ai_strbuf_add(text, "\n", 1);
    if (text->len == 1) /* one empty line is how an empty file is edited */
        ai_strbuf_clear(text);
}

/* Knuth-Morris-Pratt: a plain search takes time n * plen on texts like
 * "aaaa...", and these come from a model. */
size_t ai_count_matches(const char *s, size_t n, const char *pat, size_t plen, size_t *first)
{
    size_t count = 0, k = 0;
    if (!plen || plen > n)
        return 0;
    size_t *back = malloc(plen * sizeof *back); /* freed below */
    if (!back)
        return (size_t)-1;
    back[0] = 0; /* [i]: how much of pat's start ends pat[0..i] */
    for (size_t i = 1; i < plen; i++) {
        while (k && pat[i] != pat[k])
            k = back[k - 1];
        k += pat[i] == pat[k];
        back[i] = k;
    }
    k = 0;
    for (size_t i = 0; i < n; i++) {
        while (k && (k == plen || s[i] != pat[k]))
            k = back[k - 1];
        k += s[i] == pat[k];
        if (k == plen && count++ == 0)
            *first = i + 1 - plen;
    }
    free(back);
    return count;
}

size_t ai_overlay_replace(AiStrBuf *text, const AiStrBuf *old, const AiStrBuf *fresh,
                          AiStrBuf *why)
{
    const char *s = ai_strbuf_str(text);
    size_t at = 0, line = 1;
    size_t n = ai_count_matches(s, text->len, ai_strbuf_str(old), old->len, &at);
    if (n == (size_t)-1) {
        ai_strbuf_puts(why, "out of memory");
    } else if (n == 0) {
        ai_strbuf_puts(why, "old_str is not in the file: read it again and copy the text exactly, "
                            "with its blanks");
        if (memchr(s, '\r', text->len) && !memchr(ai_strbuf_str(old), '\r', old->len))
            ai_strbuf_puts(why, " (its lines end with \\r\\n)");
    } else if (n > 1) {
        ai_strbuf_printf(why, "old_str is in the file %zu times: add lines around it until it is "
                              "there once", n);
    } else if (old->len == fresh->len && memcmp(old->s, fresh->s, old->len) == 0) {
        ai_strbuf_puts(why, "old_str and new_str are the same");
    } else if (text->len - old->len + fresh->len > AI_STAGED_BYTES) {
        ai_strbuf_puts(why, "the file would become too large");
    }
    if (why->len)
        return 0;
    AiStrBuf out = { 0 }; /* text takes it */
    ai_strbuf_add(&out, s, at);
    ai_strbuf_add(&out, ai_strbuf_str(fresh), fresh->len);
    ai_strbuf_add(&out, s + at + old->len, text->len - at - old->len);
    ai_text_normalize(&out);
    if (out.oom) {
        ai_strbuf_free(&out);
        ai_strbuf_puts(why, "out of memory");
        return 0;
    }
    for (size_t i = 0; i < at; i++)
        line += s[i] == '\n';
    ai_strbuf_free(text);
    *text = out;
    return line;
}
