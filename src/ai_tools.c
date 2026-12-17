/* ai_tools.c — the table of tools, their arguments. See
 * ai_tools.h. */
#include "ai_tools.h"

#include <stdlib.h>
#include <string.h>

#include "ai_brief.h"
#include "ai_json.h"
#include "ai_outline.h"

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

int ai_tool_memory(const AiToolEnv *env, const char *full, AiStrBuf *out)
{
    size_t len = 0;
    char *live = env->live ? env->live(env->ctx, full, &len) : NULL; /* freed below */
    if (live)
        ai_strbuf_add(out, live, len);
    free(live);
    return live != NULL;
}

int ai_tool_file(const AiToolEnv *env, const AiPath *p, AiStrBuf *out, AiStrBuf *why)
{
    if (!p->is_dir && ai_tool_memory(env, p->full, out))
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

/* One edit, from {"old_str": ..., "new_str": ...}. */
static int edit_args(Call *c, long obj, AiStrBuf *old, AiStrBuf *fresh, AiStrBuf *why)
{
    const AiJson *j = &c->args;
    if (ai_json_string(j, ai_json_get(j, obj, "old_str"), old) == 0 &&
        ai_json_string(j, ai_json_get(j, obj, "new_str"), fresh) == 0)
        return 1;
    ai_strbuf_puts(why, "each edit needs old_str and new_str, both strings");
    return -1;
}

/* AiEditFn: edits[i], or without edits the two arguments themselves. */
static int next_edit(void *ctx, size_t i, AiStrBuf *old, AiStrBuf *fresh, AiStrBuf *why)
{
    Call *c = ctx;
    long list = ai_json_get(&c->args, 0, "edits"), one = ai_json_at(&c->args, list, i);
    if (list < 0)
        return i ? 0 : edit_args(c, 0, old, fresh, why);
    if (one >= 0)
        return edit_args(c, one, old, fresh, why);
    if (i == 0)
        ai_strbuf_puts(why, "edits must be an array of {old_str, new_str}");
    return i ? 0 : -1;
}

typedef enum { EDIT, WRITE, DELETE } Change;

static void change_file(Call *c, Change how)
{
    AiStrBuf path = { 0 }, text = { 0 }, why = { 0 }; /* all freed below */
    AiPath p;
    int rc = arg(c, "path", 0, &path);
    ai_strbuf_add(&c->r->title, ai_strbuf_str(&path), path.len);
    if (rc == 0 && how == WRITE)
        rc = arg(c, "content", 0, &text);
    if (rc == 0 && (rc = path.oom || text.oom ? -1 : ai_fs_find(&c->fs, path.s, &p, &why)) == 0)
        rc = how == EDIT    ? ai_edit_file(c->env, &c->fs, &p, next_edit, c, c->r, &why)
             : how == WRITE ? ai_write_file(c->env, &c->fs, &p, &text, c->r, &why)
                            : ai_delete_file(c->env, &p, c->r, &why);
    if (rc < 0 && !c->r->failed)
        fail(c->r, why.len ? why.s : "out of memory");
    ai_strbuf_free(&path);
    ai_strbuf_free(&text);
    ai_strbuf_free(&why);
}

static void edit_file(Call *c) { change_file(c, EDIT); }
static void write_file(Call *c) { change_file(c, WRITE); }
static void delete_file(Call *c) { change_file(c, DELETE); }

static void run_cmd(Call *c)
{
    AiStrBuf cmd = { 0 }, why = { 0 }; /* both freed below */
    AiToolResult *r = c->r;
    if (arg(c, "cmd", 0, &cmd) == 0 && ai_exec_check(c->env, &c->fs, &cmd, r, &why) < 0)
        fail(r, why.len ? why.s : "out of memory");
    ai_strbuf_add_line(&r->title, ai_strbuf_str(&cmd), cmd.len, 200);
    ai_strbuf_free(&cmd);
    ai_strbuf_free(&why);
}

static void update_brief(Call *c)
{
    ai_brief_tool(c->env, &c->args, c->r);
    if (c->r->failed)
        fail(c->r, ai_strbuf_str(&c->r->brief));
}

/* ---- the table ----------------------------------------------------------------------------------- */

#define OBJECT(args) "{\"type\":\"object\",\"properties\":{" args INTENT "}"
#define STRING(name, help) "\"" name "\":{\"type\":\"string\",\"description\":\"" help "\"},"
#define WHOLE(name, help) "\"" name "\":{\"type\":\"integer\",\"description\":\"" help "\"},"
#define YESNO(name, help) "\"" name "\":{\"type\":\"boolean\",\"description\":\"" help "\"},"
#define INTENT "\"intent\":{\"type\":\"string\",\"description\":\"Why, for the user to read; " \
               "at most 80 characters\"}"
#define NEEDS(list) ",\"required\":[" list "]}"
#define LIST(name, help) "\"" name "\":{\"type\":\"array\",\"items\":{\"type\":\"string\"}," \
                         "\"description\":\"" help "\"},"
#define PATH STRING("path", "Relative to the project")
#define GLOB STRING("glob", "Which files: \\\"*.c\\\" (in any folder), \\\"src/**/*.h\\\", " \
                    "\\\"docs\\\" (all in that folder). No {a,b}. Leave it out for all files.")

