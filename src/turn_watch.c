/* turn_watch.c — when does an agent start, and when has it finished? Reads
 * the keys sent to terminals and their output. See turn.h. */
#include "turn.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "editor.h"
#include "editor_git.h"
#include "editor_term.h"
#include "editor_refresh.h"
#include "keymap.h"
#include "term.h"

/* ---- which program is it? ------------------------------------------------------------------ */

static int listed(const char *const *list, const char *name)
{
    for (; *list; list++)
        if (strcmp(*list, name) == 0)
            return 1;
    return 0;
}

/* Started with a task (agy "fix it"), these work without a message typed. */
static const char *const agents[] = {
    "agy", "antigravity", "claude", "codex", "gemini", "opencode", "aider", "cursor-agent",
    "copilot", "goose", "amp", "crush", "droid", "qwen", NULL
};
/* What you do in these is your own work. */
static const char *const no_agents[] = {
    "soap", "vi", "vim", "nvim", "nano", "emacs", "hx", "helix", "micro", "less", "more", "man",
    "top", "htop", "git", "lazygit", "ssh", "tmux", "fzf", "sudo", NULL
};

/* ---- events ----------------------------------------------------------------------------------- */

/* `tp` was told to do something. Take a baseline, unless there is still
 * something to review or somebody at work: then it stays the one before that. */
static void begin(SoapEditor *ed, TermPane *tp, const char *who, long long now)
{
    char dir[4096], link[64];
    snprintf(link, sizeof link, "/proc/%ld/cwd", (long)tp->front);
    ssize_t n = readlink(link, dir, sizeof dir - 1);
    if (n <= 0)
        return;
    dir[n] = '\0';
    char *top = git_find_top(dir); /* freed below */
    const char *home = getenv("HOME");
    Turn *t = turn_of(ed, top);
    int keep = t && (t->job.pid || turn_busy(ed, t) || (t->ready && !t->clean));
    if (top && !keep && !(home && strcmp(top, home) == 0)) /* all of your home: too much */
        t = turn_start(ed, dir, who) == 0 ? turn_of(ed, top) : NULL;
    free(top);
    if (!t)
        return;
    tp->turn = (int)(t - ed->turns->t) + 1;
    tp->turn_wait = 1;
    tp->turn_sent = now;
}

const char *turn_agent(size_t i)
{
    return i < sizeof agents / sizeof *agents ? agents[i] : NULL;
}

void turn_key(SoapEditor *ed, TermPane *tp, int key)
{
    char who[32];
    tp->typed_at = now_ms();
    if (key != KEY_ENTER || termpane_at_prompt(tp))
        return;
    tp->front = termpane_front(tp);
    termpane_program(tp, who, sizeof who);
    if (who[0] && !listed(no_agents, who))
        begin(ed, tp, who, tp->typed_at);
}

#define ECHO_MS 1000 /* output this soon after a key is what you type */

void turn_output(SoapEditor *ed, TermPane *tp, long long now)
{
    pid_t front = termpane_front(tp);
    if (front > 0 && front != tp->front) { /* another program: an agent with a task? */
        char who[32];
        tp->front = front;
        if (front != tp->pid) /* else it ended: its changes are counted soon */
            tp->turn = 0;
        termpane_program(tp, who, sizeof who);
        if (listed(agents, who))
            begin(ed, tp, who, now);
    }
    if (!tp->turn)
        return;
    if (tp->vt.bell && tp->turn_wait)
        tp->turn_sent = 0; /* it says itself that it is done: see done_at() */
    else if (now - tp->typed_at > ECHO_MS && !termpane_at_prompt(tp))
        tp->turn_wait = 1; /* it goes on */
}

#define QUIET_MS 3000 /* no output for so long: it has finished, or asks something */
#define PROMPT_MS 500 /* the shell is back */

/* When `tp` counts as finished if nothing happens until then; 0 = it is not working. */
static long long done_at(const TermPane *tp)
{
    if (!tp->turn || !tp->turn_wait)
        return 0;
    long long last = tp->last_output > tp->turn_sent ? tp->last_output : tp->turn_sent;
    return last + (!tp->turn_sent || termpane_at_prompt(tp) ? PROMPT_MS : QUIET_MS);
}

const char *turn_review_key(const SoapEditor *ed, char *out, size_t cap)
{
    return keymap_label(ed, KM_NORMAL, "review", out, cap) < 0 ? ":review" : out;
}

static void announce(SoapEditor *ed, const Turn *t)
{
    char key[32];
    if (!t->changed || ed->msg[0] || editor_prompting(ed))
        return;
    editor_msg(ed, "%s changed %zu file%s  ·  %s shows what", t->who, t->changed,
               t->changed == 1 ? "" : "s", turn_review_key(ed, key, sizeof key));
}

int turn_tick(SoapEditor *ed, long long now)
{
    TermPane *tp[64];
    int redraw = 0;
    if (!ed->turns)
        return 0;
    for (size_t i = 0, n = editor_terms(ed, tp, 64); i < n; i++) {
        long long at = done_at(tp[i]);
        Turn *t = at ? &ed->turns->t[tp[i]->turn - 1] : NULL;
        if (!t || now < at || t->job.pid)
            continue;
        tp[i]->turn_wait = 0;
        if (t->ready)
            turn_job(t, 1);
    }
    for (size_t i = 0; i < TURNS_MAX; i++) {
        Turn *t = &ed->turns->t[i];
        size_t before = t->changed;
        if (!t->job.pid || !runner_job_pump(&t->job) || !turn_job_done(t) || t->changed == before)
            continue;
        announce(ed, t);
        redraw = 1;
    }
    return redraw;
}

int turn_timeout(const SoapEditor *ed, long long now)
{
    TermPane *tp[64];
    long long best = -1;
    if (!ed->turns)
        return -1;
    for (size_t i = 0; i < TURNS_MAX; i++)
        if (ed->turns->t[i].job.pid)
            return 30; /* look whether it is done */
    for (size_t i = 0, n = editor_terms(ed, tp, 64); i < n; i++) {
        long long at = done_at(tp[i]), left = at > now ? at - now : 0;
        if (at && (best < 0 || left < best))
            best = left;
    }
    return best > INT_MAX ? INT_MAX : (int)best;
}
