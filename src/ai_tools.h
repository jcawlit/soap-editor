/* ai_tools.h — what the model can do: the tools, and their results.
 *
 * A tool gets its arguments as JSON from the model and answers with text. It
 * can only read, and only through ai_fs.h. An error is a result too: the
 * model reads it and goes on. To add a tool: a function and a row in tools[]
 * in ai_tools.c.
 */
#ifndef SOAP_AI_TOOLS_H
#define SOAP_AI_TOOLS_H

#include "ai_fs.h"

#define AI_RESULT_MAX (16u << 10) /* bytes of a result that are sent */

typedef struct {
    const char *root; /* the project's real path */
    /* The text of a file that is open in the editor, as :w would write it:
     * malloc'd, or NULL if it is not open. Unsaved edits count. */
    char *(*live)(void *ctx, const char *full, size_t *len);
    void *ctx;
} AiToolEnv;

typedef struct {
    AiStrBuf text;    /* all of it; ai_truncate() makes it fit */
    AiStrBuf title;   /* what it was asked: "src/main.c:1-80" */
    AiStrBuf brief;   /* how it went: "80 lines", "blocked by .env*" */
    AiStrBuf secrets; /* as in AiFs */
    int failed;
} AiToolResult;

/* Run a call. Always fills in a result; free it. */
void ai_tool_run(const AiToolEnv *env, const char *name, const char *args, size_t len,
                 AiToolResult *r);
void ai_tool_result_free(AiToolResult *r);
void ai_tools_json(AiStrBuf *out); /* the request's "tools": a JSON array */

/* A whole file that was found, from the editor or the disk. 0 or -1. */
int ai_tool_file(const AiToolEnv *env, const AiPath *p, AiStrBuf *out, AiStrBuf *why);

#endif
