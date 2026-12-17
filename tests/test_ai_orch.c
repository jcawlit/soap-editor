/* test_ai_orch.c — several agents in one session: each with its own curl,
 * commands and Transcript, all in one poll(); one that waits for the user
 * does not stop the others. The model is a fake curl that answers each agent
 * by its task. */
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ai.h"
#include "ai_brief.h"
#include "ai_ui.h"
#include "editor.h"
#include "editor_refresh.h"
#include "keymap.h"
#include "term.h"
#include "test.h"
#include "test_ai_help.h"

/* Request n of the agent whose task has "NAME-task" gets sse.NAME.n. */
#define BY_TASK "b=\"$d/req.$$\"\ncat > \"$b\"\nk=lead\n" \
                "for a in alpha beta gamma; do grep -q \"$a-task\" \"$b\" && k=$a; done\n" \
                "n=$(cat \"$d/n.$k\" 2>/dev/null || echo 0)\nn=$((n+1))\necho $n > \"$d/n.$k\"\n" \
                "mv \"$b\" \"$d/body.$k.$n\"\ncat \"$d/sse.$k.$n\"" OK_STATUS
#define RUN_CMD(cmd) CALL(0, "r", "run_cmd", "{\\\"cmd\\\":\\\"" cmd "\\\"}")

static const char *const names[] = { "lead", "alpha", "beta", "gamma" };

static void reply(const char *who, int n, const char *sse)
{
    char name[64];
    snprintf(name, sizeof name, "ai/sse.%s.%d", who, n);
    write_file(tmp_path(name), sse);
}

static const char *sent(const char *who, int n)
{
    char name[64];
    snprintf(name, sizeof name, "ai/body.%s.%d", who, n);
    return read_file(tmp_path(name));
}

static void script(const char *name, const char *text)
{
    char all[1024];
    snprintf(all, sizeof all, "#!/bin/sh\n%s\n", text);
    write_file(tmp_path(name), all);
    chmod(tmp_path(name), 0700);
}

static void fresh(void)
{
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        for (int n = 0; n < 4; n++) {
            char name[64];
            snprintf(name, sizeof name, n ? "ai/sse.%s.%d" : "ai/n.%s", names[i], n);
            unlink(tmp_path(name));
        }
}

static SoapEditor *squad_editor(void)
{
    fresh();
    SoapEditor *ed = ai_editor(BY_TASK);
    conf("[exec]\nallow = ./both\nask = ./ask\n");
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        char name[64];
        snprintf(name, sizeof name, "%s.on", names[i]);
        unlink(tmp_path(name));
    }
    /* Both of them must run at once for either to meet the other. */
    script("both", "touch \"$1.on\"; i=0\n"
                   "while [ ! -e \"$2.on\" ] && [ $i -lt 250 ]; do sleep 0.02; i=$((i+1)); done\n"
                   "[ -e \"$2.on\" ] && echo met || echo alone");
    script("ask", "echo asked");
    return ed;
}

static const AiSession *part(const SoapEditor *ed, size_t k) { return ai_agent_part(ed->ai, k); }

static void spawn(SoapEditor *ed, const char *line, int ok)
{
    ask(ed, line);
    CHECK(ok ? !ed->msg_error : ed->msg_error);
    if (!ok)
        ai_ui_clear_prompt(ed);
    if (ed->mode == MODE_INSERT)
        keymap_handle(ed, KEY_ESC);
}

/* Three agents at once: two run commands that need each other, the third
 * waits for an answer meanwhile, and the lead is not disturbed. */
