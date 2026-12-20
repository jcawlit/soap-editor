/* runner.c — fork/exec with captured output, argv splitting, diagnostics. */
#include "runner.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/* In the child: wire up fds, switch directory, set env, exec. Never returns. */
static void child_exec(char *const argv[], const char *cwd, char *const env[], int out_fd,
                       int err_fd)
{
    int devnull = open("/dev/null", O_RDONLY);
    if (devnull >= 0)
        dup2(devnull, STDIN_FILENO);
    dup2(out_fd, STDOUT_FILENO);
    if (err_fd >= 0)
        dup2(err_fd, STDERR_FILENO);
    setpgid(0, 0); /* own process group, so cancel can stop grandchildren too */
    if (cwd && chdir(cwd) < 0)
        dprintf(STDERR_FILENO, "soap: cannot cd to %s: %s\n", cwd, strerror(errno));
    for (size_t i = 0; env && env[i]; i++) {
        const char *eq = strchr(env[i], '=');
        char name[128];
        if (eq && (size_t)(eq - env[i]) < sizeof name) {
            snprintf(name, sizeof name, "%.*s", (int)(eq - env[i]), env[i]);
            setenv(name, eq + 1, 1);
        }
    }
    execvp(argv[0], argv);
    dprintf(STDERR_FILENO, "soap: cannot run %s: %s\n", argv[0], strerror(errno));
    _exit(127); /* skip atexit handlers: they belong to the editor */
}

/* Append to a growing output buffer, dropping bytes past the cap. */
static int append(char **buf, size_t *len, size_t *cap, const char *data, size_t n)
{
    if (*len + n > RUNNER_OUTPUT_MAX)
        n = RUNNER_OUTPUT_MAX - *len;
    if (*len + n + 1 > *cap) {
        size_t ncap = *cap ? *cap : 4096;
        while (ncap < *len + n + 1)
            ncap *= 2;
        char *p = realloc(*buf, ncap);
        if (!p)
            return -1;
        *buf = p;
        *cap = ncap;
    }
    memcpy(*buf + *len, data, n);
    *len += n;
    (*buf)[*len] = '\0';
    return 0;
}

