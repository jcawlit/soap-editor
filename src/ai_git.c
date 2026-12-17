/* ai_git.c — git commands for the AI's worktree. See ai_git.h. */
#include "ai_git.h"

#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "ai_proc.h"

#define WORDS_MAX 160
#define OUTPUT_MAX (256u << 20)
#define WHY_MAX 300 /* characters of git's complaint */

static long long clock_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void drain(int *fd, AiStrBuf *out)
{
    char buf[16384];
    ssize_t n;
    while (*fd >= 0 && (n = ai_proc_read(fd, buf, sizeof buf)) > 0)
        ai_strbuf_add(out, buf, (size_t)n);
}

/* Feed and read it until it is over. 0, or -1: it was stopped. */
static int wait_for(AiProc *p, AiStrBuf *out, AiStrBuf *err)
{
    long long end = clock_ms() + AI_GIT_MS;
    int rc = 0;
    for (;;) {
        struct pollfd fds[3] = { { p->in, POLLOUT, 0 }, { p->out, POLLIN, 0 },
                                 { p->err, POLLIN, 0 } };
        if (poll(fds, 3, ai_proc_ended(p) ? 1 : 100) < 0 && errno != EINTR)
            rc = -1;
        if (fds[0].revents)
            ai_proc_write(p);
        drain(&p->out, out);
        drain(&p->err, err);
        if (!p->kill_at && (rc < 0 || clock_ms() > end || out->oom || out->len > OUTPUT_MAX)) {
            rc = -1;
            ai_proc_stop(p, clock_ms());
        }
        if ((ai_proc_ended(p) || p->kill_at) && ai_proc_tick(p, clock_ms()))
            return rc;
    }
}

/* "fatal: no such thing" as "no such thing", on one line. */
static void complain(const AiStrBuf *err, const char *what, AiStrBuf *why)
{
    const char *s = ai_strbuf_str(err);
    size_t n = err->len;
    static const char *const starts[] = { "fatal: ", "error: " };
    for (size_t i = 0; i < 2; i++)
        if (n > 7 && strncmp(s, starts[i], 7) == 0) {
            s += 7;
            n -= 7;
            break;
        }
    ai_strbuf_printf(why, "git %s: ", what);
    ai_strbuf_add_line(why, n ? s : "failed", n ? n : 6, WHY_MAX);
}

int ai_git(const AiGit *g, const char *const *args, AiStrBuf *out, AiStrBuf *why)
{
    /* A path is a path, also with a * in it. Only check-ignore refuses to be told. */
    int paths = strcmp(args[0], "check-ignore") != 0;
    char *argv[WORDS_MAX] = { "git", "--no-optional-locks",
                              paths ? "--literal-pathspecs" : "--no-optional-locks", "-c",
                              "core.fsmonitor=false", "-c", "core.quotePath=false", "-c",
                              "core.hooksPath=/dev/null" }; /* a hook is for the user's own work */
    size_t n = 9;
    AiStrBuf index = { 0 }, input = { 0 }, text = { 0 }, err = { 0 }; /* all freed below */
    for (size_t i = 0; args[i] && n + 1 < WORDS_MAX; i++)
        argv[n++] = (char *)args[i]; /* execvp() does not change them */
    ai_strbuf_printf(&index, "GIT_INDEX_FILE=%s", g->index ? g->index : "");
    if (g->input)
        ai_strbuf_add(&input, ai_strbuf_str(g->input), g->input->len);
    /* An identity of our own: a commit nobody sees needs none of the user's. */
    char *env[] = { "GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_PREFIX", /* (not set) */
                    "GIT_OBJECT_DIRECTORY", "GIT_COMMON_DIR", "LC_ALL=C", "GIT_TERMINAL_PROMPT=0", "GIT_AUTHOR_NAME=soap",
                    "GIT_AUTHOR_EMAIL=soap@localhost", "GIT_COMMITTER_NAME=soap",
                    "GIT_COMMITTER_EMAIL=soap@localhost", g->index ? index.s : NULL, NULL };
    AiSpawn s = { .argv = argv, .cwd = g->cwd, .env = env, .input = &input };
    AiProc p = { 0 };
    int rc = -1;
    if (index.oom || input.oom || ai_proc_start(&p, &s) < 0)
        ai_strbuf_printf(&err, "%s", index.oom || input.oom ? "out of memory" : strerror(errno));
    else if (wait_for(&p, &text, &err) < 0)
        ai_strbuf_puts(&err, text.oom ? "out of memory" : "it took too long, or wrote too much");
    else
        rc = p.exit_code;
    if (rc == 0 && out)
        ai_strbuf_add(out, ai_strbuf_str(&text), text.len);
    if (rc != 0 && why)
        complain(&err, args[0], why);
    ai_strbuf_free(&p.input);
    ai_strbuf_free(&index);
    ai_strbuf_free(&input);
    ai_strbuf_free(&text);
    ai_strbuf_free(&err);
    return rc;
}

int ai_git_line(const AiGit *g, AiStrBuf *out, AiStrBuf *why, const char *arg, ...)
{
    const char *args[16] = { arg };
    va_list ap;
    va_start(ap, arg);
    for (size_t i = 1; i < 15 && (args[i] = va_arg(ap, const char *)); i++)
        ;
    va_end(ap);
    int rc = ai_git(g, args, out, why);
    while (rc == 0 && out && out->len && out->s[out->len - 1] == '\n')
        out->s[--out->len] = '\0';
    return rc;
}
