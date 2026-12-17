/* ai_shell.h — a command line as /bin/sh would read it, as far as soap
 * checks it.
 *
 * The line is split outside quotes at ; && || | and line breaks into
 * segments, each a list of words with its redirections. Quotes and
 * backslashes work as in sh. Anything else that sh would expand or treat
 * specially ($VAR, $( ), backquotes, ( ), &, here-documents, a # comment)
 * is not followed: `odd` names the first, and the segments cannot be trusted
 * to be what sh runs. Characters that would make the line look different
 * from what it is are refused outright. Pure.
 */
#ifndef SOAP_AI_SHELL_H
#define SOAP_AI_SHELL_H

#include <stddef.h>

#define AI_SHELL_SEGS 32  /* segments of one line */
#define AI_SHELL_REDIRS 8 /* redirections of one segment */

typedef enum {
    AI_SH_START, /* the first */
    AI_SH_SEQ,   /* after ; or a line break */
    AI_SH_AND,   /* after && */
    AI_SH_OR,    /* after || */
    AI_SH_PIPE,  /* after |: it reads what the one before prints */
} AiShellJoin;

typedef struct {
    char *target;  /* the file; owned. NULL for 2>&1 and the like */
    int writes;    /* > >> >| rather than < */
} AiShellRedir;

typedef struct {
    AiShellJoin join;
    char **words;            /* NULL-terminated; owned */
    unsigned char *globbed;  /* per word: an unquoted * ? or [ */
    size_t nwords;
    AiShellRedir redirs[AI_SHELL_REDIRS];
    size_t nredirs;
} AiShellSeg;

typedef struct {
    AiShellSeg segs[AI_SHELL_SEGS];
    size_t n;
    const char *odd; /* "$(", "a variable", ...: sh may run something else; NULL = no */
} AiShell;

/* 0, or -1 + why (and *sh is empty): a control or hidden character, too
 * long, a quote not closed, nothing between two operators, empty. Free it
 * either way. */
int ai_shell_parse(AiShell *sh, const char *cmd, size_t len, const char **why);
void ai_shell_free(AiShell *sh);
/* Does segment i start a pipeline (rather than read one before it)? */
int ai_shell_primary(const AiShell *sh, size_t i);

#endif
