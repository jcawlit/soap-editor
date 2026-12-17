/* ai_proc.h — a child process that is fed and read without ever blocking.
 *
 * Programs run via fork() + execvp() with an argument array, never through a
 * shell, in a process group of their own, so that stopping one also stops
 * whatever it started. stdin, stdout and stderr are separate non-blocking
 * pipes for the poll() loop. Nothing here knows the editor.
 *
 * Life: start -> write / read until both outputs are closed -> tick until it
 * returns 1. ai_proc_stop() may be called at any point before that.
 */
#ifndef SOAP_AI_PROC_H
#define SOAP_AI_PROC_H

#include <sys/types.h>

#include "ai_strbuf.h"

#define AI_PROC_SECRET_MAX 4096  /* always fits into a pipe at once */
#define AI_PROC_SECRET_PATH "/dev/fd/3" /* where the child finds it */
#define AI_PROC_GRACE_MS 500     /* from SIGTERM to SIGKILL */

typedef struct {
    pid_t pid;            /* 0 = idle: nothing below means anything */
    int in, out, err;     /* our ends; -1 = closed */
    AiStrBuf input;       /* what goes to stdin; owned */
    size_t sent;
    long long kill_at;    /* ms; when SIGKILL follows, 0 = not stopping */
    int exit_code;        /* once gone: the status, or 128 + signal */
} AiProc;

typedef struct {
    char *const *argv;
    AiStrBuf *input;      /* taken over on success; may be NULL */
    const AiStrBuf *secret; /* the child can read it at AI_PROC_SECRET_PATH; may be NULL */
    const char *drop_env; /* a variable the child does not get; may be NULL */
    const char *cwd;      /* NULL = ours */
    char *const *env;     /* besides ours "NAME=value", or "NAME": without it. Up to a
                          * NULL; may be NULL */
    int merge;            /* stderr goes into stdout's pipe, in the order written */
} AiSpawn;

int ai_proc_start(AiProc *p, const AiSpawn *s);   /* 0, or -1 with errno */
void ai_proc_write(AiProc *p);                    /* `in` is ready: send more, then close it */
/* Read from *fd (&p->out or &p->err). The bytes; 0 = nothing now; -1 = it
 * ended, and *fd is closed. */
ssize_t ai_proc_read(int *fd, char *buf, size_t cap);
int ai_proc_ended(const AiProc *p);               /* both outputs are closed */
int ai_proc_exited(const AiProc *p);              /* it is over, but not reaped yet */
void ai_proc_stop(AiProc *p, long long now);      /* SIGTERM to the whole group */
int ai_proc_tick(AiProc *p, long long now);       /* 1 = it is gone and reaped */
void ai_proc_kill(AiProc *p);                     /* stop and wait: at most about 1 s */

#endif
