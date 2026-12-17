/* ai_tools.c — the table of tools, their arguments. See
 * ai_tools.h. */
#include "ai_tools.h"

#include <stdlib.h>
#include <string.h>

#include "ai_json.h"
#include "ai_outline.h"
#include "runner.h"

#define LINE_MAX_ARG 100000000 /* a line number above this is a mistake */
#define DEPTH_MAX 32
#define INTENT_MAX 80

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

/* An optional true or false; `otherwise` if it is not there. */
static int flag(const Call *c, const char *key, int otherwise)
{
    long tok = ai_json_get(&c->args, 0, key);
    return ai_json_is(&c->args, tok, AI_JSON_BOOL) ? c->args.s[c->args.toks[tok].start] == 't'
                                                  : otherwise;
}

/* An optional number, kept in from..to. */
static long number(const Call *c, const char *key, long otherwise, long from, long to)
{
    long n = ai_json_long(&c->args, ai_json_get(&c->args, 0, key), otherwise);
    return n < from ? from : n > to ? to : n;
}

/* ---- the tools ------------------------------------------------------------------------------ */

static void one_file(Call *c, int outline)
{
    AiStrBuf path = { 0 }, why = { 0 }; /* both freed below */
    int rc = arg(c, "path", 0, &path);
    const char *p = ai_strbuf_str(&path);
    long from = number(c, "start_line", 1, 1, LINE_MAX_ARG);
    long to = number(c, "end_line", LINE_MAX_ARG, 0, LINE_MAX_ARG);
    ai_strbuf_add(&c->r->title, p, path.len);
    if (rc == 0 && (outline ? ai_read_outline(c->env, &c->fs, p, c->r, &why)
                            : ai_read_lines(c->env, &c->fs, p, from, to, c->r, &why)) < 0)
        fail(c->r, why.len ? why.s : "out of memory");
    ai_strbuf_free(&path);
    ai_strbuf_free(&why);
}

static void read_file(Call *c) { one_file(c, 0); }
static void file_outline(Call *c) { one_file(c, 1); }

static void search_grep(Call *c)
{
    AiStrBuf pat = { 0 }, glob = { 0 }, why = { 0 }; /* all freed below */
    AiToolResult *r = c->r;
    if (arg(c, "pattern", 0, &pat) == 0 && arg(c, "glob", 1, &glob) == 0) {
        AiGrep g = { .pattern = &pat, .glob = ai_strbuf_str(&glob), .regex = flag(c, "regex", 0),
                     .fold = flag(c, "ignore_case", -1), .files_only = flag(c, "files_only", 0),
                     .context = (int)number(c, "context", 0, 0, 5) };
        if (ai_search_grep(c->env, &c->fs, &g, r, &why) < 0)
            fail(r, why.len ? why.s : "out of memory");
        ai_strbuf_printf(&r->title, g.regex ? "/%s/%s%s" : "\"%s\"%s%s", ai_strbuf_str(&pat),
                         glob.len ? " " : "", g.glob);
    }
    ai_strbuf_free(&pat);
    ai_strbuf_free(&glob);
    ai_strbuf_free(&why);
}

static void list_files(Call *c)
{
    AiStrBuf glob = { 0 }; /* freed below */
    if (arg(c, "glob", 1, &glob) == 0) /* with a glob it is clear what is wanted */
        ai_search_files(c->env, &c->fs, ai_strbuf_str(&glob),
                        number(c, "max_depth", glob.len ? DEPTH_MAX : 4, 1, DEPTH_MAX), c->r);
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

#define OBJECT(args) "{\"type\":\"object\",\"properties\":{" args INTENT "}"
#define STRING(name, help) "\"" name "\":{\"type\":\"string\",\"description\":\"" help "\"},"
#define WHOLE(name, help) "\"" name "\":{\"type\":\"integer\",\"description\":\"" help "\"},"
#define YESNO(name, help) "\"" name "\":{\"type\":\"boolean\",\"description\":\"" help "\"},"
#define INTENT "\"intent\":{\"type\":\"string\",\"description\":\"Why, for the user to read; " \
               "at most 80 characters\"}"
#define NEEDS(list) ",\"required\":[" list "]}"
#define PATH STRING("path", "Relative to the project")
#define GLOB STRING("glob", "Which files: \\\"*.c\\\" (in any folder), \\\"src/**/*.h\\\", " \
                    "\\\"docs\\\" (all in that folder). No {a,b}. Leave it out for all files.")

