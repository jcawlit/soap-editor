/* ai_mention.c — between the editor and what is pinned: looks up @mentions,
 * copies a selection or a terminal, reads pinned files. See ai.h. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"
#include "editor_term.h"

#define TERMS_MAX (LAYOUT_MAX_PANES * LAYOUT_MAX_WORKSPACES)

/* ---- open files --------------------------------------------------------------------------- */

void ai_buffer_text(const Buffer *b, AiStrBuf *out)
{
    if (b->nlines == 1 && !b->lines[0].len)
        return;
    for (size_t i = 0; i < b->nlines; i++) {
        ai_strbuf_add(out, b->lines[i].s, b->lines[i].len);
        ai_strbuf_add(out, "\n", 1);
    }
}

/* AiToolEnv.live: a file with unsaved edits. What has none is read from the
 * disk, where another program may have changed it. */
static char *live_text(void *ctx, const char *full, size_t *len)
{
    const SoapEditor *ed = ctx;
    const Buffer *b = layout_find_buffer(&ed->layout, full);
    AiStrBuf text = { 0 }; /* the caller gets it */
    if (!b || !b->dirty || b->kind != BUF_FILE)
        return NULL;
    ai_buffer_text(b, &text);
    ai_strbuf_add(&text, "", 0);
    if (text.oom || ai_strbuf_reserve(&text, 1) < 0) {
        ai_strbuf_free(&text);
        return NULL;
    }
    *len = text.len;
    return text.s;
}

/* The user's own files, for what the user pins. */
static AiToolEnv user_env(SoapEditor *ed)
{
    return (AiToolEnv){ .root = ed->ai->root, .live = live_text, .ctx = ed, .conf = &ed->ai->conf };
}

AiToolEnv ai_tool_env(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiToolEnv env = user_env(ed);
    env.work = &ai->work;
    env.stage = ai->mode == AI_STAGE;
    env.brief = env.stage ? &ai->brief : NULL;
    if (ai->work.kind == AI_WT_GIT) { /* its own files: none of them is open here */
        env.root = ai->work.root;
        env.rules = ai->root;
        env.live = NULL;
    }
    return env;
}

/* ---- pinning ---------------------------------------------------------------------------------- */

static int pin(SoapEditor *ed, int is_file, const char *name, const char *where,
               const char *text, size_t len)
{
    AiContext *c = &ed->ai->pins;
    AiStrBuf cut = { 0 }; /* freed below */
    ai_truncate(text, len, AI_PIN_BYTES, &cut);
    int rc = cut.oom ? -1 : ai_context_add(c, is_file, name, where, ai_strbuf_str(&cut), cut.len);
    ai_strbuf_free(&cut);
    if (rc < 0 && c->n == AI_PINS_MAX)
        editor_error(ed, "%d pinned items is the most: gac lists them, dd drops one", AI_PINS_MAX);
    else if (rc < 0)
        editor_error(ed, "Out of memory");
    return rc;
}

static int pin_file(SoapEditor *ed, const char *path)
{
    AiToolEnv env = ai_tool_env(ed);
    AiStrBuf why = { 0 }, text = { 0 }, name = { 0 }; /* all freed below */
    AiFs fs;
    AiPath p = { 0 };
    int rc = ai_fs_init(&fs, env.root, &why);
    int found = rc == 0 && ai_fs_find(&fs, path, &p, &why) == 0;
    rc = found ? ai_tool_file(&env, &p, &text, &why) : -1;
    if (rc < 0 && found && !p.exists && !strpbrk(path, "/.")) {
        rc = 0; /* "@alice": only a word */
    } else if (rc < 0) {
        const char *slash = strrchr(env.root, '/');
        editor_error(ed, "@%s: %s  ·  paths start in %s/; `@...` is plain text", path,
                     ai_strbuf_str(&why), slash ? slash + 1 : "");
    } else {
        ai_strbuf_printf(&name, "@%s", p.rel);
        rc = pin(ed, 1, ai_strbuf_str(&name), p.rel, ai_strbuf_str(&text), text.len);
    }
    ai_fs_free(&fs);
    ai_strbuf_free(&why);
    ai_strbuf_free(&text);
    ai_strbuf_free(&name);
    return rc;
}

/* The tool output on screen here, else in another workspace. */
static const Buffer *find_output(const SoapEditor *ed)
{
    const Layout *L = &ed->layout;
    for (size_t k = 0; k < L->nws; k++) {
        const Workspace *w = &L->ws[(L->active + k) % L->nws];
        for (size_t i = 0; i < w->npanes; i++)
            if (w->panes[i].view.buf && w->panes[i].view.buf->kind == BUF_OUTPUT)
                return w->panes[i].view.buf;
    }
    return NULL;
}

