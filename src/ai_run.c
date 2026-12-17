/* ai_run.c — run a command for the AI and give it the result. See ai_run.h. */
#include "ai_run.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"
#include "editor_refresh.h"

#define PUMP_BYTES (64u << 10) /* read at once, so that keys get their turn */
#define REST_BYTES (1u << 20)  /* read at most after the program has ended */
#define NAMES_MAX 10           /* files named as unsaved */
#define RUN_SENT (12u << 10)   /* bytes of output that are sent; the log has all */

/* ---- what it does not see ------------------------------------------------------------ */

static void name_file(AiRun *run, const char *rel)
{
    if (run->nunseen++ >= NAMES_MAX)
        return;
    ai_strbuf_puts(&run->unseen, run->unseen.len ? "; " : "");
    ai_strbuf_add_line(&run->unseen, rel, strlen(rel), 120);
}

/* A Buffer can be in several windows: is this its first time? */
static int first_time(const SoapEditor *ed, const Buffer *b, size_t it)
{
    size_t before = 0;
    const Buffer *other;
    while ((other = layout_next_buffer(&ed->layout, &before)) != NULL && before < it)
        if (other == b)
            return 0;
    return 1;
}

/* Which files are newer in soap than on disk? In a worktree the command sees
 * the AI's own copies, so the user's do not matter. */
static void find_unseen(SoapEditor *ed)
{
    const AiSession *ai = ed->ai;
    AiRun *run = &ed->ai->run;
    ai_strbuf_clear(&run->unseen);
    run->nunseen = 0;
    const Buffer *b;
    if (ai->work.kind == AI_WT_GIT)
        return;
    for (size_t it = 0; (b = layout_next_buffer(&ed->layout, &it)) != NULL;) {
        const char *rel = b->kind == BUF_FILE && b->path && buffer_unsaved(b)
                              ? ai_policy_inside(ai->root, b->path) : NULL;
        if (rel && first_time(ed, b, it))
            name_file(run, rel);
    }
    if (run->nunseen > NAMES_MAX)
        ai_strbuf_printf(&run->unseen, "; and %zu more", run->nunseen - NAMES_MAX);
}

/* ---- the result -------------------------------------------------------------------------- */

static void forget(AiRun *run)
{
    free(run->cmd);
    run->cmd = NULL;
    ai_strbuf_free(&run->shown);
    ai_strbuf_free(&run->unseen);
    ai_strbuf_free(&run->out);
    run->nunseen = run->dropped = 0;
    run->late = run->told = run->seen = 0;
    run->asks = NULL;
}

void ai_run_free(AiRun *run)
{
    ai_proc_kill(&run->proc);
    forget(run);
}

static void put_output(const AiRun *run, AiStrBuf *out)
{
    const char *s = ai_strbuf_str(&run->out);
    size_t cut = run->dropped ? AI_RUN_OUTPUT / 2 : 0; /* where take() left a gap */
    ai_strbuf_add_clean(out, s, cut);
    if (cut)
        ai_strbuf_printf(out, "\n[... %zu bytes of output dropped ...]\n", run->dropped);
    ai_strbuf_add_clean(out, s + cut, run->out.len - cut);
    if (!run->out.len)
        ai_strbuf_puts(out, "[no output]");
}

/* Give the call its result: what the files were, how it ended, its output. */
static void deliver(SoapEditor *ed, const char *how, const char *after)
{
    AiRun *run = &ed->ai->run;
    AiBlock *b = ai_chat_next_call(&ed->ai->chat);
    AiToolResult r = { .most = RUN_SENT }; /* freed below */
    if (run->nunseen)
        ai_strbuf_printf(&r.text, "[soap: ran on the files on disk, without the unsaved edits in %s]\n",
                         ai_strbuf_str(&run->unseen));
    double s = (double)(now_ms() - run->started) / 1000;
    ai_strbuf_printf(&r.text, "[%s · %.1fs]\n", how, s);
    put_output(run, &r.text);
    ai_strbuf_puts(&r.text, after);
    ai_strbuf_printf(&r.brief, "%s · %.1fs", how, s);
    if (run->nunseen)
        ai_strbuf_printf(&r.brief, ", without %zu unsaved file%s", run->nunseen,
                         run->nunseen == 1 ? "" : "s");
    if (r.text.oom || run->out.oom) {
        ai_strbuf_free(&r.text);
        ai_strbuf_puts(&r.text, "Error: out of memory");
    }
    if (b)
        ai_agent_result(ed, b, &r);
    ai_tool_result_free(&r);
}

/* It did not run. */
static void fail_call(SoapEditor *ed, const char *why, const char *brief)
{
    AiToolResult r = { .failed = 1 }; /* freed below */
    AiBlock *b = ai_chat_next_call(&ed->ai->chat);
    ai_strbuf_printf(&r.text, "Error: %s", why);
    ai_strbuf_puts(&r.brief, brief);
    if (b)
        ai_agent_result(ed, b, &r);
    ai_tool_result_free(&r);
    forget(&ed->ai->run);
    ed->ai->state = AI_TOOLS; /* on to the next call */
}

/* ---- starting ------------------------------------------------------------------------------- */

