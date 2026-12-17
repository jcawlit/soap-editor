/* ai_search.c — search_grep and list_files: walks over the project. See
 * ai_tools.h. */
#include <stdlib.h>
#include <string.h>

#include "ai_tools.h"

#define GREP_HITS 200
#define GREP_LINE 300
#define LIST_PATHS 1000

typedef struct {
    const AiToolEnv *env;
    AiFs *fs;
    const char *glob, *pat;
    size_t plen, hits, files;
    int full;
    AiStrBuf *out;
} Search;

/* Where pat is in s[0..n), or NULL. */
static const char *find(const char *s, size_t n, const char *pat, size_t plen)
{
    while (n >= plen) {
        const char *p = memchr(s, pat[0], n - plen + 1);
        if (!p)
            return NULL;
        if (memcmp(p, pat, plen) == 0)
            return p;
        n -= (size_t)(p + 1 - s);
        s = p + 1;
    }
    return NULL;
}

static void grep_text(Search *s, const char *rel, const AiStrBuf *text)
{
    size_t row = 1, counted = 0;
    for (size_t i = 0; i < text->len;) {
        const char *hit = find(text->s + i, text->len - i, s->pat, s->plen);
        if (!hit)
            return;
        if (s->hits == GREP_HITS) {
            s->full = 1;
            return;
        }
        size_t at = (size_t)(hit - text->s), from = at;
        for (; counted < at; counted++)
            row += text->s[counted] == '\n';
        while (from && text->s[from - 1] != '\n')
            from--;
        const char *nl = memchr(hit, '\n', text->len - at);
        size_t end = nl ? (size_t)(nl - text->s) : text->len, show = end - from;
        ai_strbuf_printf(s->out, "%s:%zu: ", rel, row);
        if (show > GREP_LINE) { /* a very long line: around the match */
            from = at - from > GREP_LINE / 2 ? at - GREP_LINE / 2 : from;
            show = end - from > GREP_LINE ? GREP_LINE : end - from;
        }
        ai_strbuf_add(s->out, text->s + from, show);
        ai_strbuf_add(s->out, "\n", 1);
        s->hits++;
        i = end + 1; /* one result per line */
    }
}

static AiWalk searched(const Search *s, size_t hits_before)
{
    return s->full ? AI_WALK_STOP : s->hits > hits_before ? AI_WALK_USED : AI_WALK_UNUSED;
}

/* A file as ai_tool_file() gives it; what is only on the disk is read
 * through `dir`, which no link can redirect. */
static AiWalk grep_file(void *ctx, const char *rel, int dir, const char *name)
{
    Search *s = ctx;
    if (!ai_glob_path(s->glob, rel))
        return AI_WALK_UNUSED;
    AiStrBuf full = { 0 }, text = { 0 }; /* both freed below */
    size_t before = s->hits;
    ai_strbuf_printf(&full, "%s/%s", strcmp(s->env->root, "/") == 0 ? "" : s->env->root, rel);
    if ((!full.oom && ai_tool_memory(s->env, rel, full.s, &text)) ||
        ai_fs_read_at(dir, name, &text) == 0)
        grep_text(s, rel, &text);
    ai_strbuf_free(&full);
    ai_strbuf_free(&text);
    s->files += s->hits > before;
    return searched(s, before);
}

static AiWalk list_file(void *ctx, const char *rel, int dir, const char *name)
{
    Search *s = ctx;
    (void)dir;
    (void)name;
    if (!ai_glob_path(s->glob, rel))
        return AI_WALK_UNUSED;
    if (s->files == LIST_PATHS) {
        s->full = 1;
        return AI_WALK_STOP;
    }
    ai_strbuf_printf(s->out, "%s\n", rel);
    s->files++;
    return AI_WALK_USED;
}

/* Files that only the overlay has: a walk over the disk does not meet them. */
static void staged_files(Search *s)
{
    const AiOverlay *o = s->env->overlay;
    for (size_t i = 0; o && i < o->n && !s->full; i++) {
        const AiStaged *f = &o->files[i];
        AiStrBuf why = { 0 }; /* freed below */
        AiPath p;
        if (f->is_new && ai_fs_find(s->fs, f->path, &p, &why) == 0 && !p.exists) {
            size_t before = s->hits;
            if (!s->pat) {
                list_file(s, f->path, -1, NULL);
            } else if (ai_glob_path(s->glob, f->path)) {
                grep_text(s, f->path, &f->staged);
                s->files += s->hits > before;
            }
        }
        ai_strbuf_free(&why);
    }
}

void ai_search_grep(const AiToolEnv *env, AiFs *fs, const AiStrBuf *pat, const char *glob,
                    AiToolResult *r)
{
    Search s = { .env = env, .fs = fs, .glob = glob, .pat = pat->s, .plen = pat->len,
                 .out = &r->text };
    int early = ai_fs_walk(fs, grep_file, &s);
    staged_files(&s);
    early |= s.full;
    ai_strbuf_printf(&r->text, "[%zu match%s in %zu file%s%s]", s.hits, s.hits == 1 ? "" : "es",
                     s.files, s.files == 1 ? "" : "s",
                     early ? "; stopped early: use a narrower pattern or glob" : "");
    ai_strbuf_printf(&r->brief, "%zu match%s%s", s.hits, s.hits == 1 ? "" : "es",
                     early ? ", stopped early" : "");
}

void ai_search_files(const AiToolEnv *env, AiFs *fs, const char *glob, AiToolResult *r)
{
    Search s = { .env = env, .fs = fs, .glob = glob, .out = &r->text };
    int early = ai_fs_walk(fs, list_file, &s);
    staged_files(&s);
    early |= s.full;
    ai_strbuf_printf(&r->text, "[%zu file%s%s]", s.files, s.files == 1 ? "" : "s",
                     early ? "; stopped early: use a narrower glob" : "");
    ai_strbuf_printf(&r->brief, "%zu file%s%s", s.files, s.files == 1 ? "" : "s",
                     early ? ", stopped early" : "");
}
