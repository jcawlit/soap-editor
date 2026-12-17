/* ai_search.c — search_grep and list_files: walks over the project. See
 * ai_tools.h. */
#include <stdlib.h>
#include <string.h>

#include "ai_match.h"
#include "ai_tools.h"

#define GREP_HITS 150
#define GREP_LINE 300
#define LIST_PATHS 500

typedef struct {
    const AiToolEnv *env;
    AiFs *fs;
    const char *glob;
    AiMatch *match;      /* NULL = list_files */
    int context, files_only;
    long max_depth;
    size_t hits, files, rows; /* rows: paths, or folders that stand for more */
    int full;
    AiStrBuf folder;     /* list_files: a folder that is too deep to list, */
    size_t below;        /* and how many files it has */
    AiStrBuf *out;
} Search;

/* ---- search_grep --------------------------------------------------------------------- */

/* "src/a.c:12: the line", or with a - for a line around a match. Of a very
 * long one the part around `at`. */
static void put_line(Search *s, const char *rel, size_t row, char mark, const char *line,
                     size_t n, size_t at)
{
    size_t from = n > GREP_LINE && at > GREP_LINE / 2 ? at - GREP_LINE / 2 : 0;
    ai_strbuf_printf(s->out, "%s%c%zu%c ", rel, mark, row, mark);
    ai_strbuf_add(s->out, line + from, n - from > GREP_LINE ? GREP_LINE : n - from);
    ai_strbuf_add(s->out, "\n", 1);
}

static size_t line_end(const AiStrBuf *t, size_t from)
{
    const char *nl = from < t->len ? memchr(t->s + from, '\n', t->len - from) : NULL;
    return nl ? (size_t)(nl - t->s) : t->len;
}

/* The lines before the match in `row`, which starts at `at`, if they were
 * not shown yet. `shown` is the last row that was. */
static void put_before(Search *s, const char *rel, const AiStrBuf *t, size_t at, size_t row,
                       size_t shown)
{
    size_t first = row;
    while (first > 1 && row - first < (size_t)s->context && first - 1 > shown) {
        at--; /* the line break */
        while (at && t->s[at - 1] != '\n')
            at--;
        first--;
    }
    if (s->context && s->hits && first > shown + 1)
        ai_strbuf_puts(s->out, "--\n");
    for (; first < row; first++) {
        size_t end = line_end(t, at);
        put_line(s, rel, first, '-', t->s + at, end - at, 0);
        at = end + 1;
    }
}

static void grep_text(Search *s, const char *rel, const AiStrBuf *t)
{
    size_t row = 1, shown = 0, last = 0, found = 0, at; /* last: the row of the last match */
    for (size_t i = 0; i < t->len; row++) {
        size_t end = line_end(t, i);
        if (ai_match_line(s->match, t->s + i, end - i, &at)) {
            if (s->files_only ? s->files == LIST_PATHS : s->hits == GREP_HITS) {
                s->full = 1;
                break;
            }
            if (!s->files_only) {
                put_before(s, rel, t, i, row, shown);
                put_line(s, rel, row, ':', t->s + i, end - i, at);
                shown = last = row;
            }
            s->hits++;
            found++;
        } else if (last && row - last <= (size_t)s->context) {
            put_line(s, rel, row, '-', t->s + i, end - i, 0);
            shown = row;
        }
        i = end + 1;
    }
    s->files += found > 0;
    if (found && s->files_only)
        ai_strbuf_printf(s->out, "%s (%zu)\n", rel, found);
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
    return s->full ? AI_WALK_STOP : s->hits > before ? AI_WALK_USED : AI_WALK_UNUSED;
}

/* ---- list_files ------------------------------------------------------------------------- */

/* The folder that stands for a path with more than `max` parts, or 0. */
static size_t too_deep(const char *rel, long max)
{
    long parts = 1;
    for (size_t i = 0; rel[i]; i++)
        if (rel[i] == '/' && parts++ == max)
            return i + 1;
    return 0;
}

