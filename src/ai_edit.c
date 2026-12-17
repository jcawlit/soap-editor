/* ai_edit.c — edit_file: an edit goes into the overlay, where it waits for the
 * user's review. See ai_tools.h and ai_overlay.h. */
#include <string.h>

#include "ai_tools.h"

/* Files that decide what the AI may do: it must not stage edits to them. */
static int is_protected(const char *rel)
{
    static const char *const names[] = { ".aiignore", ".gitignore", ".soap-ai.conf" };
    const char *slash = strrchr(rel, '/'), *name = slash ? slash + 1 : rel;
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        if (strcmp(name, names[i]) == 0)
            return 1;
    return 0;
}

/* Would the review show this name as it is? It finds the file by it. */
static int shown_as_is(const char *rel)
{
    AiStrBuf clean = { 0 }; /* freed below */
    ai_strbuf_add_clean(&clean, rel, strlen(rel));
    int same = strcmp(ai_strbuf_str(&clean), rel) == 0;
    ai_strbuf_free(&clean);
    return same;
}

/* An empty old_str. Never over something that is there. */
static int new_file(const AiToolEnv *env, const AiPath *p, const AiStrBuf *fresh,
                    AiToolResult *r, AiStrBuf *why)
{
    AiStrBuf text = { 0 }, empty = { 0 }; /* text: freed below */
    if (p->exists || ai_tool_memory(env, p->rel, p->full, &text)) {
        ai_strbuf_puts(why, "the file exists already: old_str must be the text to replace");
    } else if (fresh->len > AI_STAGED_BYTES) {
        ai_strbuf_puts(why, "the file would become too large");
    } else {
        ai_strbuf_add(&text, ai_strbuf_str(fresh), fresh->len);
        ai_text_normalize(&text);
        if (!text.len)
            ai_strbuf_puts(why, "new_str is empty: a new file needs some text");
    }
    AiStaged *s = why->len || text.oom ? NULL : ai_overlay_add(env->overlay, p->rel, &empty, 1, why);
    if (!s) {
        ai_strbuf_free(&text);
        ai_strbuf_puts(why, why->len ? "" : "out of memory");
        return -1;
    }
    ai_strbuf_free(&s->staged);
    s->staged = text;
    ai_strbuf_printf(&r->text, "Staged the new file %s: it waits for the user's review.", p->rel);
    ai_strbuf_puts(&r->brief, "new file, staged");
    return 0;
}

int ai_edit_file(const AiToolEnv *env, const AiPath *p, const AiStrBuf *old,
                 const AiStrBuf *fresh, AiToolResult *r, AiStrBuf *why)
{
    if (is_protected(p->rel) || !shown_as_is(p->rel)) {
        ai_strbuf_puts(why, is_protected(p->rel) ? "only the user can edit this file"
                                                 : "this file's name has characters that cannot "
                                                   "be shown");
        return -1;
    }
    if (!old->len && !p->is_dir) {
        r->edited = new_file(env, p, fresh, r, why) == 0;
        return r->edited ? 0 : -1;
    }
    AiStaged *s = ai_overlay_find(env->overlay, p->rel);
    AiStrBuf base = { 0 }, text = { 0 }; /* both freed below */
    size_t line = 0;
    if (ai_tool_file(env, p, &text, why) == 0) {
        ai_text_normalize(&text);
        ai_strbuf_add(&base, ai_strbuf_str(&text), text.len);
        if (!text.oom && !base.oom)
            line = ai_overlay_replace(&text, old, fresh, why);
    }
    if (line && !s)
        s = ai_overlay_add(env->overlay, p->rel, &base, 0, why);
    if (line && s) {
        ai_strbuf_free(&s->staged);
        s->staged = text;
        text = (AiStrBuf){ 0 };
        r->edited = 1;
        if (ai_overlay_settled(s)) {
            ai_overlay_drop(env->overlay, s);
            ai_strbuf_printf(&r->text, "%s is as it was before your edits: nothing is left to "
                                       "review.", p->rel);
            ai_strbuf_puts(&r->brief, "back as it was");
        } else {
            ai_strbuf_printf(&r->text, "Staged in %s, line %zu: it waits for the user's review.",
                             p->rel, line);
            ai_strbuf_printf(&r->title, ":%zu", line);
            ai_strbuf_puts(&r->brief, "staged");
        }
    } else if (!why->len) {
        ai_strbuf_puts(why, "out of memory");
    }
    ai_strbuf_free(&base);
    ai_strbuf_free(&text);
    return r->edited ? 0 : -1;
}