static int pin_output(SoapEditor *ed)
{
    const Buffer *b = find_output(ed);
    if (!b) {
        editor_error(ed, "@output: no window has output (:make, :grep, :! open one)");
        return -1;
    }
    size_t len;
    char *s = buffer_get_range(b, (Pos){ 0, 0 },
                               (Pos){ b->nlines - 1, b->lines[b->nlines - 1].len }, &len);
    int rc = s ? pin(ed, 0, "@output", b->path ? b->path : "output", s, len) : -1;
    if (!s)
        editor_error(ed, "Out of memory");
    free(s);
    return rc;
}

/* The focused terminal, else the one that printed something last. */
static int pin_term(SoapEditor *ed)
{
    TermPane *all[TERMS_MAX], *t = editor_term(ed);
    size_t n = editor_terms(ed, all, TERMS_MAX), len;
    for (size_t i = 0; !t && i < n; i++)
        t = all[i];
    for (size_t i = 0; t != editor_term(ed) && i < n; i++)
        if (all[i]->last_output > t->last_output)
            t = all[i];
    if (!t) {
        editor_error(ed, "@term: no terminal is open (Ctrl+t opens one)");
        return -1;
    }
    char title[128], *s = editor_term_text(t, &len);
    termpane_title(t, title, sizeof title);
    int rc = s ? pin(ed, 0, "@term", title, s, len) : -1;
    if (!s)
        editor_error(ed, "Out of memory");
    free(s);
    return rc;
}

static int pin_mention(SoapEditor *ed, const AiMention *m)
{
    char name[AI_PATH_MAX + 1];
    if (m->len >= AI_PATH_MAX) {
        editor_error(ed, "@...: the path is too long");
        return -1;
    }
    snprintf(name, sizeof name, "%s%.*s", m->kind == '#' ? "#" : "", (int)m->len, m->s);
    if (m->kind == '#') {
        if (ai_context_find(&ed->ai->pins, name))
            return 0;
        editor_error(ed, "%s: nothing is pinned as that (select text, then :ai)", name);
        return -1;
    }
    return strcmp(name, "output") == 0 ? pin_output(ed)
           : strcmp(name, "term") == 0 ? pin_term(ed) : pin_file(ed, name);
}

int ai_pin_mentions(SoapEditor *ed, const char *text, size_t len, AiContext *before)
{
    AiContext *pins = &ed->ai->pins;
    AiMention m;
    int rc = 0;
    if (ai_context_copy(before, pins) < 0) {
        editor_error(ed, "Out of memory");
        return -1;
    }
    for (size_t at = 0; rc == 0 && ai_mention_next(text, len, &at, &m);)
        rc = pin_mention(ed, &m);
    if (rc < 0)
        ai_unpin(ed, before);
    else
        ai_ui_drawer_refresh(ed);
    return rc;
}

void ai_unpin(SoapEditor *ed, AiContext *before)
{
    ai_context_free(&ed->ai->pins);
    ed->ai->pins = *before;
    *before = (AiContext){ 0 };
    ai_ui_drawer_refresh(ed);
}

/* ---- a selection ---------------------------------------------------------------------------------- */

char *ai_selection(SoapEditor *ed, size_t *len, char *where, size_t cap)
{
    Pos from, to;
    const Buffer *b = editor_buf(ed);
    int linewise = editor_visual_range(ed, &from, &to);
    if (linewise < 0)
        return NULL;
    if (linewise)
        to.col = buffer_line(b, to.row)->len;
    size_t last = to.col || to.row == from.row ? to.row : to.row - 1;
    snprintf(where, cap, "%s:%zu-%zu", editor_display_path(ed, b->path), from.row + 1, last + 1);
    char *s = buffer_get_range(b, from, to, len);
    if (!s)
        editor_error(ed, "Out of memory");
    return s;
}

int ai_pin_selection(SoapEditor *ed, const char *text, size_t len, const char *where)
{
    char name[32] = "#selection", mention[40];
    for (int i = 2; ai_context_find(&ed->ai->pins, name); i++)
        snprintf(name, sizeof name, "#selection%d", i);
    if (pin(ed, 0, name, where, text, len) < 0)
        return -1;
    ai_ui_drawer_refresh(ed);
    snprintf(mention, sizeof mention, "%s ", name);
    if (ai_ui_add_to_prompt(ed, mention, strlen(mention)) == 0)
        return 0;
    editor_error(ed, "Out of memory");
    return -1;
}

/* ---- for a request ------------------------------------------------------------------------------------ */

