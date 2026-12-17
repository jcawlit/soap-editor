/* ai_proc.c — child processes for AI mode. See ai_proc.h. */
#define _XOPEN_SOURCE 700 /* putenv() is an XSI part of POSIX.1-2008 */

#include "ai_proc.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

#define SECRET_FD 3 /* AI_PROC_SECRET_PATH */

enum { P_IN, P_OUT, P_ERR, P_SECRET, NPIPES };

static void close_fd(int *fd)
{
    if (*fd >= 0)
        close(*fd);
    *fd = -1;
}

static void close_pipes(int fds[NPIPES][2])
{
    for (int i = 0; i < NPIPES; i++) {
        close_fd(&fds[i][0]);
        close_fd(&fds[i][1]);
    }
}

/* Every end is close-on-exec, so no other child ever holds one. (soap has
 * one thread: nothing can fork between pipe() and fcntl().) */
static int open_pipes(int fds[NPIPES][2])
{
    for (int i = 0; i < NPIPES; i++)
        fds[i][0] = fds[i][1] = -1;
    for (int i = 0; i < NPIPES; i++)
        if (pipe(fds[i]) < 0 || fcntl(fds[i][0], F_SETFD, FD_CLOEXEC) < 0 ||
            fcntl(fds[i][1], F_SETFD, FD_CLOEXEC) < 0)
            return -1;
    if (fcntl(fds[P_IN][1], F_SETFL, O_NONBLOCK) < 0 ||
        fcntl(fds[P_OUT][0], F_SETFL, O_NONBLOCK) < 0 ||
        fcntl(fds[P_ERR][0], F_SETFL, O_NONBLOCK) < 0 ||
        fcntl(fds[P_SECRET][1], F_SETFL, O_NONBLOCK) < 0)
        return -1;
    return 0;
}

/* In the child, with every signal blocked. Never returns. */
static void child(const AiSpawn *s, int fds[NPIPES][2], pid_t parent)
{
    /* soap's own handlers would restore the terminal from here */
    static const int reset[] = { SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGWINCH, SIGPIPE };
    for (size_t i = 0; i < sizeof reset / sizeof reset[0]; i++)
        signal(reset[i], SIG_DFL);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, NULL);
    setpgid(0, 0);
#ifdef __linux__
    prctl(PR_SET_PDEATHSIG, SIGTERM); /* do not outlive a soap that crashed */
#endif
    if (getppid() != parent)
        _exit(127);
    dup2(fds[P_IN][0], STDIN_FILENO);
    dup2(fds[P_OUT][1], STDOUT_FILENO);
    dup2(fds[s->merge ? P_OUT : P_ERR][1], STDERR_FILENO);
    if (s->secret && fds[P_SECRET][0] != SECRET_FD)
        dup2(fds[P_SECRET][0], SECRET_FD); /* the copy stays open in the program */
    else if (s->secret)
        fcntl(SECRET_FD, F_SETFD, 0);
    if (s->drop_env)
        unsetenv(s->drop_env);
    for (size_t i = 0; s->env && s->env[i]; i++) {
        if (strchr(s->env[i], '='))
            putenv(s->env[i]);
        else
            unsetenv(s->env[i]);
    }
    if (s->cwd && chdir(s->cwd) < 0) {
        dprintf(STDERR_FILENO, "soap: cannot go to %s: %s\n", s->cwd, strerror(errno));
        _exit(127);
    }
    execvp(s->argv[0], s->argv);
    dprintf(STDERR_FILENO, "soap: cannot run %s: %s\n", s->argv[0], strerror(errno));
    _exit(127); /* skip atexit handlers: they belong to the editor */
}

