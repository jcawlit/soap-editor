/* termpane.c — forkpty-backed shell sessions. See termpane.h. */
#define _DEFAULT_SOURCE /* forkpty() and TIOCSWINSZ are not POSIX */
#include "termpane.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "term.h" /* key codes */

static void child(char *const argv[], const char *cwd)
{
    const char *shell = getenv("SHELL");
    char *def[] = { (char *)(shell && *shell ? shell : "/bin/sh"), NULL };
    if (!argv)
        argv = def;
    if (cwd && chdir(cwd) < 0)
        dprintf(STDERR_FILENO, "soap: cannot cd to %s: %s\r\n", cwd, strerror(errno));
    setenv("TERM", "xterm-256color", 1);
    const char *lv = getenv("SOAP_LEVEL"); /* soap inside soap starts quieter */
    char level[16];
    snprintf(level, sizeof level, "%d", (lv ? atoi(lv) : 0) + 1);
    setenv("SOAP_LEVEL", level, 1);
    unsetenv("COLUMNS");
    unsetenv("LINES");
    execvp(argv[0], argv);
    dprintf(STDERR_FILENO, "soap: cannot run %s: %s\r\n", argv[0], strerror(errno));
    _exit(127);
}

TermPane *termpane_spawn(char *const argv[], const char *cwd, int rows, int cols)
{
    TermPane *tp = calloc(1, sizeof *tp); /* caller frees with termpane_free() */
    if (!tp)
        return NULL;
    if (vterm_init(&tp->vt, rows, cols) < 0) {
        free(tp);
        return NULL;
    }
    struct winsize ws = { (unsigned short)tp->vt.rows, (unsigned short)tp->vt.cols, 0, 0 };
    pid_t pid = forkpty(&tp->fd, NULL, NULL, &ws);
    if (pid == 0)
        child(argv, cwd);
    int fl = pid > 0 ? fcntl(tp->fd, F_GETFL) : -1;
    if (pid < 0 || fl < 0 || fcntl(tp->fd, F_SETFL, fl | O_NONBLOCK) < 0 ||
        fcntl(tp->fd, F_SETFD, FD_CLOEXEC) < 0) {
        int saved = errno;
        tp->pid = pid > 0 ? pid : 0;
        tp->fd = pid > 0 ? tp->fd : -1;
        termpane_free(tp);
        errno = saved;
        return NULL;
    }
    tp->pid = pid;
    const char *prog = argv ? argv[0] : getenv("SHELL");
    const char *base = prog ? strrchr(prog, '/') : NULL;
    snprintf(tp->name, sizeof tp->name, "%s", base ? base + 1 : prog ? prog : "sh");
    return tp;
}

/* waitpid() without blocking (or blocking, if `block`); 1 once reaped. */
static int reap(TermPane *tp, int block)
{
    int st;
    if (tp->pid <= 0)
        return 1;
    pid_t r;
    while ((r = waitpid(tp->pid, &st, block ? 0 : WNOHANG)) < 0 && errno == EINTR)
        ;
    if (r == 0)
        return 0;
    tp->status = r < 0 ? 0 : WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
    tp->pid = 0;
    return 1;
}

static int write_all(int fd, const char *s, size_t n)
{
    while (n > 0) {
        ssize_t w = write(fd, s, n);
        if (w < 0 && (errno == EAGAIN || errno == EINTR)) {
            struct pollfd p = { .fd = fd, .events = POLLOUT };
            if (poll(&p, 1, 200) <= 0)
                return -1; /* the program isn't reading; drop the rest */
            continue;
        }
        if (w < 0)
            return -1;
        s += w;
        n -= (size_t)w;
    }
    return 0;
}

int termpane_pump(TermPane *tp)
{
    char buf[16384];
    int changed = 0;
    if (tp->fd < 0)
        return -1;
    for (int i = 0; i < 8; i++) { /* at most 128 KiB per call keeps the UI responsive */
        ssize_t n = read(tp->fd, buf, sizeof buf);
        if (n > 0) {
            vterm_feed(&tp->vt, buf, (size_t)n);
            changed = 1;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && errno == EAGAIN)
            break;
        close(tp->fd); /* EOF or EIO: every slave fd is closed */
        tp->fd = -1;
        tp->exited = 1;
        /* The pty can close a moment before the child is reapable: give it
         * up to ~50 ms so the title can show its exit status. */
        for (int t = 0; t < 10 && !reap(tp, 0); t++)
            poll(NULL, 0, 5);
        return -1;
    }
    if (tp->vt.reply_len) { /* answer cursor-position and device queries */
        write_all(tp->fd, tp->vt.reply, tp->vt.reply_len);
        tp->vt.reply_len = 0;
    }
    if (changed)
        tp->gen++;
    return changed;
}

