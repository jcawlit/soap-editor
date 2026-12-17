/* ai_tools.h — what the model can do: the tools, and their results.
 *
 * A tool gets its arguments as JSON from the model and answers with text. It
 * reads and writes only through ai_fs.h, below `root`: the AI's worktree once
 * there is one (ai_worktree.h). run_cmd only checks a command: ai_run.c runs
 * it, perhaps after asking the user. An error is a result too: the model reads it
 * and goes on. To add a tool: a function and a row in tools[] in ai_tools.c.
 */
#ifndef SOAP_AI_TOOLS_H
#define SOAP_AI_TOOLS_H

#include "ai_fs.h"
#include "ai_json.h"
#include "ai_worktree.h"

#define AI_RESULT_MAX (25u << 10) /* bytes of a result that are sent: all read_file gives */

typedef struct {
    const char *root;  /* the project's real path, or its copy in the worktree */
    const char *rules; /* with a copy: the user's own project, whose ignore files count */
    /* The text of a file that is open in the editor, as :w would write it:
     * malloc'd, or NULL if it is not open. Unsaved edits count. */
    char *(*live)(void *ctx, const char *full, size_t *len);
    void *ctx;
    AiWorktree *work;   /* where edits go; may be NULL without `stage` */
    int stage;          /* RUN mode: edit_file and the like are there too */
    const AiConfig *conf; /* which commands may run; NULL = none */
    const struct AiBrief *brief; /* RUN mode: the scope of edits and commands; may be NULL */
    struct AiBrief *mission;     /* what update_brief changes; NULL = no such tool */
} AiToolEnv;

typedef struct {
    AiStrBuf text;    /* all of it; ai_truncate() makes it fit */
    AiStrBuf title;   /* what it was asked: "src/main.c:1-80" */
    AiStrBuf brief;   /* how it went: "80 lines", "blocked by .env*" */
    AiStrBuf secrets; /* as in AiFs */
    AiStrBuf intent;  /* why, in the model's words; on one line, may be empty */
    int failed;
    int edited;       /* a file has changed */
    size_t most;      /* bytes of `text` that are sent; 0 = AI_RESULT_MAX */
    char *cmd;        /* run_cmd: this line is to be run by sh, and `text` is empty; owned */
    const char *asks; /* ...after asking the user; why */
    int scopable;     /* ...only because it is not in the mission's run scope */
    int briefed;      /* update_brief changed env->mission */
} AiToolResult;

/* Run a call. Always fills in a result; free it. */
void ai_tool_run(const AiToolEnv *env, const char *name, const char *args, size_t len,
                 AiToolResult *r);
void ai_tool_result_free(AiToolResult *r);
/* The request's "tools": a JSON array. `exec`: some command may run. */
void ai_tools_json(AiStrBuf *out, AiApi api, int stage, int exec);
/* May any command run? In RUN mode (`stage`) the Brief's run entries count. */
int ai_tools_exec(const AiConfig *conf, const struct AiBrief *brief, int stage);
/* Does this tool need a place to work in (ai_worktree_open())? */
int ai_tool_works(const char *name, int stage, int exec);

/* A whole file that was found, as the model is to see it: as open in the
 * editor, with unsaved edits, else from the disk. 0 or -1. */
int ai_tool_file(const AiToolEnv *env, const AiPath *p, AiStrBuf *out, AiStrBuf *why);
/* The first of these. 1, or 0 = only the disk has it. */
int ai_tool_memory(const AiToolEnv *env, const char *full, AiStrBuf *out);

/* ---- ai_read.c, ai_search.c, ai_edit.c, ai_exec.c: what the tools do; ai_tools.c reads
 * their arguments. 0, or -1 + why ---- */

int ai_read_lines(const AiToolEnv *env, AiFs *fs, const char *path, long from, long to,
                  AiToolResult *r, AiStrBuf *why);
int ai_read_outline(const AiToolEnv *env, AiFs *fs, const char *path, AiToolResult *r,
                    AiStrBuf *why);

typedef struct {
    const AiStrBuf *pattern;
    const char *glob;
    int regex, files_only, context;
    int fold; /* 1, 0, or -1 = only if the pattern has no upper case letter */
} AiGrep;
int ai_search_grep(const AiToolEnv *env, AiFs *fs, const AiGrep *g, AiToolResult *r,
                   AiStrBuf *why);
void ai_search_files(const AiToolEnv *env, AiFs *fs, const char *glob, long max_depth,
                     AiToolResult *r);
/* All edits or none: `next` gives them one by one, 1, 0 at the end, or -1 + why. */
typedef int (*AiEditFn)(void *ctx, size_t i, AiStrBuf *old, AiStrBuf *fresh, AiStrBuf *why);
int ai_edit_file(const AiToolEnv *env, const AiFs *fs, const AiPath *p, AiEditFn next, void *ctx,
                 AiToolResult *r, AiStrBuf *why);
int ai_write_file(const AiToolEnv *env, const AiFs *fs, const AiPath *p, const AiStrBuf *text,
                  AiToolResult *r, AiStrBuf *why);
int ai_delete_file(const AiToolEnv *env, const AiPath *p, AiToolResult *r, AiStrBuf *why);
/* update_brief: change env->mission. r->failed and r->brief say why not. */
void ai_brief_tool(const AiToolEnv *env, const AiJson *args, AiToolResult *r);
/* Check a command line: r->cmd, r->asks, r->scopable. 0, or -1 + why. */
int ai_exec_check(const AiToolEnv *env, AiFs *fs, const AiStrBuf *cmd, AiToolResult *r,
                  AiStrBuf *why);

#endif