int runner_capture(char *const argv[], const char *cwd, char *const env[],
                   RunnerCancelFn cancel, void *ctx, char **out, size_t *len, int *exit_code)
{
    int fds[2];
    size_t cap = 0;
    *out = NULL;
    *len = 0;
    if (pipe(fds) < 0)
        return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    if (pid == 0) {
        close(fds[0]);
        child_exec(argv, cwd, env, fds[1], fds[1]);
    }
    close(fds[1]);
    int rc = append(out, len, &cap, "", 0), cancelled = 0;
    for (;;) {
        struct pollfd p = { .fd = fds[0], .events = POLLIN };
        int r = poll(&p, 1, 100);
        if (r < 0 && errno != EINTR)
            break;
        if (!cancelled && cancel && cancel(ctx)) {
            kill(-pid, SIGTERM);
            cancelled = 1;
        }
        if (r <= 0)
            continue;
        char chunk[8192];
        ssize_t n = read(fds[0], chunk, sizeof chunk);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break; /* EOF: every writer (incl. grandchildren) is done */
        if (rc == 0)
            rc = append(out, len, &cap, chunk, (size_t)n);
    }
    close(fds[0]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    *exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    if (rc < 0) {
        free(*out);
        *out = NULL;
        *len = 0;
        errno = ENOMEM;
    }
    return rc;
}

/* ---- background jobs ------------------------------------------------------------ */

int runner_start(RunnerJob *j, char *const argv[], const char *cwd, char *const env[])
{
    int fds[2];
    if (pipe(fds) < 0)
        return -1;
    /* close-on-exec: terminals and tools started meanwhile must not hold it */
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    fcntl(fds[0], F_SETFL, O_NONBLOCK);
    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    if (pid == 0)
        child_exec(argv, cwd, env, fds[1], open("/dev/null", O_WRONLY));
    close(fds[1]);
    *j = (RunnerJob){ .pid = pid, .fd = fds[0] };
    return 0;
}

static void job_reap(RunnerJob *j)
{
    int status = 0;
    close(j->fd);
    while (waitpid(j->pid, &status, 0) < 0 && errno == EINTR)
        ;
    j->exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    j->pid = 0;
}

int runner_job_pump(RunnerJob *j)
{
    char chunk[8192];
    while (j->pid) {
        ssize_t n = read(j->fd, chunk, sizeof chunk);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            return 0;
        if (n > 0 && append(&j->out, &j->len, &j->cap, chunk, (size_t)n) == 0)
            continue;
        if (n > 0)
            kill(j->pid, SIGTERM); /* out of memory: give up on it */
        job_reap(j);
    }
    return 1;
}

void runner_job_stop(RunnerJob *j)
{
    if (j->pid) {
        kill(j->pid, SIGTERM);
        job_reap(j);
    }
    free(j->out);
    *j = (RunnerJob){ 0 };
}

/* ---- argv splitting ------------------------------------------------------------ */

void runner_free_args(char **argv)
{
    for (size_t i = 0; argv && argv[i]; i++)
        free(argv[i]);
    free(argv);
}

/* Read one word starting at *p into a malloc'd string; advances *p. */
static char *next_word(const char **p, int *err)
{
    size_t n = strlen(*p), o = 0;
    char *w = malloc(n + 1), quote = 0;
    if (!w) {
        *err = 1;
        return NULL;
    }
    const char *s = *p;
    for (; *s && (quote || !isspace((unsigned char)*s)); s++) {
        if (quote && *s == quote)
            quote = 0;
        else if (!quote && (*s == '"' || *s == '\''))
            quote = *s;
        else if (*s == '\\' && quote != '\'' && s[1])
            w[o++] = *++s;
        else
            w[o++] = *s;
    }
    w[o] = '\0';
    *p = s;
    if (quote) {
        free(w);
        *err = 1;
        return NULL;
    }
    return w;
}

int runner_split_args(const char *line, char ***argv_out, size_t *argc_out)
{
    size_t argc = 0, cap = 8;
    char **argv = calloc(cap, sizeof *argv);
    int err = argv == NULL;
    while (!err) {
        while (isspace((unsigned char)*line))
            line++;
        if (!*line)
            break;
        char *w = next_word(&line, &err);
        if (!w)
            break;
        if (argc + 2 > cap) {
            char **p = realloc(argv, (cap *= 2) * sizeof *argv);
            if (!p) {
                free(w);
                err = 1;
                break;
            }
            argv = p;
        }
        argv[argc++] = w;
        argv[argc] = NULL;
    }
    if (err) {
        runner_free_args(argv);
        return -1;
    }
    *argv_out = argv; /* caller frees with runner_free_args() */
    if (argc_out)
        *argc_out = argc;
    return 0;
}

/* ---- compiler diagnostics --------------------------------------------------------- */

/* Parse a run of digits at s[*i]; 0 if there are none. */
static size_t number_at(const char *s, size_t len, size_t *i)
{
    size_t v = 0, start = *i;
    while (*i < len && isdigit((unsigned char)s[*i]) && v < 100000000)
        v = v * 10 + (size_t)(s[(*i)++] - '0');
    return *i > start ? v : 0;
}

int parse_diagnostic_line(const char *s, size_t len, Diagnostic *out)
{
    size_t i = 0;
    while (i < len && (s[i] == ' ' || s[i] == '\t'))
        i++;
    size_t start = i;
    while (i < len && s[i] != ':' && s[i] != ' ' && s[i] != '\t')
        i++;
    size_t plen = i - start;
    if (plen == 0 || plen >= sizeof out->path || i >= len || s[i] != ':')
        return 0;
    i++;
    size_t line = number_at(s, len, &i), col = 0;
    if (line == 0 || i >= len || s[i] != ':')
        return 0;
    i++;
    size_t mark = i;
    col = number_at(s, len, &i);
    if (col && (i >= len || s[i] != ':')) { /* "f.c:12:5x" is not a column */
        col = 0;
        i = mark;
    }
    memcpy(out->path, s + start, plen);
    out->path[plen] = '\0';
    out->line = line;
    out->col = col;
    return 1;
}