int termpane_paste(TermPane *tp, const char *text, size_t len)
{
    if (tp->fd < 0)
        return -1;
    int bp = tp->vt.bracketed_paste;
    if (bp && write_all(tp->fd, "\x1b[200~", 6) < 0)
        return -1;
    for (size_t i = 0; i < len;) {
        size_t n = 0;
        while (i + n < len && text[i + n] != '\n')
            n++;
        if (n && write_all(tp->fd, text + i, n) < 0)
            return -1;
        i += n;
        if (i < len) { /* a newline: the Enter key */
            if (write_all(tp->fd, "\r", 1) < 0)
                return -1;
            i++;
        }
    }
    return bp ? write_all(tp->fd, "\x1b[201~", 6) : 0;
}

int termpane_send_key(TermPane *tp, int key)
{
    static const struct {
        int key;
        const char *seq, *app; /* app = DECCKM cursor-key mode */
    } special[] = {
        { KEY_UP, "\x1b[A", "\x1bOA" },     { KEY_DOWN, "\x1b[B", "\x1bOB" },
        { KEY_RIGHT, "\x1b[C", "\x1bOC" },  { KEY_LEFT, "\x1b[D", "\x1bOD" },
        { KEY_HOME, "\x1b[H", "\x1bOH" },   { KEY_END, "\x1b[F", "\x1bOF" },
        { KEY_PAGE_UP, "\x1b[5~", NULL },   { KEY_PAGE_DOWN, "\x1b[6~", NULL },
        { KEY_DELETE, "\x1b[3~", NULL },    { KEY_SHIFT_TAB, "\x1b[Z", NULL },
    };
    if (tp->fd < 0)
        return -1;
    for (size_t i = 0; i < sizeof special / sizeof special[0]; i++) {
        if (special[i].key == key) {
            const char *s = tp->vt.app_cursor && special[i].app ? special[i].app : special[i].seq;
            return write_all(tp->fd, s, strlen(s));
        }
    }
    if (KEY_IS_ALT(key)) { /* Alt+c is ESC c to programs */
        char alt[2] = { 27, (char)(key - KEY_ALT_BASE) };
        tp->back = 0;
        return write_all(tp->fd, alt, 2);
    }
    if (key < 0 || key > 255)
        return -1;
    char c = (char)key;
    tp->back = 0;
    return write_all(tp->fd, &c, 1);
}

int termpane_resize(TermPane *tp, int rows, int cols)
{
    if (rows == tp->vt.rows && cols == tp->vt.cols)
        return 0;
    tp->gen++;
    if (vterm_resize(&tp->vt, rows, cols) < 0)
        return -1;
    struct winsize ws = { (unsigned short)tp->vt.rows, (unsigned short)tp->vt.cols, 0, 0 };
    return tp->fd >= 0 ? ioctl(tp->fd, TIOCSWINSZ, &ws) : 0; /* the kernel sends SIGWINCH */
}

pid_t termpane_front(const TermPane *tp)
{
    pid_t front = tp->exited || tp->fd < 0 ? 0 : tcgetpgrp(tp->fd);
    return front > 0 ? front : 0;
}

int termpane_at_prompt(const TermPane *tp)
{
    pid_t front = termpane_front(tp);
    return tp->exited || front == tp->pid || front == 0; /* 0: it is just starting */
}

void termpane_title(const TermPane *tp, char *out, size_t cap)
{
    const char *t = tp->vt.title_len ? tp->vt.title : tp->name;
    if (tp->exited && tp->pid == 0)
        snprintf(out, cap, "%.40s [exit %d]", t, tp->status);
    else if (tp->exited)
        snprintf(out, cap, "%.40s [exited]", t);
    else
        snprintf(out, cap, "%.40s", t);
}

void termpane_free(TermPane *tp)
{
    if (!tp)
        return;
    if (tp->pid > 0) {
        kill(-tp->pid, SIGHUP); /* the whole session: shell and its jobs */
        kill(tp->pid, SIGHUP);
    }
    if (tp->fd >= 0)
        close(tp->fd);
    for (int i = 0; i < 100 && !reap(tp, 0); i++) { /* up to ~1 s to exit */
        struct timespec ts = { 0, 10 * 1000 * 1000 };
        nanosleep(&ts, NULL);
    }
    if (tp->pid > 0) {
        kill(tp->pid, SIGKILL);
        reap(tp, 1);
    }
    vterm_free(&tp->vt);
    free(tp);
}

static const char *base_name(const char *s)
{
    const char *slash = strrchr(s, '/');
    return slash ? slash + 1 : s;
}

void termpane_program(const TermPane *tp, char *out, size_t cap)
{
    static const char *const runs[] = { "node", "bun", "deno", "python", "python3", "sh", "bash" };
    char path[64], args[1024] = "";
    snprintf(path, sizeof path, "/proc/%ld/cmdline", (long)termpane_front(tp));
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    ssize_t n = fd >= 0 ? read(fd, args, sizeof args - 2) : 0;
    if (fd >= 0)
        close(fd);
    args[n > 0 ? n : 0] = '\0';
    const char *name = base_name(args), *second = args + strlen(args) + 1;
    for (size_t i = 0; i < sizeof runs / sizeof *runs; i++)
        if (n > 0 && second < args + n && *second != '-' && strcmp(name, runs[i]) == 0) {
            name = base_name(second);
            break;
        }
    snprintf(out, cap, "%.*s", (int)strcspn(name, "."), name);
}
