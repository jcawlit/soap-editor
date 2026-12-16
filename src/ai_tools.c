/* ai_tools.c — read_file, search_grep, list_files. See ai_tools.h. */
#include "ai_tools.h"

#include <stdlib.h>
#include <string.h>

#include "ai_json.h"

#define READ_LINES 400
#define READ_BYTES (32u << 10)
#define GREP_HITS 200
#define GREP_LINE 300
#define LIST_PATHS 1000
#define LINE_MAX_ARG 100000000 /* a line number above this is a mistake */

/* One running call. */
typedef struct {
    const AiToolEnv *env;
    AiFs fs;
    AiJson args;
    AiToolResult *r;
} Call;

static int fail(AiToolResult *r, const char *why)
{
    r->failed = 1;
    ai_strbuf_clear(&r->text);
    ai_strbuf_printf(&r->text, "Error: %s", why);
    ai_strbuf_clear(&r->brief);
    ai_strbuf_puts(&r->brief, why);
    return -1;
}

/* The string argument `key`. A missing one is an error unless `optional`. */
static int arg(Call *c, const char *key, int optional, AiStrBuf *out)
{
    long tok = ai_json_get(&c->args, 0, key);
    char why[64] = "missing argument: ";
    if (tok < 0 || ai_json_is(&c->args, tok, AI_JSON_NULL))
        return optional ? 0 : fail(c->r, strncat(why, key, 30));
    if (ai_json_string(&c->args, tok, out) < 0)
        return fail(c->r, "that argument must be a string");
    if (out->len && memchr(out->s, '\0', out->len))
        return fail(c->r, "an argument has a NUL character in it");
    return 0;
}

int ai_tool_file(const AiToolEnv *env, const AiPath *p, AiStrBuf *out, AiStrBuf *why)
{
    size_t len = 0;
    char *live = env->live && !p->is_dir ? env->live(env->ctx, p->full, &len) : NULL;
    if (live) {
        ai_strbuf_add(out, live, len);
        free(live);
        return 0;
    }
    if (!p->exists || p->is_dir) {
        ai_strbuf_puts(why, p->is_dir ? "it is a folder (list_files shows what is in it)"
                                      : "there is no such file");
        return -1;
    }
    return ai_fs_read(p, out, why);
}

/* ---- read_file ------------------------------------------------------------------------ */

/* Lines from..to (1-based) of `text`, at most READ_BYTES. Returns the last
 * one that was put out, and how many there are in *total. */
static long put_lines(const AiStrBuf *text, long from, long to, AiStrBuf *out, long *total)
{
    long row = 0, last = from - 1;
    int full = 0;
    size_t start = out->len;
    for (size_t i = 0; i < text->len;) {
        const char *nl = memchr(text->s + i, '\n', text->len - i);
        size_t end = nl ? (size_t)(nl - text->s) + 1 : text->len, n = end - i;
        row++;
        if (row >= from && row <= to && !full) {
            size_t room = READ_BYTES - (out->len - start);
            full = n > room;
            if (full && last < from) { /* one huge line: its start is better than nothing */
                ai_truncate(text->s + i, n, room, out);
                last = row;
            } else if (!full) {
                ai_strbuf_add(out, text->s + i, n);
                last = row;
            }
        }
        i = end;
    }
    *total = row;
    return last;
}