int ai_proc_start(AiProc *p, const AiSpawn *s)
{
    int fds[NPIPES][2], saved;
    pid_t pid = -1, self = getpid();
    sigset_t all, old;
    if (s->secret && s->secret->len > AI_PROC_SECRET_MAX) {
        errno = E2BIG;
        return -1;
    }
    if (open_pipes(fds) == 0 &&
        (!s->secret || write(fds[P_SECRET][1], ai_strbuf_str(s->secret), s->secret->len) ==
                           (ssize_t)s->secret->len)) {
        sigfillset(&all);
        sigprocmask(SIG_SETMASK, &all, &old); /* until the child dropped our handlers */
        pid = fork();
        if (pid == 0)
            child(s, fds, self);
        saved = errno;
        sigprocmask(SIG_SETMASK, &old, NULL);
        errno = saved;
    }
    if (pid < 0) {
        saved = errno;
        close_pipes(fds);
        errno = saved;
        return -1;
    }
    setpgid(pid, pid); /* here too: a stop may come before the child ran */
    *p = (AiProc){ .pid = pid, .in = fds[P_IN][1], .out = fds[P_OUT][0], .err = fds[P_ERR][0] };
    fds[P_IN][1] = fds[P_OUT][0] = fds[P_ERR][0] = -1; /* these are ours now */
    close_pipes(fds);
    if (s->input) {
        p->input = *s->input;
        *s->input = (AiStrBuf){ 0 };
    }
    if (!p->input.len)
        close_fd(&p->in);
    if (s->merge)
        close_fd(&p->err);
    return 0;
}

/* ---- pipes ------------------------------------------------------------------------- */

void ai_proc_write(AiProc *p)
{
    void (*old)(int) = signal(SIGPIPE, SIG_IGN); /* it may have died already */
    while (p->in >= 0) {
        size_t left = p->input.len - p->sent;
        ssize_t n = left ? write(p->in, p->input.s + p->sent, left) : 0;
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            break; /* the pipe is full: poll() says when to go on */
        if (n > 0)
            p->sent += (size_t)n;
        if (n <= 0 || p->sent == p->input.len) { /* all sent, or nobody reads it */
            close_fd(&p->in);
            ai_strbuf_free(&p->input);
        }
    }
    signal(SIGPIPE, old);
}

ssize_t ai_proc_read(int *fd, char *buf, size_t cap)
{
    ssize_t n = read(*fd, buf, cap);
    if (n > 0)
        return n;
    if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
        return 0;
    close_fd(fd);
    return -1;
}

int ai_proc_ended(const AiProc *p) { return p->pid && p->out < 0 && p->err < 0; }

/* ---- ending -------------------------------------------------------------------------- */

static void close_ours(AiProc *p)
{
    close_fd(&p->in);
    close_fd(&p->out);
    close_fd(&p->err);
    ai_strbuf_free(&p->input);
}

void ai_proc_stop(AiProc *p, long long now)
{
    if (!p->pid || p->kill_at)
        return;
    close_ours(p);
    kill(-p->pid, SIGTERM);
    p->kill_at = now + AI_PROC_GRACE_MS;
}

/* It exited: end what it left behind, then reap it. In this order, because
 * until it is reaped no other process can get its number. */
static void reap(AiProc *p)
{
    int status = 0;
    kill(-p->pid, SIGKILL);
    while (waitpid(p->pid, &status, 0) < 0 && errno == EINTR)
        ;
    close_ours(p);
    p->exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    p->pid = 0;
    p->kill_at = 0;
}

int ai_proc_exited(const AiProc *p)
{
    siginfo_t si;
    memset(&si, 0, sizeof si);
    return p->pid && (waitid(P_PID, (id_t)p->pid, &si, WEXITED | WNOHANG | WNOWAIT) != 0 ||
                      si.si_pid != 0);
}

int ai_proc_tick(AiProc *p, long long now)
{
    if (!p->pid)
        return 0;
    if (!ai_proc_exited(p)) {
        if (p->kill_at && now >= p->kill_at) {
            kill(-p->pid, SIGKILL);
            p->kill_at = now + AI_PROC_GRACE_MS;
        }
        return 0; /* still running */
    }
    reap(p);
    return 1;
}

void ai_proc_kill(AiProc *p)
{
    const struct timespec nap = { 0, 10 * 1000 * 1000 };
    ai_proc_stop(p, 0);
    for (int ms = 0; p->pid && ms < AI_PROC_GRACE_MS; ms += 10) {
        if (ai_proc_tick(p, 0))
            return;
        nanosleep(&nap, NULL);
    }
    if (p->pid)
        reap(p); /* kills it first */
}