enum { ALWAYS, IN_STAGE, IF_EXEC }; /* in RUN mode; if a command may run */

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
      "Edit a text file of the project: replace each old_str with its new_str, in order. Each "
      "old_str must be in the file exactly once, blanks included: copy it from read_file without "
      "the line numbers, with enough lines around it. If one does not fit, nothing is changed. "
      "The result is a diff with line numbers.",
      OBJECT(PATH "\"edits\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"properties\":{"
             "\"old_str\":{\"type\":\"string\",\"description\":\"The text to replace\"},"
             "\"new_str\":{\"type\":\"string\",\"description\":\"What comes in its place\"}},"
             "\"required\":[\"old_str\",\"new_str\"]}},")
      NEEDS("\"path\",\"edits\"") },
    { "write_file", IN_STAGE, write_file,
      "Make a new file, or replace all of one. To change a part of a file use edit_file.",
      OBJECT(PATH STRING("content", "The whole file")) NEEDS("\"path\",\"content\"") },
    { "delete_file", IN_STAGE, delete_file, "Delete a file of the project.",
      OBJECT(PATH) NEEDS("\"path\"") },
    { "run_cmd", IF_EXEC, run_cmd,
      "Run a command line with /bin/sh in the project's folder and get its output (stdout and "
      "stderr) and exit status. Pipes, &&, || and ; work; $VAR, $( ), backquotes and paths "
      "outside the project ask the user first. It has no input and 10 minutes. It sees your "
      "edits.",
      OBJECT(STRING("cmd", "For example: make test 2>&1 | tail -20")) NEEDS("\"cmd\"") },
    { "update_brief", ALWAYS, update_brief,
      "Write the Mission Brief: the task as the user launches it. Before the launch, set the "
      "title, write (where edits may go), run (the commands that check the work), budget, "
      "steps and map; each replaces what was there. Once the mission runs, mark steps with "
      "step_active, step_done or step_failed, and add map entries; the rest is the user's.",
      OBJECT(STRING("title", "One line")
             LIST("write", "Globs, as few as will do: \\\"src/ai_search.c\\\", \\\"tests/\\\", "
                           "\\\"docs/*.md\\\"")
             LIST("run", "Exact commands, which then run without asking: \\\"make\\\", "
                         "\\\"make test\\\"")
             STRING("budget", "Requests and tokens: \\\"20 steps, 60k tok\\\"")
             LIST("steps", "What to do, in order, without numbers")
             LIST("map", "Places that matter: \\\"src/a.c:22  what is there\\\"")
             WHOLE("step_active", "The step now worked on, from 1")
             WHOLE("step_done", "A step that is done, from 1")
             WHOLE("step_failed", "A step that cannot be done, from 1")) "}" },
};
#define NTOOLS (sizeof tools / sizeof tools[0])

static int available(size_t i, int stage, int exec)
{
    return tools[i].when == ALWAYS || (tools[i].when == IN_STAGE ? stage : exec);
}

int ai_tool_works(const char *name, int stage, int exec)
{
    for (size_t i = 0; stage && i < NTOOLS; i++)
        if (strcmp(tools[i].name, name) == 0)
            return tools[i].when != ALWAYS && available(i, stage, exec);
    return 0;
}

int ai_tools_exec(const AiConfig *conf, const AiBrief *brief, int stage)
{
    AiStrBuf list = { 0 }; /* freed below */
    if (conf)
        ai_policy_commands(conf, !stage, &list);
    int any = list.len > 0 || (conf && stage && brief && brief->run.len);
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
    ai_strbuf_printf(&why, "there is no such tool in %s mode, only", stage ? "RUN" : "SCOPE");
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
    int exec = ai_tools_exec(env->conf, env->brief, env->stage);
    *r = (AiToolResult){ 0 };
    while (i < NTOOLS && strcmp(tools[i].name, name) != 0)
        i++;
    if (i == NTOOLS || !available(i, env->stage, exec))
        no_such_tool(r, env->stage, exec);
    else if (ai_json_parse(&c.args, len ? args : "{}", len ? len : 2) < 0 ||
             !ai_json_is(&c.args, 0, AI_JSON_OBJECT))
        fail(r, "the arguments are not a complete JSON object");
    else if (ai_fs_init_copy(&c.fs, env->root, env->rules, &why) < 0)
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
    free(r->cmd);
    r->cmd = NULL;
}