static void read_file(Call *c)
{
    AiStrBuf path = { 0 }, why = { 0 }, text = { 0 }, lines = { 0 }; /* all freed below */
    AiPath p;
    AiToolResult *r = c->r;
    long from = ai_json_long(&c->args, ai_json_get(&c->args, 0, "start_line"), 1), total;
    long to = ai_json_long(&c->args, ai_json_get(&c->args, 0, "end_line"), LINE_MAX_ARG);
    from = from < 1 ? 1 : from > LINE_MAX_ARG ? LINE_MAX_ARG : from;
    if (to > from + READ_LINES - 1)
        to = from + READ_LINES - 1;
    if (arg(c, "path", 0, &path) < 0)
        goto done;
    ai_strbuf_add(&r->title, ai_strbuf_str(&path), path.len);
    if (ai_fs_find(&c->fs, ai_strbuf_str(&path), &p, &why) < 0 ||
        ai_tool_file(c->env, &p, &text, &why) < 0) {
        fail(r, ai_strbuf_str(&why));
        goto done;
    }
    long last = put_lines(&text, from, to, &lines, &total);
    if (last < from) {
        ai_strbuf_printf(&r->text, "[%s has %ld lines: nothing at line %ld]", p.rel, total, from);
        ai_strbuf_printf(&r->brief, "%ld lines in all", total);
        goto done;
    }
    ai_strbuf_printf(&r->text, "[%s, lines %ld-%ld of %ld]\n", p.rel, from, last, total);
    ai_strbuf_add(&r->text, ai_strbuf_str(&lines), lines.len);
    ai_strbuf_printf(&r->title, ":%ld-%ld", from, last);
    ai_strbuf_printf(&r->brief, "%ld line%s", last - from + 1, last == from ? "" : "s");
done:
    r->text.oom |= text.oom || lines.oom;
    ai_strbuf_free(&path);
    ai_strbuf_free(&why);
    ai_strbuf_free(&text);
    ai_strbuf_free(&lines);
}

/* ---- search_grep, list_files ---------------------------------------------------------------- */

