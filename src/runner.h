/* runner.h — run external programs safely and capture their output.
 *
 * Programs run via fork() + pipe() + execvp() with an argument array, never
 * through a shell. Nothing here touches the editor or the terminal.
 */
#ifndef SOAP_RUNNER_H
#define SOAP_RUNNER_H

#include <stddef.h>
#include <sys/types.h>

#define RUNNER_OUTPUT_MAX (8u << 20)  /* keep at most 8 MiB of output */

/* Polled about every 100 ms while a program runs; return 1 to stop it. */
typedef int (*RunnerCancelFn)(void *ctx);

/* Run argv[0] with argv in `cwd` (NULL = current), with extra "NAME=value"
 * strings from `env` (NULL-terminated, may be NULL). stdout and stderr are
 * captured together into *out (malloc'd, NUL-terminated; caller frees).
 * *exit_code is the exit status, 128+signal if killed, 127 if not runnable.
 * Returns 0, or -1 if the program could not be started at all. */
int runner_capture(char *const argv[], const char *cwd, char *const env[],
                   RunnerCancelFn cancel, void *ctx, char **out, size_t *len, int *exit_code);

/* A program running in the background, for work the user should not wait for.
 * A zeroed RunnerJob is idle. Poll `fd` and call runner_job_pump() when it is
 * readable; stderr is dropped. */
typedef struct {
    pid_t pid;        /* 0 = idle */
    int fd;           /* the program's stdout, non-blocking */
    char *out;        /* malloc'd, NUL-terminated; yours to take once done */
    size_t len, cap;
    int exit_code;    /* valid once done */
} RunnerJob;

int runner_start(RunnerJob *j, char *const argv[], const char *cwd,
                 char *const env[]); /* as above; 0 or -1 */
int runner_job_pump(RunnerJob *j);   /* 1 when it has finished (pid is 0 again) */
void runner_job_stop(RunnerJob *j);  /* kill it if it still runs; frees `out` */

/* Split a command line into a malloc'd, NULL-terminated argv. Supports
 * 'single' and "double" quotes and backslash escapes. Free with
 * runner_free_args(). Returns 0, or -1 on an unterminated quote / OOM. */
int runner_split_args(const char *line, char ***argv, size_t *argc);
void runner_free_args(char **argv);

/* "path/file.c:12:5: error: ..." or "file.c:12: ..." */
typedef struct {
    char path[512];
    size_t line;  /* 1-based */
    size_t col;   /* 1-based; 0 when absent */
} Diagnostic;

int parse_diagnostic_line(const char *line, size_t len, Diagnostic *out); /* 1 if it is one */

#endif