static void test_orch_three(void)
{
    SoapEditor *ed = squad_editor();
    reply("alpha", 1, RUN_CMD("./both alpha beta"));
    reply("alpha", 2, DELTA("alpha done"));
    reply("beta", 1, RUN_CMD("./both beta alpha"));
    reply("beta", 2, DELTA("beta done"));
    reply("gamma", 1, RUN_CMD("./ask"));
    reply("gamma", 2, DELTA("gamma done"));
    spawn(ed, "/spawn builder alpha-task", 1);
    CHECK(ed->ai->nagents == 2 && has(ed->msg, "#2 builder2 works on it"));
    spawn(ed, "/spawn builder beta-task", 0); /* the same scope: it would collide */
    CHECK(has(ed->msg, "[agent.builder2] and [agent.builder3] may both write anywhere"));
    spawn(ed, "/spawn builder --compete beta-task", 1);
    spawn(ed, "/spawn builder --compete gamma-task", 1);
    spawn(ed, "/spawn boss x", 0);
    CHECK(has(ed->msg, "/spawn builder|reviewer|scout"));
    CHECK(ed->ai->nagents == 4 && ed->ai->focus == 0 && ed->ai->state == AI_IDLE);
    spawn(ed, "@all keep it short", 1);                  /* each at work gets it */
    CHECK(has(ed->msg, "To 3 agents") && ed->ai->chat.n == 0 && !has(text_of(ed->ai->prompt), "keep"));
    ed->msg[0] = '\0'; /* as the next key does */

    size_t most = 0;
    for (long long end = now_ms() + 10000; now_ms() < end;) {
        spin_once(ed);
        pid_t groups[AI_AGENTS];
        size_t n = ai_command_groups(ed, groups);
        most = n > most ? n : most;
        if (part(ed, 1)->done && part(ed, 2)->done && part(ed, 3)->state == AI_APPROVE)
            break;
    }
    CHECK(most == 2);                                     /* both commands at once */
    CHECK(part(ed, 1)->done == 1 && part(ed, 2)->done == 1);
    CHECK(has(sent("alpha", 2), "met") && has(text_of(part(ed, 1)->transcript), "alpha done"));
    CHECK(has(sent("beta", 2), "met") && has(text_of(part(ed, 2)->transcript), "beta done"));
    CHECK(has(sent("alpha", 1), "alpha-task") && !has(sent("alpha", 1), "beta-task"));
    CHECK(has(sent("alpha", 2), "keep it short") && has(sent("beta", 2), "keep it short"));
    CHECK(!has(transcript(ed), "alpha") && ed->ai->chat.n == 0); /* the lead's */
    /* gamma waits, but asks nobody while it is not in focus */
    CHECK(part(ed, 3)->state == AI_APPROVE && ed->mode != MODE_AI_APPROVE);
    CHECK(has(ed->msg, "#4 builder4 asks to run a command"));

    Buffer *lead = ed->ai->transcript;
    CHECK(ai_orch_focus(ed, 3) == 0 && ed->ai->focus == 3);
    CHECK(pane_with(ed, ed->ai->transcript) != SIZE_MAX && pane_with(ed, lead) == SIZE_MAX);
    CHECK(has(transcript(ed), "gamma-task"));
    for (long long end = now_ms() + 2000; ed->mode != MODE_AI_APPROVE && now_ms() < end;)
        spin_once(ed);
    CHECK(ed->mode == MODE_AI_APPROVE);
    ed->ai->run.since -= AI_APPROVE_PAUSE_MS;
    keymap_handle(ed, 'n');
    CHECK(spin(ed) && has(transcript(ed), "gamma done") && ed->ai->done == 1);
    CHECK(!has(transcript(ed), "asked"));                /* refused */
    CHECK(ai_orch_focus(ed, 9) < 0 && has(ed->msg, "There is no agent #10"));
    CHECK(ai_orch_focus(ed, 0) == 0 && pane_with(ed, lead) != SIZE_MAX);
    spawn(ed, "@all anyone?", 0);
    CHECK(has(ed->msg, "No agent is at work"));
    finish(ed);
}

#define EDIT(id, path, from, to) \
    CALL(0, id, "edit_file", "{\\\"path\\\":\\\"" path "\\\",\\\"old_str\\\":\\\"" from \
         "\\\",\\\"new_str\\\":\\\"" to "\\\"}")

#define SECTIONS(alpha_write) "# Mission: Two at once\n" \
    "[agent.alpha]\nrole = builder\nwrite = " alpha_write "\nsteps = alpha-task\n" \
    "[agent.beta]\nrole = builder\nwrite = other.c\nsteps = beta-task\n" \
    "[agent.gamma]\nrole = reviewer\nafter = alpha, beta\nsteps = gamma-task\n"

/* In the repository, with this Brief. */
static SoapEditor *brief_editor(const char *text)
{
    fresh();
    SoapEditor *ed = repo_editor(BY_TASK);
    AiBriefError err;
    ai_brief_free(&ed->ai->brief);
    CHECK(ai_brief_parse(&ed->ai->brief, text, strlen(text), &err) == 0);
    ai_brief_changed(ed, 0);
    spin_once(ed);
    return ed;
}