typedef struct {
    const AiToolEnv *env;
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

static AiWalk grep_file(void *ctx, const char *rel, int dir, const char *name)
{
    Search *s = ctx;
    if (!ai_glob_path(s->glob, rel))
        return AI_WALK_UNUSED;
    AiStrBuf full = { 0 }, text = { 0 }; /* both freed below */
    size_t len = 0, before = s->hits;
    ai_strbuf_printf(&full, "%s/%s", strcmp(s->env->root, "/") == 0 ? "" : s->env->root, rel);
    char *live = s->env->live && !full.oom ? s->env->live(s->env->ctx, full.s, &len) : NULL;
    if (live)
        ai_strbuf_add(&text, live, len);
    if (live || ai_fs_read_at(dir, name, &text) == 0)
        grep_text(s, rel, &text);
    free(live);
    ai_strbuf_free(&full);
    ai_strbuf_free(&text);
    s->files += s->hits > before;
    return s->full ? AI_WALK_STOP : s->hits > before ? AI_WALK_USED : AI_WALK_UNUSED;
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

static void search_grep(Call *c)
{
    AiStrBuf pat = { 0 }, glob = { 0 }; /* both freed below */
    AiToolResult *r = c->r;
    if (arg(c, "pattern", 0, &pat) < 0 || arg(c, "glob", 1, &glob) < 0) {
        ; /* the result says so */
    } else if (!pat.len || memchr(pat.s, '\n', pat.len)) {
        fail(r, pat.len ? "the pattern must be on one line" : "the pattern is empty");
    } else {
        Search s = { .env = c->env, .glob = ai_strbuf_str(&glob), .pat = pat.s, .plen = pat.len,
                     .out = &r->text };
        int early = ai_fs_walk(&c->fs, grep_file, &s) || s.full;
        ai_strbuf_printf(&r->text, "[%zu match%s in %zu file%s%s]", s.hits,
                         s.hits == 1 ? "" : "es", s.files, s.files == 1 ? "" : "s",
                         early ? "; stopped early: use a narrower pattern or glob" : "");
        ai_strbuf_printf(&r->brief, "%zu match%s%s", s.hits, s.hits == 1 ? "" : "es",
                         early ? ", stopped early" : "");
    }
    ai_strbuf_printf(&r->title, "\"%s\"%s%s", ai_strbuf_str(&pat), glob.len ? " " : "",
                     ai_strbuf_str(&glob));
    ai_strbuf_free(&pat);
    ai_strbuf_free(&glob);
}

static void list_files(Call *c)
{
    AiStrBuf glob = { 0 }; /* freed below */
    AiToolResult *r = c->r;
    if (arg(c, "glob", 1, &glob) == 0) {
        Search s = { .env = c->env, .glob = ai_strbuf_str(&glob), .out = &r->text };
        int early = ai_fs_walk(&c->fs, list_file, &s) || s.full;
        ai_strbuf_printf(&r->text, "[%zu file%s%s]", s.files, s.files == 1 ? "" : "s",
                         early ? "; stopped early: use a narrower glob" : "");
        ai_strbuf_printf(&r->brief, "%zu file%s%s", s.files, s.files == 1 ? "" : "s",
                         early ? ", stopped early" : "");
    }
    ai_strbuf_add(&r->title, ai_strbuf_str(&glob), glob.len);
    ai_strbuf_free(&glob);
}

/* ---- the table ----------------------------------------------------------------------------------- */

#define GLOB_HELP "Which files: \\\"*.c\\\" (in any folder), \\\"src/**/*.h\\\", \\\"docs\\\" " \
                  "(all in that folder). No {a,b}. Leave it out for all files."

static const struct {
    const char *name;
    void (*run)(Call *c);
    const char *help;   /* help and args go into JSON as they are: escape " and \ */
    const char *args;
} tools[] = {
    { "read_file", read_file,
      "Read a text file of the project, with the user's unsaved edits. At most 400 lines or "
      "32 KiB at a time; the first line of the result says which lines it has, and of how many.",
      "{\"type\":\"object\",\"properties\":{"
      "\"path\":{\"type\":\"string\",\"description\":\"Relative to the project\"},"
      "\"start_line\":{\"type\":\"integer\",\"description\":\"From 1; default 1\"},"
      "\"end_line\":{\"type\":\"integer\",\"description\":\"Included\"}},"
      "\"required\":[\"path\"]}" },
    { "search_grep", search_grep,
      "Find lines that contain a text, in all files of the project that are not ignored. The "
      "text is literal, not a regular expression, and upper and lower case differ.",
      "{\"type\":\"object\",\"properties\":{"
      "\"pattern\":{\"type\":\"string\",\"description\":\"Literal text, one line\"},"
      "\"glob\":{\"type\":\"string\",\"description\":\"" GLOB_HELP "\"}},"
      "\"required\":[\"pattern\"]}" },
    { "list_files", list_files,
      "List the files of the project that are not ignored.",
      "{\"type\":\"object\",\"properties\":{"
      "\"glob\":{\"type\":\"string\",\"description\":\"" GLOB_HELP "\"}}}" },
};
#define NTOOLS (sizeof tools / sizeof tools[0])

void ai_tools_json(AiStrBuf *out)
{
    for (size_t i = 0; i < NTOOLS; i++)
        ai_strbuf_printf(out, "%s{\"type\":\"function\",\"function\":{\"name\":\"%s\","
                              "\"description\":\"%s\",\"parameters\":%s}}",
                         i ? "," : "[", tools[i].name, tools[i].help, tools[i].args);
    ai_strbuf_puts(out, "]");
}

void ai_tool_run(const AiToolEnv *env, const char *name, const char *args, size_t len,
                 AiToolResult *r)
{
    Call c = { .env = env, .r = r };
    AiStrBuf why = { 0 }; /* freed below */
    size_t i = 0;
    *r = (AiToolResult){ 0 };
    while (i < NTOOLS && strcmp(tools[i].name, name) != 0)
        i++;
    if (i == NTOOLS)
        fail(r, "there is no such tool in PLAN mode, only read_file, search_grep, list_files");
    else if (ai_json_parse(&c.args, len ? args : "{}", len ? len : 2) < 0 ||
             !ai_json_is(&c.args, 0, AI_JSON_OBJECT))
        fail(r, "the arguments are not a complete JSON object");
    else if (ai_fs_init(&c.fs, env->root, &why) < 0)
        fail(r, ai_strbuf_str(&why));
    else
        tools[i].run(&c);
    if (c.fs.secrets.len && !r->failed)
        ai_strbuf_add(&r->secrets, c.fs.secrets.s, c.fs.secrets.len);
    if (r->text.oom)
        fail(r, "out of memory");
    ai_json_free(&c.args);
    ai_fs_free(&c.fs);
    ai_strbuf_free(&why);
}

void ai_tool_result_free(AiToolResult *r)
{
    ai_strbuf_free(&r->text);
    ai_strbuf_free(&r->title);
    ai_strbuf_free(&r->brief);
    ai_strbuf_free(&r->secrets);
}
