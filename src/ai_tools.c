/* ai_tools.c — the table of tools, their arguments, and read_file. See
 * ai_tools.h. */
#include "ai_tools.h"

#include <stdlib.h>
#include <string.h>

#include "ai_json.h"
#include "runner.h"

#define READ_LINES 400
#define READ_BYTES (32u << 10)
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

int ai_tool_memory(const AiToolEnv *env, const char *rel, const char *full, AiStrBuf *out)
{
    const AiStaged *s = env->overlay ? ai_overlay_find(env->overlay, rel) : NULL;
    size_t len = 0;
    char *live = !s && env->live ? env->live(env->ctx, full, &len) : NULL; /* freed below */
    if (s)
        ai_strbuf_add(out, ai_strbuf_str(&s->staged), s->staged.len);
    else if (live)
        ai_strbuf_add(out, live, len);
    free(live);
    return s || live;
}

int ai_tool_file(const AiToolEnv *env, const AiPath *p, AiStrBuf *out, AiStrBuf *why)
{
    if (!p->is_dir && ai_tool_memory(env, p->rel, p->full, out))
        return 0;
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
    int staged = c->env->overlay && ai_overlay_find(c->env->overlay, p.rel);
    ai_strbuf_printf(&r->text, "[%s, lines %ld-%ld of %ld%s]\n", p.rel, from, last, total,
                     staged ? ", with your edits that the user has not accepted yet" : "");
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

/* ---- the other tools --------------------------------------------------------------------- */

static void search_grep(Call *c)
{
    AiStrBuf pat = { 0 }, glob = { 0 }; /* both freed below */
    AiToolResult *r = c->r;
    if (arg(c, "pattern", 0, &pat) < 0 || arg(c, "glob", 1, &glob) < 0)
        ; /* the result says so */
    else if (!pat.len || memchr(pat.s, '\n', pat.len))
        fail(r, pat.len ? "the pattern must be on one line" : "the pattern is empty");
    else
        ai_search_grep(c->env, &c->fs, &pat, ai_strbuf_str(&glob), r);
    ai_strbuf_printf(&r->title, "\"%s\"%s%s", ai_strbuf_str(&pat), glob.len ? " " : "",
                     ai_strbuf_str(&glob));
    ai_strbuf_free(&pat);
    ai_strbuf_free(&glob);
}

static void list_files(Call *c)
{
    AiStrBuf glob = { 0 }; /* freed below */
    if (arg(c, "glob", 1, &glob) == 0)
        ai_search_files(c->env, &c->fs, ai_strbuf_str(&glob), c->r);
    ai_strbuf_add(&c->r->title, ai_strbuf_str(&glob), glob.len);
    ai_strbuf_free(&glob);
}

static void edit_file(Call *c)
{
    AiStrBuf path = { 0 }, old = { 0 }, fresh = { 0 }, why = { 0 }; /* all freed below */
    AiPath p;
    int rc = arg(c, "path", 0, &path);
    ai_strbuf_add(&c->r->title, ai_strbuf_str(&path), path.len);
    if (rc == 0 && arg(c, "old_str", 0, &old) == 0 && arg(c, "new_str", 0, &fresh) == 0 &&
        (path.oom || old.oom || fresh.oom ||
         ai_fs_find(&c->fs, ai_strbuf_str(&path), &p, &why) < 0 ||
         ai_edit_file(c->env, &p, &old, &fresh, c->r, &why) < 0))
        fail(c->r, why.len ? why.s : "out of memory");
    ai_strbuf_free(&path);
    ai_strbuf_free(&old);
    ai_strbuf_free(&fresh);
    ai_strbuf_free(&why);
}

static void run_cmd(Call *c)
{
    AiStrBuf cmd = { 0 }, why = { 0 }; /* both freed below */
    AiToolResult *r = c->r;
    if (arg(c, "cmd", 0, &cmd) == 0 && ai_exec_check(c->env, &c->fs, &cmd, r, &why) < 0)
        fail(r, why.len ? why.s : "out of memory");
    if (r->argv)
        ai_policy_show((const char *const *)r->argv, &r->title);
    else
        ai_strbuf_add(&r->title, ai_strbuf_str(&cmd), cmd.len);
    ai_strbuf_free(&cmd);
    ai_strbuf_free(&why);
}

/* ---- the table ----------------------------------------------------------------------------------- */

#define GLOB_HELP "Which files: \\\"*.c\\\" (in any folder), \\\"src/**/*.h\\\", \\\"docs\\\" " \
                  "(all in that folder). No {a,b}. Leave it out for all files."

enum { ALWAYS, IN_STAGE, IF_EXEC }; /* in STAGE mode; if ai.conf lets a command run */

static const struct {
    const char *name;
    int when;
    void (*run)(Call *c);
    const char *help;   /* help and args go into JSON as they are: escape " and \ */
    const char *args;
} tools[] = {
    { "read_file", ALWAYS, read_file,
      "Read a text file of the project, with the user's unsaved edits. At most 400 lines or "
      "32 KiB at a time; the first line of the result says which lines it has, and of how many.",
      "{\"type\":\"object\",\"properties\":{"
      "\"path\":{\"type\":\"string\",\"description\":\"Relative to the project\"},"
      "\"start_line\":{\"type\":\"integer\",\"description\":\"From 1; default 1\"},"
      "\"end_line\":{\"type\":\"integer\",\"description\":\"Included\"}},"
      "\"required\":[\"path\"]}" },
    { "search_grep", ALWAYS, search_grep,
      "Find lines that contain a text, in all files of the project that are not ignored. The "
      "text is literal, not a regular expression, and upper and lower case differ.",
      "{\"type\":\"object\",\"properties\":{"
      "\"pattern\":{\"type\":\"string\",\"description\":\"Literal text, one line\"},"
      "\"glob\":{\"type\":\"string\",\"description\":\"" GLOB_HELP "\"}},"
      "\"required\":[\"pattern\"]}" },
    { "list_files", ALWAYS, list_files,
      "List the files of the project that are not ignored.",
      "{\"type\":\"object\",\"properties\":{"
      "\"glob\":{\"type\":\"string\",\"description\":\"" GLOB_HELP "\"}}}" },
    { "edit_file", IN_STAGE, edit_file,
      "Replace old_str with new_str in a text file of the project. old_str must be in the file "
      "exactly once, blanks included: copy it from read_file, with enough lines around it. An "
      "empty old_str makes a new file. The edit waits for the user's review: files on disk do "
      "not change, but read_file shows it.",
      "{\"type\":\"object\",\"properties\":{"
      "\"path\":{\"type\":\"string\",\"description\":\"Relative to the project\"},"
      "\"old_str\":{\"type\":\"string\",\"description\":\"The text to replace\"},"
      "\"new_str\":{\"type\":\"string\",\"description\":\"What comes in its place\"}},"
      "\"required\":[\"path\",\"old_str\",\"new_str\"]}" },
    { "run_cmd", IF_EXEC, run_cmd,
      "Run one program in the project's folder and get its output (stdout and stderr) and exit "
      "status. There is no shell: no pipes, redirections, ; or &&, and * and $NAME stay as "
      "they are. Quotes group words. It has no input and 10 minutes.",
      "{\"type\":\"object\",\"properties\":{"
      "\"cmd\":{\"type\":\"string\",\"description\":\"For example: git log --oneline -5\"}},"
      "\"required\":[\"cmd\"]}" },
};
#define NTOOLS (sizeof tools / sizeof tools[0])

static int available(size_t i, int stage, int exec)
{
    return tools[i].when == ALWAYS || (tools[i].when == IN_STAGE ? stage : exec);
}

int ai_tools_exec(const AiConfig *conf, int stage)
{
    AiStrBuf list = { 0 }; /* freed below */
    if (conf)
        ai_policy_commands(conf, !stage, &list);
    int any = list.len > 0;
    ai_strbuf_free(&list);
    return any;
}

void ai_tools_json(AiStrBuf *out, AiApi api, int stage, int exec)
{
    int claude = api == AI_API_ANTHROPIC;
    const char *sep = "[";
    for (size_t i = 0; i < NTOOLS; i++) {
        if (!available(i, stage, exec))
            continue;
        ai_strbuf_printf(out, "%s%s{\"name\":\"%s\",\"description\":\"%s\",\"%s\":%s}%s", sep,
                         claude ? "" : "{\"type\":\"function\",\"function\":", tools[i].name,
                         tools[i].help, claude ? "input_schema" : "parameters", tools[i].args,
                         claude ? "" : "}");
        sep = ",";
    }
    if (claude && !out->oom) { /* the server may keep all up to here */
        out->s[--out->len] = '\0';
        ai_strbuf_puts(out, ",\"cache_control\":{\"type\":\"ephemeral\"}}");
    }
    ai_strbuf_puts(out, "]");
}

static void no_such_tool(AiToolResult *r, int stage, int exec)
{
    AiStrBuf why = { 0 }; /* freed below */
    ai_strbuf_printf(&why, "there is no such tool in %s mode, only", stage ? "STAGE" : "PLAN");
    const char *sep = " ";
    for (size_t i = 0; i < NTOOLS; i++)
        if (available(i, stage, exec)) {
            ai_strbuf_printf(&why, "%s%s", sep, tools[i].name);
            sep = ", ";
        }
    fail(r, ai_strbuf_str(&why));
    ai_strbuf_free(&why);
}

void ai_tool_run(const AiToolEnv *env, const char *name, const char *args, size_t len,
                 AiToolResult *r)
{
    Call c = { .env = env, .r = r };
    AiStrBuf why = { 0 }; /* freed below */
    size_t i = 0;
    int exec = ai_tools_exec(env->conf, env->stage);
    *r = (AiToolResult){ 0 };
    while (i < NTOOLS && strcmp(tools[i].name, name) != 0)
        i++;
    if (i == NTOOLS || !available(i, env->stage, exec))
        no_such_tool(r, env->stage, exec);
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
    runner_free_args(r->argv);
    r->argv = NULL;
}
