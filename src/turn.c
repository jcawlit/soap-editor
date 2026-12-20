/* turn.c — baselines of repositories that agents work in. See turn.h. */
#include "turn.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "editor.h"
#include "editor_git.h"
#include "editor_term.h"
#include "editor_paths.h"
#include "editor_refresh.h"
#include "keymap.h"

#define BASELINE_WAIT_MS 150 /* too short to notice when you press Enter */

/* ---- git ------------------------------------------------------------------------------ */

static int copy_file(const char *from, const char *to)
{
    char buf[65536];
    int in = open(from, O_RDONLY | O_CLOEXEC);
    int out = in < 0 ? -1 : open(to, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    ssize_t n = out < 0 ? -1 : 1;
    while (n > 0 && (n = read(in, buf, sizeof buf)) > 0)
        if (write(out, buf, (size_t)n) != n)
            n = -1;
    if (in >= 0)
        close(in);
    if (out >= 0 && close(out) < 0)
        n = -1;
    return n < 0 ? -1 : 0;
}

/* A git command with the baseline as its index, in the background. */
int turn_job(Turn *t, int counting)
{
    char index[600];
    char *add[] = { "git", "--no-optional-locks", "-c", "core.fsmonitor=false", "-c",
                    "core.safecrlf=false", "-c", "advice.addEmbeddedRepo=false", "add", "-A",
                    "--ignore-errors", "--", ".", NULL };
    char *list[] = { "git", "--no-optional-locks", "-c", "core.fsmonitor=false", "ls-files", "-z",
                     "-m", "-o", "--exclude-standard", NULL };
    char *env[] = { index, NULL };
    snprintf(index, sizeof index, "GIT_INDEX_FILE=%s", t->base);
    t->counting = counting;
    return runner_start(&t->job, counting ? list : add, t->top[0] ? t->top : "/", env);
}

static size_t count_names(const char *s, size_t len)
{
    size_t n = 0;
    const char *last = NULL;
    for (size_t i = 0; s && i < len; i += strlen(s + i) + 1) {
        n += !last || strcmp(last, s + i) != 0; /* one in conflict is listed more than once */
        last = s + i;
    }
    return n;
}

/* The job is over. 1 if it was counting. */
int turn_job_done(Turn *t)
{
    int counted = t->counting && t->job.exit_code == 0;
    if (counted) {
        t->changed = count_names(t->job.out, t->job.len);
        t->clean = t->changed == 0;
    } else if (!t->counting) {
        /* A file it could not read does not matter; without any file there is no index. */
        t->ready = t->job.exit_code == 0 || access(t->base, F_OK) == 0;
    }
    runner_job_stop(&t->job);
    return counted;
}

/* ---- turns ------------------------------------------------------------------------------ */

/* Its index file, and the lock of a git that was stopped. */
static void remove_index(const char *path)
{
    char lock[600];
    snprintf(lock, sizeof lock, "%s.lock", path);
    unlink(lock);
    unlink(path);
}

static void forget_undo(Turn *t)
{
    for (size_t i = 0; i < t->nundo; i++)
        ai_strbuf_free(&t->undo[i].patch);
    t->nundo = 0;
}

static void drop(Turn *t)
{
    runner_job_stop(&t->job);
    forget_undo(t);
    if (t->top) {
        remove_index(t->base);
        remove_index(t->view);
    }
    free(t->top);
    memset(t, 0, sizeof *t);
}

void turns_free(SoapEditor *ed)
{
    for (size_t i = 0; ed->turns && i < TURNS_MAX; i++)
        drop(&ed->turns->t[i]);
    free(ed->turns);
    ed->turns = NULL;
}

Turn *turn_of(const SoapEditor *ed, const char *top)
{
    for (size_t i = 0; ed->turns && top && i < TURNS_MAX; i++)
        if (ed->turns->t[i].top && strcmp(ed->turns->t[i].top, top) == 0)
            return &ed->turns->t[i];
    return NULL;
}

int turn_busy(const SoapEditor *ed, const Turn *t)
{
    TermPane *tp[64];
    for (size_t i = 0, n = editor_terms(ed, tp, 64); i < n; i++)
        if (tp[i]->turn == (int)(t - ed->turns->t) + 1 && tp[i]->turn_wait)
            return 1;
    return 0;
}

/* Files of a soap that was killed stay behind: remove them. */
static void sweep(const char *base)
{
    char dir[512], path[800];
    snprintf(dir, sizeof dir, "%s", base);
    *strrchr(dir, '/') = '\0';
    DIR *d = opendir(dir);
    for (struct dirent *e; d && (e = readdir(d));) {
        long pid = strtol(e->d_name, NULL, 10);
        if (pid <= 0 || kill((pid_t)pid, 0) == 0 || errno != ESRCH)
            continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        unlink(path);
    }
    if (d)
        closedir(d);
}

/* The repository's slot, perhaps a new one; a clean one makes room. */
static Turn *slot_for(SoapEditor *ed, const char *top)
{
    Turn *t = turn_of(ed, top), *room = NULL;
    int first = !ed->turns;
    if (t || (first && !(ed->turns = calloc(1, sizeof *ed->turns))))
        return t;
    for (size_t i = TURNS_MAX; i-- > 0;) {
        Turn *o = &ed->turns->t[i];
        if (!o->top || (o->clean && !turn_busy(ed, o) && (!room || room->top)))
            room = o;
    }
    if (!room)
        return NULL;
    TermPane *tp[64];
    for (size_t i = 0, n = editor_terms(ed, tp, 64); i < n; i++)
        if (tp[i]->turn == (int)(room - ed->turns->t) + 1)
            tp[i]->turn = 0;
    drop(room);
    const char *cache = getenv("XDG_CACHE_HOME"), *home = getenv("HOME");
    int own = cache && cache[0] == '/';
    if (!own && !home)
        return NULL;
    int n = snprintf(room->base, sizeof room->base, "%s%s/soap/review/%ld-%d", own ? cache : home,
                     own ? "" : "/.cache", (long)getpid(), (int)(room - ed->turns->t));
    snprintf(room->view, sizeof room->view, "%s.view", room->base);
    if (n >= (int)sizeof room->base || conf_make_parent_dirs(room->base) < 0 ||
        !(room->top = strdup(top)))
        return NULL;
    if (first)
        sweep(room->base);
    return room;
}

int turn_start(SoapEditor *ed, const char *dir, const char *who)
{
    char *top = git_find_top(dir);
    Turn *t = top ? slot_for(ed, top) : NULL;
    free(top);
    if (!t)
        return -1;
    runner_job_stop(&t->job);
    forget_undo(t);
    t->ready = t->clean = 0;
    t->changed = 0;
    snprintf(t->who, sizeof t->who, "%s", who);
    time_t now = time(NULL);
    struct tm tm;
    if (!localtime_r(&now, &tm) || !strftime(t->since, sizeof t->since, "%H:%M", &tm))
        t->since[0] = '\0';
    /* From the user's index git knows which files are unchanged without reading them. */
    AiGit g = { .cwd = t->top[0] ? t->top : "/" };
    AiStrBuf path = { 0 }; /* freed below */
    remove_index(t->base);
    if (ai_git_line(&g, &path, NULL, "rev-parse", "--git-path", "index", NULL) == 0) {
        char full[8192]; /* it may be relative to the top */
        const char *p = ai_strbuf_str(&path);
        snprintf(full, sizeof full, "%s%s%s", p[0] == '/' ? "" : t->top, p[0] == '/' ? "" : "/", p);
        copy_file(full, t->base); /* none yet: an empty one is made */
    }
    ai_strbuf_free(&path);
    if (turn_job(t, 0) < 0)
        return -1;
    /* The program is told only after this: usually the baseline is done by then.
     * In a huge repository it goes on in the background, before an agent has
     * thought about its first edit. */
    for (long long end = now_ms() + BASELINE_WAIT_MS; t->job.pid && now_ms() < end;) {
        struct pollfd p = { .fd = t->job.fd, .events = POLLIN };
        poll(&p, 1, 10);
        if (runner_job_pump(&t->job))
            turn_job_done(t);
    }
    return 0;
}

/* ---- finding one --------------------------------------------------------------------------------- */

const Turn *turn_waiting(const SoapEditor *ed)
{
    Turn *t = turn_of(ed, ed->git.top); /* the one you look at first */
    for (size_t i = 0; ed->turns && !(t && t->changed) && i < TURNS_MAX; i++)
        t = &ed->turns->t[i];
    return t && t->changed ? t : NULL;
}

Turn *turn_here(SoapEditor *ed)
{
    char dir[4096];
    if (!window_dir(ed, dir, sizeof dir))
        snprintf(dir, sizeof dir, "%s", ed->tree.root.path ? ed->tree.root.path : ".");
    char *top = git_find_top(dir);
    Turn *t = turn_of(ed, top);
    free(top);
    const Turn *other = t && !t->clean ? NULL : turn_waiting(ed);
    return other ? &ed->turns->t[other - ed->turns->t] : t;
}

/* ---- your own saves ---------------------------------------------------------------------------------- */

Turn *turn_before_save(SoapEditor *ed, const char *path)
{
    if (!ed->turns)
        return NULL;
    for (size_t i = 0; i < TURNS_MAX; i++) {
        Turn *t = &ed->turns->t[i];
        size_t n = t->top ? strlen(t->top) : 0;
        if (!t->top || strncmp(path, t->top, n) != 0 || path[n] != '/')
            continue;
        AiGit g = { .cwd = t->top[0] ? t->top : "/", .index = t->base };
        AiStrBuf out = { 0 }; /* freed below */
        int rc = !t->ready ? -1 : ai_git_line(&g, &out, NULL, "ls-files", "-m", "-o",
                                              "--exclude-standard", "--", path + n + 1, NULL);
        int same = rc == 0 && out.len == 0;
        ai_strbuf_free(&out);
        return same ? t : NULL;
    }
    return NULL;
}

void turn_after_save(Turn *t, const char *path)
{
    AiGit g = { .cwd = t->top[0] ? t->top : "/", .index = t->base };
    ai_git_line(&g, NULL, NULL, "add", "--", path + strlen(t->top) + 1, NULL);
}

/* ---- differences ---------------------------------------------------------------------------------------- */

/* Make t->view: the baseline, and the names of files it does not know. */
static int look(Turn *t, AiGit *g, AiStrBuf *why)
{
    *g = (AiGit){ .cwd = t->top[0] ? t->top : "/", .index = t->view };
    if (t->job.pid && !t->counting)
        ai_strbuf_puts(why, "still taking in how the files were: try again in a moment");
    else if (!t->ready)
        ai_strbuf_puts(why, "git could not take in how the files were");
    if (why->len)
        return -1;
    runner_job_stop(&t->job); /* this counts too */
    remove_index(t->view);
    if (access(t->base, F_OK) == 0 && copy_file(t->base, t->view) < 0) {
        ai_strbuf_printf(why, "cannot write %s: %s", t->view, strerror(errno));
        return -1;
    }
    /* It fails for one file it cannot read; the others are there all the same. */
    ai_git_line(g, NULL, NULL, "add", "--intent-to-add", "--ignore-removal",
                "--ignore-errors", "--", ".", NULL);
    return 0;
}

#define DIFF "diff", "--no-color", "--no-ext-diff", "--no-textconv", "--no-renames", \
             "--ignore-submodules=dirty", "--src-prefix=a/", "--dst-prefix=b/"

int turn_diff(Turn *t, AiStrBuf *text, AiStrBuf *names, AiStrBuf *why)
{
    static const char *const show[] = { DIFF, "--stat=100", "--patch", NULL };
    static const char *const list[] = { DIFF, "--name-only", "-z", NULL };
    AiGit g;
    if (look(t, &g, why) < 0 || ai_git(&g, show, text, why) != 0 ||
        ai_git(&g, list, names, why) != 0)
        return -1;
    t->changed = count_names(ai_strbuf_str(names), names->len);
    t->clean = t->changed == 0;
    return 0;
}

int turn_file_patch(Turn *t, const char *path, AiStrBuf *out, AiStrBuf *why)
{
    const char *args[] = { DIFF, "--binary", path ? "--" : NULL, path, NULL };
    AiGit g;
    return look(t, &g, why) < 0 || ai_git(&g, args, out, why) != 0 ? -1 : 0;
}

/* In the baseline, or in the files; forwards or backwards. */
static int apply(Turn *t, const AiStrBuf *patch, int files, int back, AiStrBuf *why)
{
    const char *args[6] = { "apply", "--whitespace=nowarn" };
    size_t n = 2;
    AiGit g = { .cwd = t->top[0] ? t->top : "/", .index = files ? t->view : t->base,
                .input = patch };
    if (!files)
        args[n++] = "--cached";
    if (back)
        args[n++] = "--reverse";
    args[n++] = "-";
    return ai_git(&g, args, NULL, why) == 0 ? 0 : -1;
}

int turn_apply(Turn *t, AiStrBuf *patch, int reject, AiStrBuf *why)
{
    if (apply(t, patch, reject, reject, why) < 0)
        return -1;
    if (t->nundo == TURN_UNDO) {
        ai_strbuf_free(&t->undo[0].patch);
        memmove(t->undo, t->undo + 1, --t->nundo * sizeof *t->undo);
    }
    t->undo[t->nundo++] = (TurnStep){ *patch, reject };
    *patch = (AiStrBuf){ 0 };
    return 0;
}

int turn_undo(Turn *t, int *rejected, AiStrBuf *why)
{
    if (!t->nundo)
        return 0;
    TurnStep *s = &t->undo[t->nundo - 1];
    *rejected = s->rejected;
    if (apply(t, &s->patch, s->rejected, !s->rejected, why) < 0)
        return -1;
    ai_strbuf_free(&s->patch);
    t->nundo--;
    return 1;
}