enum { ALWAYS, IN_STAGE, IF_EXEC }; /* in STAGE mode; if ai.conf lets a command run */

static const struct {
    const char *name;
    int when;
    void (*run)(Call *c);
    const char *help;   /* help and args go into JSON as they are: escape " and \ */
    const char *args;
} tools[] = {
    { "read_file", ALWAYS, read_file,
      "Read a text file of the project, with the user's unsaved edits. At most 300 lines or "
      "24 KiB at a time. The first line of the result says which lines it has, and of how many; "
      "each line then starts with its number and \\\" | \\\", which are not in the file.",
      OBJECT(PATH WHOLE("start_line", "From 1; default 1") WHOLE("end_line", "Included"))
      NEEDS("\"path\"") },
    { "file_outline", ALWAYS, file_outline,
      "What a source file defines, with line numbers: functions, types, classes, headings. For "
      AI_OUTLINE_LANGUAGES ". Much shorter than the file: use it before read_file.",
      OBJECT(PATH) NEEDS("\"path\"") },
    { "search_grep", ALWAYS, search_grep,
      "Find lines in all files of the project that are not ignored. At most 150 matches. With "
      "files_only you get the files and how many matches each has: a cheap way to start.",
      OBJECT(STRING("pattern", "One line; literal text unless regex is true")
             YESNO("regex", "It is a POSIX extended regular expression; default false")
             YESNO("ignore_case", "Default: true if the pattern has no upper case letter")
             WHOLE("context", "Lines to show around each match, 0 to 5; default 0")
             YESNO("files_only", "Only the files and their number of matches; default false")
             GLOB) NEEDS("\"pattern\"") },
    { "list_files", ALWAYS, list_files,
      "List the files of the project that are not ignored, at most 500.",
      OBJECT(GLOB WHOLE("max_depth", "Folders below this are only counted; default 4, "
                                     "no limit with a glob")) "}" },
    { "edit_file", IN_STAGE, edit_file,
      "Replace old_str with new_str in a text file of the project. old_str must be in the file "
      "exactly once, blanks included: copy it from read_file without the line numbers, with "
      "enough lines around it. An empty old_str makes a new file. The edit waits for the user's "
      "review: files on disk do not change, but read_file shows it.",
      OBJECT(PATH STRING("old_str", "The text to replace")
             STRING("new_str", "What comes in its place"))
      NEEDS("\"path\",\"old_str\",\"new_str\"") },
    { "run_cmd", IF_EXEC, run_cmd,
      "Run one program in the project's folder and get its output (stdout and stderr) and exit "
      "status. There is no shell: no pipes, redirections, ; or &&, and * and $NAME stay as "
      "they are. Quotes group words. It has no input and 10 minutes.",
      OBJECT(STRING("cmd", "For example: git log --oneline -5")) NEEDS("\"cmd\"") },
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
    AiStrBuf intent = { 0 }; /* freed below; nothing depends on it */
    ai_json_string(&c.args, ai_json_get(&c.args, 0, "intent"), &intent);
    ai_strbuf_add_line(&r->intent, ai_strbuf_str(&intent), intent.len, INTENT_MAX);
    ai_strbuf_free(&intent);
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
    ai_strbuf_free(&r->intent);
    runner_free_args(r->argv);
    r->argv = NULL;
}