static void put_folder(Search *s)
{
    if (s->below)
        ai_strbuf_printf(s->out, "%s (%zu file%s below)\n", ai_strbuf_str(&s->folder), s->below,
                         s->below == 1 ? "" : "s");
    s->below = 0;
    ai_strbuf_clear(&s->folder);
}

static AiWalk list_file(void *ctx, const char *rel, int dir, const char *name)
{
    Search *s = ctx;
    size_t deep = too_deep(rel, s->max_depth);
    (void)dir;
    (void)name;
    if (!ai_glob_path(s->glob, rel))
        return AI_WALK_UNUSED;
    if (deep && s->below && deep == s->folder.len && memcmp(rel, s->folder.s, deep) == 0) {
        s->below++;
        return AI_WALK_UNUSED;
    }
    put_folder(s);
    if (s->rows == LIST_PATHS) {
        s->full = 1;
        return AI_WALK_STOP;
    }
    s->rows++;
    if (deep) {
        ai_strbuf_add(&s->folder, rel, deep);
        s->below = 1;
        return AI_WALK_UNUSED;
    }
    ai_strbuf_printf(s->out, "%s\n", rel);
    s->files++;
    return AI_WALK_USED;
}

/* ---- both ----------------------------------------------------------------------------------- */

/* Files that only the overlay has: a walk over the disk does not meet them. */
static void staged_files(Search *s)
{
    const AiOverlay *o = s->env->overlay;
    for (size_t i = 0; o && i < o->n && !s->full; i++) {
        const AiStaged *f = &o->files[i];
        AiStrBuf why = { 0 }; /* freed below */
        AiPath p;
        if (f->is_new && ai_fs_find(s->fs, f->path, &p, &why) == 0 && !p.exists) {
            if (!s->match)
                list_file(s, f->path, -1, NULL);
            else if (ai_glob_path(s->glob, f->path))
                grep_text(s, f->path, &f->staged);
        }
        ai_strbuf_free(&why);
    }
}

int ai_search_grep(const AiToolEnv *env, AiFs *fs, const AiGrep *g, AiToolResult *r,
                   AiStrBuf *why)
{
    AiMatch m; /* freed below */
    Search s = { .env = env, .fs = fs, .glob = g->glob, .match = &m, .context = g->context,
                 .files_only = g->files_only, .out = &r->text };
    int rc = ai_match_init(&m, g->pattern, g->regex, g->fold, why);
    if (rc == 0) {
        int early = ai_fs_walk(fs, grep_file, &s);
        staged_files(&s);
        early |= s.full;
        ai_strbuf_printf(&r->text, "[%zu match%s in %zu file%s%s]", s.hits,
                         s.hits == 1 ? "" : "es", s.files, s.files == 1 ? "" : "s",
                         early ? "; stopped early: use a narrower pattern or glob, or files_only"
                               : "");
        ai_strbuf_printf(&r->brief, "%zu match%s%s", s.hits, s.hits == 1 ? "" : "es",
                         early ? ", stopped early" : "");
    }
    ai_match_free(&m);
    return rc;
}

void ai_search_files(const AiToolEnv *env, AiFs *fs, const char *glob, long max_depth,
                     AiToolResult *r)
{
    Search s = { .env = env, .fs = fs, .glob = glob, .max_depth = max_depth, .out = &r->text };
    int early = ai_fs_walk(fs, list_file, &s);
    staged_files(&s);
    size_t listed = s.files;
    put_folder(&s);
    early |= s.full;
    ai_strbuf_printf(&r->text, "[%zu file%s%s%s]", listed, listed == 1 ? "" : "s",
                     s.rows > listed ? "; folders with \"below\": raise max_depth, or use a glob" : "",
                     early ? "; stopped early: use a narrower glob" : "");
    ai_strbuf_printf(&r->brief, "%zu file%s%s", listed, listed == 1 ? "" : "s",
                     early ? ", stopped early" : "");
    r->text.oom |= s.folder.oom;
    ai_strbuf_free(&s.folder);
}