/* Go with [agent.NAME] sections: the builders at once, each in a worktree
 * of its own, the reviewer when both are done, with what they changed. */
static void test_orch_brief(void)
{
    SoapEditor *ed = brief_editor(SECTIONS("other.c"));
    ask(ed, "/go"); /* they would both write other.c */
    CHECK(ed->msg_error && has(ed->msg, "[agent.alpha] (other.c) and [agent.beta] (other.c)"));
    CHECK(ed->ai->nagents == 1);
    finish(ed);

    ed = brief_editor(SECTIONS("code.c"));
    reply("alpha", 1, EDIT("a", "code.c", "9\\\\n", "nine\\\\n"));
    reply("alpha", 2, DELTA("alpha done"));
    reply("beta", 1, EDIT("b", "other.c", "y\\\\n", "why\\\\n"));
    reply("beta", 2, DELTA("beta done"));
    reply("gamma", 1, DELTA("looks fine"));
    ai_ui_clear_prompt(ed);
    ask(ed, "/go");
    CHECK(!ed->msg_error && has(ed->msg, "Launched 2 agents, the others wait for them"));
    CHECK(ed->ai->nagents == 4 && !part(ed, 3)->launched && ed->ai->state == AI_IDLE);
    CHECK(part(ed, 1)->state != AI_IDLE && part(ed, 2)->state != AI_IDLE);
    spin_once(ed);
    CHECK(has(text_of(ed->ai->mission), "SQUAD (2 at work)") &&
          has(text_of(ed->ai->mission), " 4 gamma      \xe2\x97\x8b waits for alpha, beta"));
    for (long long end = now_ms() + 10000; part(ed, 3)->done == 0 && now_ms() < end;)
        spin_once(ed);
    CHECK(part(ed, 1)->done == 1 && part(ed, 2)->done == 1 && part(ed, 3)->done == 1);
    const char *review = sent("gamma", 1);
    CHECK(has(review, "## alpha: 1 change") && has(review, "+nine"));
    CHECK(has(review, "## beta: 1 change") && has(review, "+why"));
    CHECK(part(ed, 3)->mode == AI_SCOPE && part(ed, 1)->mode == AI_RUN);
    CHECK(strcmp(part(ed, 1)->work.path, part(ed, 2)->work.path) != 0); /* a worktree each */
    CHECK(!strcmp(read_file(IN_REPO("code.c")), TEN));  /* nothing landed */

    /* the Squad: 1-6 or Enter on a line puts an agent in focus */
    spin_once(ed);
    Buffer *m = ed->ai->mission;
    CHECK(has(text_of(m), "SQUAD (0 at work)") && has(text_of(m), "\xe2\x96\xb8" "1 lead"));
    CHECK(has(text_of(m), " 2 alpha      ") && has(text_of(m), "\xe2\x9c\x93 done"));
    focus(ed, m);
    type(ed, "2");
    CHECK(ed->ai->focus == 1 && has(ed->msg, "#2 alpha in focus") && ed->count == 0);
    CHECK(has(transcript(ed), "Carry out the Mission Brief") && pane_with(ed, ed->ai->transcript) != SIZE_MAX);
    CHECK(has(text_of(m), "\xe2\x96\xb8" "2 alpha") && has(text_of(m), "#2 alpha   [RUN"));
    CHECK(drawn(ed, "[AI #2 alpha:RUN"));
    m->cur = (Pos){ 3, 0 };                              /* " 3 beta ..." */
    keymap_handle(ed, KEY_ENTER);
    CHECK(ed->ai->focus == 2 && has(ed->msg, "#3 beta in focus"));
    type(ed, "5");
    CHECK(ed->ai->focus == 2 && has(ed->msg, "There are 4 agents"));
    type(ed, "1");
    CHECK(ed->ai->focus == 0);

    /* /term #2 opens where alpha works; /land all lands each in turn */
    write_file(tmp_path("ai/sh"), "#!/bin/sh\npwd > \"$0.cwd\"\n");
    chmod(tmp_path("ai/sh"), 0700);
    unlink(tmp_path("ai/sh.cwd"));
    setenv("SHELL", tmp_path("ai/sh"), 1);
    spawn(ed, "/term #2", 1);
    for (long long end = now_ms() + 3000; now_ms() < end && access(tmp_path("ai/sh.cwd"), F_OK);)
        spin_once(ed);
    char want[1100];
    snprintf(want, sizeof want, "%s\n", part(ed, 1)->work.root);
    CHECK_STR(read_file(tmp_path("ai/sh.cwd")), want);
    setenv("SHELL", "/bin/sh", 1);
    spawn(ed, "/land #9", 0);
    CHECK(has(ed->msg, "No agent is called #9: #1-#4"));
    spawn(ed, "/land all", 1);
    CHECK(has(ed->msg, "Landed #2 alpha, #3 beta: on disk, not staged"));
    CHECK(has(read_file(IN_REPO("code.c")), "8\nnine\n10") && !strcmp(read_file(IN_REPO("other.c")), "x\nwhy\n"));
    spawn(ed, "/land all", 1);
    CHECK(has(ed->msg, "No agent has edits to land"));
    finish(ed);
    rm_rf(tmp_path("repo"));
}