void ai_run_call(SoapEditor *ed, AiToolResult *r)
{
    AiRun *run = &ed->ai->run;
    forget(run);
    run->cmd = r->cmd;
    r->cmd = NULL;
    run->asks = r->asks;
    run->scopable = r->scopable;
    ai_strbuf_puts(&run->shown, run->cmd);
    find_unseen(ed);
    if (run->shown.oom || run->unseen.oom)
        fail_call(ed, "out of memory", "out of memory");
    else if (!run->asks)
        ai_run_start(ed);
    else
        ed->ai->state = AI_APPROVE;
}

/* Still allowed? The mode may have changed while the question was open. */
static const char *refused(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiShell sh; /* freed below */
    const char *why;
    ai_brief_sync(ed);
    if (ai_shell_parse(&sh, ai->run.cmd, strlen(ai->run.cmd), &why) < 0)
        return why;
    AiExec e = ai_policy_exec(&ai->conf, &ai->brief, &sh, ai->mode == AI_SCOPE);
    ai_shell_free(&sh);
    return e.tier == AI_TIER_DENY ? e.why : NULL;
}

void ai_run_start(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiRun *run = &ai->run;
    char *argv[] = { "/bin/sh", "-c", run->cmd, NULL };
    AiSpawn s = { .argv = argv, .cwd = ai_tool_env(ed).root, .merge = 1,
                  .drop_env = ai->conf.api_key_env[0] ? ai->conf.api_key_env : NULL };
    const char *why = refused(ed);
    find_unseen(ed);
    if (why) {
        fail_call(ed, why, "not allowed");
        return;
    }
    if (ai_proc_start(&run->proc, &s) < 0) {
        fail_call(ed, strerror(errno), "cannot start");
        return;
    }
    run->started = now_ms();
    run->deadline = run->started + AI_RUN_MS;
    ai->state = AI_RUNNING;
    if (run->nunseen && ai_ui_on_screen(ed))
        editor_msg(ed, "Running without %zu unsaved file%s: commands see the disk",
                   run->nunseen, run->nunseen == 1 ? "" : "s");
}

void ai_run_refuse(SoapEditor *ed)
{
    fail_call(ed, "the user said no to this command. Do not try it another way; go on without "
                  "it, or ask what to do", "refused");
}

int ai_run_scope(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiShell sh; /* freed below */
    AiStrBuf add = { 0 }; /* freed below */
    const char *why;
    int rc = -1;
    if (ai_shell_parse(&sh, ai->run.cmd, strlen(ai->run.cmd), &why) < 0)
        return -1;
    ai_policy_scope(&ai->conf, &ai->brief, &sh, &add);
    ai_shell_free(&sh);
    for (size_t i = 0; !add.oom && i < add.len; rc = 0) {
        char *nl = memchr(add.s + i, '\n', add.len - i);
        *nl = '\0';
        if (ai_brief_add_run(&ai->brief, add.s + i) < 0) {
            rc = -1;
            break;
        }
        i = (size_t)(nl - add.s) + 1;
    }
    ai_strbuf_free(&add);
    ai_brief_changed(ed, 0);
    return rc;
}

/* ---- while it runs -------------------------------------------------------------------------------- */

/* Read up to `most` bytes of what it printed. */
static size_t take(AiRun *run, size_t most)
{
    char buf[16384];
    size_t got = 0;
    while (run->proc.out >= 0 && got < most) {
        ssize_t n = ai_proc_read(&run->proc.out, buf, sizeof buf);
        if (n <= 0)
            break;
        got += (size_t)n;
        ai_strbuf_add(&run->out, buf, (size_t)n);
        if (run->out.len <= AI_RUN_OUTPUT)
            continue;
        const size_t keep = AI_RUN_OUTPUT / 2, cut = AI_RUN_OUTPUT / 4;
        memmove(run->out.s + keep, run->out.s + keep + cut, run->out.len - keep - cut + 1);
        run->out.len -= cut;
        run->dropped += cut;
    }
    return got;
}

int ai_run_pump(SoapEditor *ed) { return take(&ed->ai->run, PUMP_BYTES) > 0; }

void ai_run_interrupt(SoapEditor *ed)
{
    AiRun *run = &ed->ai->run;
    take(run, REST_BYTES);
    ai_proc_stop(&run->proc, now_ms());
    deliver(ed, "stopped", "\n" AI_INTERRUPTED_TEXT);
}

int ai_run_tick(SoapEditor *ed, long long now)
{
    AiSession *ai = ed->ai;
    AiRun *run = &ai->run;
    if (!run->proc.kill_at && now >= run->deadline) {
        take(run, REST_BYTES);
        run->late = 1;
        ai_proc_stop(&run->proc, now);
    }
    if (ai_proc_exited(&run->proc)) /* first: then nothing it printed can be missed */
        take(run, REST_BYTES);
    if (!ai_proc_tick(&run->proc, now))
        return 0;
    if (ai->mode == AI_RUN)
        ai_review_edited(ed); /* it may have changed files */
    if (ai->state == AI_STOPPING) {
        ai->state = AI_IDLE; /* ai_run_interrupt() gave the result */
        ai_review_flush(ed);
    } else {
        char how[64];
        snprintf(how, sizeof how, "exit %d", run->proc.exit_code);
        deliver(ed, run->late ? "stopped after 10 minutes" : how, "");
        ai->state = AI_TOOLS;
    }
    forget(run);
    editor_refresh_soon(ed); /* and the user's */
    return 1;
}