/* One item, if the model does not have it as it is now. */
static void put_pin(AiPin *p, const char *title, const AiStrBuf *text, AiStrBuf *out)
{
    AiStrBuf head = { 0 }; /* freed below */
    int again = p->sent != 0;
    p->bytes = text->len;
    if (ai_context_due(p, ai_strbuf_str(text), text->len)) {
        ai_strbuf_printf(&head, "%s%s", title, again ? " (it has changed: this is how it is now)"
                                                     : "");
        ai_context_put(out, ai_strbuf_str(&head), ai_strbuf_str(text), text->len);
    }
    out->oom |= head.oom;
    ai_strbuf_free(&head);
}

/* Read a pinned file now. It may have been blocked or deleted since: then
 * the model is told so instead. 1 = blocked, though it was sent before. */
static int put_file(SoapEditor *ed, AiFs *fs, AiPin *p, AiStrBuf *out)
{
    AiToolEnv env = user_env(ed);
    AiStrBuf why = { 0 }, text = { 0 }, cut = { 0 }; /* all freed below */
    AiPath at;
    const char *path = ai_strbuf_str(&p->where);
    int found = ai_fs_find(fs, path, &at, &why) == 0, blocked = !found && p->sent;
    if (!found || ai_tool_file(&env, &at, &text, &why) < 0)
        ai_strbuf_printf(&cut, "[Not available: %s]", ai_strbuf_str(&why));
    else
        ai_truncate(ai_strbuf_str(&text), text.len, AI_PIN_BYTES, &cut);
    put_pin(p, path, &cut, out);
    out->oom |= text.oom || cut.oom;
    ai_strbuf_free(&why);
    ai_strbuf_free(&text);
    ai_strbuf_free(&cut);
    return blocked;
}

/* The Plan: in STAGE mode, as that is what it is for; in PLAN only if the
 * user changed it, since the model knows what it wrote. */
static void put_plan(AiSession *ai, AiStrBuf *out)
{
    const Buffer *b = ai->plan;
    size_t len;
    int edited = b->edits != ai->plan_edits;
    if ((!edited && ai->mode == AI_PLAN) || (b->nlines == 1 && !b->lines[0].len))
        return;
    char *s = buffer_get_range(b, (Pos){ 0, 0 },
                               (Pos){ b->nlines - 1, b->lines[b->nlines - 1].len }, &len);
    unsigned long long h = s ? ai_hash(AI_HASH_START, s, len) : 0;
    if (s && h != ai->plan_sent)
        ai_context_put(out, edited ? "The plan, as the user edited it" : "The plan", s, len);
    ai->plan_sent = h;
    out->oom |= !s;
    free(s);
}

/* 1 = something sent before may not be sent any more. */
static int put_pins(SoapEditor *ed, AiFs *fs, AiStrBuf *out)
{
    int blocked = 0;
    for (size_t i = 0; i < ed->ai->pins.n; i++) {
        AiPin *p = &ed->ai->pins.pins[i];
        AiStrBuf title = { 0 }; /* freed below */
        ai_strbuf_printf(&title, "%s: %s", ai_strbuf_str(&p->name), ai_strbuf_str(&p->where));
        if (p->is_file)
            blocked |= put_file(ed, fs, p, out);
        else
            put_pin(p, ai_strbuf_str(&title), &p->text, out);
        ai_strbuf_free(&title);
    }
    return blocked;
}

void ai_pins_withdraw(AiSession *ai)
{
    ai_chat_unpin(&ai->chat);
    ai_context_forget(&ai->pins);
    ai->plan_sent = 0;
    ai->withdrawn++;
}

int ai_context_text(SoapEditor *ed, AiStrBuf *out)
{
    AiSession *ai = ed->ai;
    AiStrBuf why = { 0 }, items = { 0 }; /* both freed below */
    AiFs fs;
    int rc = ai_fs_init(&fs, ai->root, &why);
    if (rc == 0 && put_pins(ed, &fs, &items)) {
        ai_pins_withdraw(ai);
        ai_strbuf_clear(&items);
        put_pins(ed, &fs, &items); /* all of them once more, as they are now */
    }
    if (rc < 0 && ai->pins.n == 0)
        rc = 0; /* a broken .gitignore only matters for files */
    if (rc < 0)
        editor_error(ed, "%s", ai_strbuf_str(&why));
    ai_allowed_secrets(ed, &fs.secrets);
    put_plan(ai, &items);
    if (items.len) {
        ai_strbuf_puts(out, out->len ? "\n\n" : "");
        ai_context_intro(out);
        ai_strbuf_add(out, items.s, items.len);
    }
    out->oom |= items.oom;
    ai_fs_free(&fs);
    ai_strbuf_free(&why);
    ai_strbuf_free(&items);
    return rc;
}
