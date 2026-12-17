/* test_ai_orch.c — several agents in one session: each with its own curl,
 * commands and Transcript, all in one poll(); one that waits for the user
 * does not stop the others. The model is a fake curl that answers each agent
 * by its task. */
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ai.h"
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

static SoapEditor *squad_editor(void)
{
    SoapEditor *ed = ai_editor(BY_TASK);
    conf("[exec]\nallow = ./both\nask = ./ask\n");
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        char name[64];
        snprintf(name, sizeof name, "ai/n.%s", names[i]);
        unlink(tmp_path(name));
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
    finish(ed);
}

void run_ai_orch_tests(void)
{
    RUN(test_orch_three);
}
