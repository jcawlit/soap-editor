/* ai_tools.h — what the model can do: the tools, and their results.
 *
 * A tool gets its arguments as JSON from the model and answers with text. It
 * reads only through ai_fs.h, and nothing here writes a file: edit_file puts
 * its edits into the overlay. run_cmd only checks a command: ai_run.c runs
 * it, perhaps after asking the user. An error is a result too: the model reads it
 * and goes on. To add a tool: a function and a row in tools[] in ai_tools.c.
 */
#ifndef SOAP_AI_TOOLS_H
#define SOAP_AI_TOOLS_H

#include "ai_fs.h"
#include "ai_overlay.h"

#define AI_RESULT_MAX (25u << 10) /* bytes of a result that are sent: all read_file gives */

typedef struct {
    const char *root; /* the project's real path */
    /* The text of a file that is open in the editor, as :w would write it:
     * malloc'd, or NULL if it is not open. Unsaved edits count. */
    char *(*live)(void *ctx, const char *full, size_t *len);
    void *ctx;
    AiOverlay *overlay; /* edits waiting for review; may be NULL without `stage` */
    int stage;          /* STAGE mode: edit_file is there too */
    const AiConfig *conf; /* which commands may run; NULL = none */
} AiToolEnv;

typedef struct {
    AiStrBuf text;    /* all of it; ai_truncate() makes it fit */
    AiStrBuf title;   /* what it was asked: "src/main.c:1-80" */
    AiStrBuf brief;   /* how it went: "80 lines", "blocked by .env*" */
    AiStrBuf secrets; /* as in AiFs */
    AiStrBuf intent;  /* why, in the model's words; on one line, may be empty */
    int failed;
    int edited;       /* the overlay has changed */
    char **argv;      /* run_cmd: this is to be run, and `text` is empty; owned */
    const char *asks; /* ...after asking the user; why */
} AiToolResult;

/* Run a call. Always fills in a result; free it. */
void ai_tool_run(const AiToolEnv *env, const char *name, const char *args, size_t len,
                 AiToolResult *r);
void ai_tool_result_free(AiToolResult *r);
/* The request's "tools": a JSON array. `exec`: some command may run. */
void ai_tools_json(AiStrBuf *out, AiApi api, int stage, int exec);
int ai_tools_exec(const AiConfig *conf, int stage); /* may any? */

/* A whole file that was found, as the model is to see it: with its own edits
 * (the overlay), else as open in the editor, else from the disk. 0 or -1. */
int ai_tool_file(const AiToolEnv *env, const AiPath *p, AiStrBuf *out, AiStrBuf *why);
/* The first two of these. 1, or 0 = only the disk has it. */
int ai_tool_memory(const AiToolEnv *env, const char *rel, const char *full, AiStrBuf *out);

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
/* Stage an edit, or with an empty `old` a new file. 0, or -1 + why. */
int ai_edit_file(const AiToolEnv *env, const AiPath *p, const AiStrBuf *old,
                 const AiStrBuf *fresh, AiToolResult *r, AiStrBuf *why);
/* Check a command: r->argv and r->asks. 0, or -1 + why. */
int ai_exec_check(const AiToolEnv *env, AiFs *fs, const AiStrBuf *cmd, AiToolResult *r,
                  AiStrBuf *why);

#endif