/* /land all lands one agent after another, and stops at the first that
 * cannot: two that competed on the same line. /drop #N drops one. */
static void test_orch_land_in_turn(void)
{
    static const char brief[] = "# Mission: Two ways\n"
        "[agent.alpha]\nrole = builder\nmode = compete\nwrite = code.c\nsteps = alpha-task\n"
        "[agent.beta]\nrole = builder\nmode = compete\nwrite = code.c\nsteps = beta-task\n"
        "[agent.gamma]\nrole = builder\nwrite = other.c\nsteps = gamma-task\n";
    SoapEditor *ed = brief_editor(brief);
    reply("alpha", 1, EDIT("a", "code.c", "9\\\\n", "nine\\\\n"));
    reply("alpha", 2, DELTA("alpha done"));
    reply("beta", 1, EDIT("b", "code.c", "9\\\\n", "NINE\\\\n"));
    reply("beta", 2, DELTA("beta done"));
    reply("gamma", 1, EDIT("g", "other.c", "y\\\\n", "why\\\\n"));
    reply("gamma", 2, DELTA("gamma done"));
    ai_ui_clear_prompt(ed);
    ask(ed, "/go");
    CHECK(has(ed->msg, "Launched 3 agents"));
    for (long long end = now_ms() + 10000; now_ms() < end;) {
        spin_once(ed);
        if (part(ed, 1)->done && part(ed, 2)->done && part(ed, 3)->done)
            break;
    }
    spawn(ed, "/drop gamma", 1);                          /* once more to do it */
    CHECK(has(ed->msg, "once more to do it"));
    spawn(ed, "/drop gamma", 1);
    CHECK(has(ed->msg, "Dropped the AI's copy"));
    spawn(ed, "/land all", 0);
    CHECK(has(ed->msg, "Landed #2 alpha; then #3 beta: Landed with conflicts"));
    CHECK(has(read_file(IN_REPO("code.c")), "<<<<<<<") && !strcmp(read_file(IN_REPO("other.c")), "x\ny\n"));
    finish(ed);
    rm_rf(tmp_path("repo"));
}

/* A reviewer whose builder failed does not start. */
static void test_orch_after_failed(void)
{
    SoapEditor *ed = brief_editor(SECTIONS("code.c"));
    reply("alpha", 1, DELTA("alpha done"));             /* beta gets no answer: it fails */
    ai_ui_clear_prompt(ed);
    ask(ed, "/go");
    for (long long end = now_ms() + 10000; part(ed, 3)->done == 0 && now_ms() < end;)
        spin_once(ed);
    CHECK(part(ed, 1)->done == 1 && part(ed, 2)->done == -1 && part(ed, 3)->done == -1);
    CHECK(!part(ed, 3)->launched && has(text_of(part(ed, 3)->transcript), "beta did not finish well"));
    CHECK(has(ed->msg, "AI #3 beta"));
    finish(ed);
    rm_rf(tmp_path("repo"));
}

void run_ai_orch_tests(void)
{
    RUN(test_orch_three);
    RUN(test_orch_brief);
    RUN(test_orch_land_in_turn);
    RUN(test_orch_after_failed);
}
