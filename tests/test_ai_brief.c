/* test_ai_brief.c — the Mission Brief: reading, writing, update_brief, the
 * questions about its scope; then in the editor, launching it with a clean
 * slate, /run and the budget. The model is a fake curl. */
#include <string.h>
#include <unistd.h>

#include "ai.h"
#include "ai_brief.h"
#include "ai_ui.h"
#include "editor.h"
#include "keymap.h"
#include "term.h"
#include "test.h"
#include "test_ai_help.h"

#define FULL "# Mission: Regex in search_grep\n" \
             "model  = code\n" \
             "base   = HEAD\n" \
             "write  = src/ai_search.c, tests/\n" \
             "run    = make, make test\n" \
             "budget = 20 steps, 60k tok\n" \
             "\n## Steps\n" \
             "[x] 1. Read find()\n" \
             "[>] 2. Use regcomp\n" \
             "[ ] 3. Test it\n" \
             "\n## Codebase Map\n" \
             "- src/ai_search.c:22  find(): the literal loop\n" \
             "- tests/test_ai_tools.c\n"

static const char *round_trip(const char *text)
{
    static char out[4096];
    AiBrief b;
    AiBriefError err;
    AiStrBuf s = { 0 };
    if (ai_brief_parse(&b, text, strlen(text), &err) < 0) {
        snprintf(out, sizeof out, "line %d: %s", err.line, err.msg);
        return out;
    }
    ai_brief_text(&b, &s);
    snprintf(out, sizeof out, "%s", ai_strbuf_str(&s));
    ai_strbuf_free(&s);
    ai_brief_free(&b);
    return out;
}

static void test_brief_parse(void)
{
    CHECK_STR(round_trip(FULL), FULL);                    /* the canonical form stays */
    AiBrief b;
    AiBriefError err;
    CHECK(ai_brief_parse(&b, FULL, strlen(FULL), &err) == 0);
    CHECK_STR(ai_strbuf_str(&b.title), "Regex in search_grep");
    CHECK(b.steps_max == 20 && b.tokens_max == 60000 && b.nsteps == 3 && b.nmap == 2);
    CHECK(b.steps[1].state == AI_STEP_ACTIVE && !strcmp(b.steps[1].text.s, "Use regcomp"));
    CHECK(b.map[0].line == 22 && b.map[1].line == 0 && !strcmp(b.map[0].summary.s, "find(): the literal loop"));
    ai_brief_free(&b);

    /* what users write */
    CHECK_STR(round_trip("#  Fix it  \nwrite = a.c,,b.c   # only these\n## steps\n[ ] do\n[x] 7) done\n"),
              "# Mission: Fix it\nwrite  = a.c, b.c\nrun    = \nbudget = 25 steps, 80k tok\n\n"
              "## Steps\n[ ] 1. do\n[x] 2. done\n\n## Codebase Map\n");
    CHECK_STR(round_trip("budget = 5 step\n"), "# Mission: \nwrite  = \nrun    = \nbudget = 5 steps, 80k tok\n\n"
                                              "## Steps\n\n## Codebase Map\n");
    CHECK(strstr(round_trip("budget = 9k tokens, 3 steps\n"), "budget = 3 steps, 9k tok"));
    CHECK(strstr(round_trip("budget = 1500 tok\n"), "budget = 25 steps, 1500 tok"));
    CHECK(ai_brief_parse(&b, "", 0, &err) == 0 && !b.title.len);
    ai_brief_free(&b);

    static const char *const bad[][2] = {
        { "write = /etc/x\n", "line 1: use a path relative" },
        { "write = ../x\n", "line 1: \"..\" is not allowed" },
        { "colour = red\n", "line 1: unknown key" },
        { "just words\n", "line 1: expected key = value" },
        { "budget = lots\n", "line 1: budget is like" },
        { "base = main\n", "line 1: base is HEAD or auto" },
        { "role = builder\n", "line 1: role, after, mode and steps go in an [agent.NAME] section" },
        { "# M\n[agent.x y]\n", "line 2: an agent's name has letters" },
        { "# M\n[agent.x]\nrole = boss\n", "line 3: role is builder" },
        { "# M\n[agent.x]\n[agent.x]\n", "line 3: there is an agent of that name" },
        { "# M\n[agent.x]\n## Steps\n", "line 3: ## Steps and ## Codebase Map go before" },
        { "# M\n[agent.x]\nafter = y\n", "line 0: [agent.x] waits for y: there is no such agent" },
        { "# M\n[agent.x]\nafter = y\n[agent.y]\nafter = x\n", "line 0: [agent.x] waits for itself" },
        { "## Steps\nsomething\n", "line 2: a step starts with" },
        { "## Steps\n[ ] 3.\n", "line 2: the step says nothing" },
        { "## Plan\n", "line 1: sections are" },
        { "## Map\n- /abs:3\n", "line 2: a map entry needs a path" },
        { "## Map\nsrc/a.c\n", "line 2: a map entry is like" },
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        CHECK(strstr(round_trip(bad[i][0]), bad[i][1]));
}

static int may_write(const char *brief, const char *path)
{
    AiBrief b;
    AiBriefError err;
    CHECK(ai_brief_parse(&b, brief, strlen(brief), &err) == 0);
    int yes = ai_brief_may_write(&b, path);
    ai_brief_free(&b);
    return yes;
}

#define SPLIT "# Mission: Two at once\n" \
              "write  = src/\n" \
              "run    = make\n" \
              "budget = 40 steps, 120k tok\n" \
              "\n## Steps\n" \
              "\n## Codebase Map\n" \
              "\n[agent.search]\n" \
              "role   = builder\n" \
              "model  = code\n" \
              "write  = src/ai_search.c, tests/test_ai_tools.c\n" \
              "steps  = [ ] Add regex, [x] Add tests\n" \
              "\n[agent.spot]\n" \
              "role   = builder\n" \
              "write  = src/ai_spot*.c\n" \
              "budget = 10 steps, 5000 tok\n" \
              "\n[agent.audit]\n" \
              "role   = reviewer\n" \
              "after  = search, spot\n"

/* [agent.NAME] sections: each a Brief of its own that has the rest from the
 * Brief; builders that do not compete write in places of their own. */
static void test_brief_agents(void)
{
    CHECK_STR(round_trip(SPLIT), SPLIT);
    AiBrief b;
    AiBriefError err;
    CHECK(ai_brief_parse(&b, SPLIT, strlen(SPLIT), &err) == 0 && b.nagents == 3);
    const AiBrief *search = ai_brief_agent(&b, "search", 6), *spot = ai_brief_agent(&b, "spot", 4);
    const AiBrief *audit = ai_brief_agent(&b, "audit", 5);
    CHECK(search && spot && audit && !ai_brief_agent(&b, "sea", 3));
    CHECK_STR(ai_strbuf_str(&search->title), "Two at once");          /* from the Brief */
    CHECK_STR(ai_strbuf_str(&search->model), "code");
    CHECK(search->nsteps == 2 && search->steps[1].state == AI_STEP_DONE);
    CHECK(search->steps_max == 40 && spot->steps_max == 10 && spot->tokens_max == 5000);
    CHECK_STR(ai_strbuf_str(&audit->write), "src/\n");               /* not its own: the Brief's */
    CHECK_STR(ai_strbuf_str(&audit->run), "make\n");
    CHECK(audit->role == AI_AGENT_REVIEWER && !strcmp(audit->after.s, "search\nspot\n"));
    CHECK(ai_brief_may_write(spot, "src/ai_spotlight.c") && !ai_brief_may_write(spot, "src/ai.c"));
    char why[200];
    CHECK(!ai_brief_overlap(&b, why, sizeof why));                     /* the reviewer only reads */
    ai_brief_free(&b);

    static const struct { const char *write_a, *write_b, *says; } cases[] = {
        { "src/a.c", "src/a.c", "[agent.a] (src/a.c) and [agent.b] (src/a.c)" },
        { "src/", "src/ai.c", "(src/) and [agent.b] (src/ai.c)" },
        { "src/*.c", "src/ai.c", "(src/*.c) and [agent.b] (src/ai.c)" },
        { "src/ai_*", "src/ai_s*", "may write the same files" },
        { "src/a.c, tests/", "docs/, tests/x.c", "(tests/) and [agent.b] (tests/x.c)" },
        { "src/a.c", "src/b.c", NULL },
        { "src/*.c", "tests/*.c", NULL },
        { "src/a*", "src/b*", NULL },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char text[300];
        snprintf(text, sizeof text, "# M\n[agent.a]\nwrite = %s\n[agent.b]\nwrite = %s\n",
                 cases[i].write_a, cases[i].write_b);
        CHECK(ai_brief_parse(&b, text, strlen(text), &err) == 0);
        int meet = ai_brief_overlap(&b, why, sizeof why);
        CHECK(cases[i].says ? meet && has(why, cases[i].says) : !meet);
        ai_brief_free(&b);
    }
    static const char anywhere[] = "# M\n[agent.a]\n[agent.b]\nwrite = x.c\n";
    CHECK(ai_brief_parse(&b, anywhere, sizeof anywhere - 1, &err) == 0);
    CHECK(ai_brief_overlap(&b, why, sizeof why) && has(why, "[agent.a] and [agent.b] may both write anywhere"));
    ai_brief_free(&b);
    static const char compete[] = "# M\nwrite = src/\n[agent.a]\nmode = compete\n[agent.b]\n";
    CHECK(ai_brief_parse(&b, compete, sizeof compete - 1, &err) == 0);
    CHECK(!ai_brief_overlap(&b, why, sizeof why));                     /* A/B: on purpose */
    ai_brief_free(&b);
}

static void test_brief_scope(void)
{
    CHECK(may_write("", "anything/at/all.c"));            /* no write line: all of it */
    const char *w = "write = src/ai_search.c, tests/, docs/*.md, **/Makefile\n";
    CHECK(may_write(w, "src/ai_search.c") && !may_write(w, "src/ai_search.h"));
    CHECK(may_write(w, "tests/test_ai.c") && may_write(w, "tests/deep/x.c"));
    CHECK(may_write(w, "docs/a.md") && !may_write(w, "docs/wiki/a.md") && !may_write(w, "README.md"));
    CHECK(may_write(w, "Makefile") && may_write(w, "x/y/Makefile"));
    CHECK(may_write("write = *.c\n", "deep/in/a.c") && !may_write("write = *.c\n", "a.h"));

    AiBrief b;
    AiBriefError err;
    const char *r = "run = make, make test, git diff --stat\n";
    CHECK(ai_brief_parse(&b, r, strlen(r), &err) == 0);
    const char *const make[] = { "make", NULL }, *const test[] = { "make", "test", "-j4", NULL };
    const char *const diff[] = { "git", "diff", NULL }, *const maker[] = { "makefoo", NULL };
    const char *const none[] = { NULL };
    CHECK(ai_brief_may_run(&b, make) && ai_brief_may_run(&b, test));
    CHECK(!ai_brief_may_run(&b, diff) && !ai_brief_may_run(&b, maker) && !ai_brief_may_run(&b, none));
    CHECK(ai_brief_add_run(&b, "git diff") == 0 && ai_brief_may_run(&b, diff));
    CHECK(ai_brief_add_run(&b, "git diff") == 0 && ai_brief_add_run(&b, "a, b") < 0);
    AiStrBuf list = { 0 };
    ai_brief_list(&b.run, &list);
    CHECK_STR(ai_strbuf_str(&list), "make, make test, git diff --stat, git diff");
    ai_strbuf_free(&list);
    ai_brief_free(&b);
}

/* update_brief, with these arguments, on this Brief. */
static const char *update(const char *brief, const char *args, int launched)
{
    static char out[4096];
    AiBrief b;
    AiBriefError err;
    AiJson j = { 0 };
    AiStrBuf changed = { 0 }, why = { 0 }, text = { 0 };
    CHECK(ai_brief_parse(&b, brief, strlen(brief), &err) == 0);
    CHECK(ai_json_parse(&j, args, strlen(args)) == 0);
    if (ai_brief_update(&b, &j, 0, launched, &changed, &why) < 0) {
        snprintf(out, sizeof out, "Error: %s", ai_strbuf_str(&why));
    } else {
        ai_brief_text(&b, &text);
        snprintf(out, sizeof out, "[%s]\n%s", ai_strbuf_str(&changed), ai_strbuf_str(&text));
    }
    ai_json_free(&j);
    ai_strbuf_free(&changed);
    ai_strbuf_free(&why);
    ai_strbuf_free(&text);
    ai_brief_free(&b);
    return out;
}

static void test_brief_update(void)
{
    CHECK_STR(update("", "{\"title\":\"Regex\",\"write\":[\"src/a.c\",\"tests/\"],\"run\":\"make, make test\","
                         "\"budget\":\"10 steps\",\"steps\":[\"Read it\",\"Change it\"],"
                         "\"map\":[\"src/a.c:3  the loop\"],\"step_active\":1,\"intent\":\"plan\"}", 0),
              "[title, write, run, budget, steps, map, step_active]\n"
              "# Mission: Regex\nwrite  = src/a.c, tests/\nrun    = make, make test\n"
              "budget = 10 steps, 80k tok\n\n## Steps\n[>] 1. Read it\n[ ] 2. Change it\n\n"
              "## Codebase Map\n- src/a.c:3  the loop\n");
    /* launched: steps move on, the map grows, the scope stays */
    CHECK_STR(update(FULL, "{\"step_done\":2,\"step_active\":3,\"map\":[\"src/b.c:9  new\",\"src/ai_search.c:22 again\"]}", 1),
              "[map, step_done, step_active]\n"
              "# Mission: Regex in search_grep\nmodel  = code\nbase   = HEAD\n"
              "write  = src/ai_search.c, tests/\nrun    = make, make test\nbudget = 20 steps, 60k tok\n\n"
              "## Steps\n[x] 1. Read find()\n[x] 2. Use regcomp\n[>] 3. Test it\n\n## Codebase Map\n"
              "- src/ai_search.c:22  find(): the literal loop\n- tests/test_ai_tools.c\n- src/b.c:9  new\n");
    CHECK(strstr(update(FULL, "{\"write\":[\"**\"]}", 1), "Error: the mission runs") &&
          strstr(update(FULL, "{\"write\":[\"**\"]}", 1), "write is the user's"));
    CHECK(strstr(update(FULL, "{\"run\":\"curl\",\"step_done\":1}", 1), "Error: the mission runs"));
    CHECK(strstr(update(FULL, "{\"step_failed\":3}", 1), "[!] 3. Test it"));
    CHECK(strstr(update(FULL, "{\"step_done\":4}", 0), "Error: step_done: the number of a step"));
    CHECK(strstr(update(FULL, "{\"step_done\":\"1\"}", 0), "Error: step_done"));
    CHECK(strstr(update(FULL, "{\"write\":[\"/etc\"]}", 0), "Error: write: use a path relative"));
    CHECK(strstr(update(FULL, "{\"write\":[\"a,b\"]}", 0), "Error: write: an entry has a comma"));
    CHECK(strstr(update(FULL, "{\"write\":7}", 0), "Error: write: a string or an array"));
    CHECK(strstr(update(FULL, "{\"title\":\"two\\nlines\"}", 0), "Error: title: one line"));
    CHECK(strstr(update(FULL, "{\"steps\":[\"ok\",\"two\\nlines\"]}", 0), "Error: steps: a step"));
    CHECK(strstr(update(FULL, "{\"budget\":\"much\"}", 0), "Error: budget: budget is like"));
    CHECK(strstr(update(FULL, "{\"intent\":\"x\"}", 0), "Error: nothing to change"));
    CHECK(strstr(update(FULL, "{\"steps\":[]}", 0), "## Steps\n\n## Codebase Map"));
    CHECK(strstr(update(FULL, "{\"write\":\"\"}", 0), "write  = \n"));
}

/* ---- launching ----------------------------------------------------------------------------- */

#define FIX_B "{\\\"title\\\":\\\"Fix b\\\",\\\"write\\\":[\\\"code.c\\\"],\\\"run\\\":[\\\"make\\\"]," \
              "\\\"steps\\\":[\\\"Change b\\\"],\\\"map\\\":[\\\"code.c:2  b\\\"]}"
#define B_TO_X "{\\\"path\\\":\\\"code.c\\\",\\\"edits\\\":[{\\\"old_str\\\":\\\"int b;\\\"," \
               "\\\"new_str\\\":\\\"int x;\\\"}]}"

/* Questions are answered; a change becomes a Brief; Enter on an empty
 * Prompt launches it, and the model starts with nothing but the Brief. */
static void test_brief_go(void)
{
    conf("");
    write_file(tmp_path("code.c"), "int a;\nint b;\nint c;\n");
    SoapEditor *ed = editor_in(tmp_path("code.c"));
    command(ed, "ai");
    CHECK(ed->ai && ed->ai->mode == AI_SCOPE);              /* how a session starts */
    finish(ed);

    ed = agent_editor();
    ed->ai->mode = AI_SCOPE;
    answer(1, DELTA("b is at code.c:2."));
    answer(2, CALL(0, "b1", "update_brief", FIX_B));
    answer(3, DELTA("The Brief is ready."));
    answer(4, CALL(0, "e1", "edit_file", B_TO_X) CALL(1, "s1", "update_brief", "{\\\"step_done\\\":1}"));
    answer(5, DELTA("Changed b to x in code.c."));
    ask(ed, "where is b?");
    CHECK(spin(ed) && !ai_brief_ready(ed->ai));
    send_prompt(ed);                                       /* nothing to launch yet */
    CHECK(ed->ai->state == AI_IDLE && has(ed->msg, "The Prompt is empty"));
    command(ed, "ai go");
    CHECK(has(ed->msg, "The Brief is empty"));
    ask(ed, "rename b to x");
    CHECK(spin(ed) && ai_brief_ready(ed->ai) && ed->ai->mode == AI_SCOPE);
    CHECK(has(text_of(ed->ai->brief_buf), "# Mission: Fix b"));

    send_prompt(ed);                                       /* Go */
    CHECK(ed->ai->mode == AI_RUN && ed->ai->launched && has(ed->msg, "Launched: Fix b"));
    CHECK(spin(ed) && !ed->ai->failed);
    const char *b = body(4);                               /* the clean slate */
    CHECK(has(b, "You carry out the Mission Brief") && has(b, "\"name\":\"edit_file\""));
    CHECK(count_of(b, "\"role\":\"user\"") == 1 && !has(b, "\"role\":\"assistant\""));
    CHECK(has(b, "The Mission Brief\\n\\n```\\n# Mission: Fix b\\nwrite  = code.c\\nrun    = make\\n"));
    CHECK(has(b, "- code.c:2  b\\n```\\n\\nCarry out the Mission Brief.\""));
    CHECK(!has(b, "where is b") && !has(b, "rename b to x") && !has(b, "The Brief is ready"));
    CHECK(has(transcript(ed), "where is b?") && has(transcript(ed), "Launched: the model starts anew"));
    CHECK_STR(read_file(tmp_path("code.c")), "int a;\nint x;\nint c;\n");
    CHECK(has(text_of(ed->ai->brief_buf), "[x] 1. Change b") && ed->ai->mission_steps == 2);

    answer(6, DELTA("ok"));                                /* and the conversation goes on */
    ask(ed, "thanks");
    CHECK(spin(ed) && count_of(body(6), "\"role\":\"user\"") == 2 && has(body(6), "Changed b to x"));
    finish(ed);
}

/* /run launches at once; the budget stops it, and more budget goes on. */
static void test_brief_run_budget(void)
{
    SoapEditor *ed = agent_editor();
    ed->ai->mode = AI_SCOPE;
    AiBriefError err;
    CHECK(ai_brief_set(&ed->ai->brief, "budget", "1 step, 50k tok", &err) == 0);
    ai_brief_changed(ed, 0);
    answer(1, CALL(0, "r1", "read_file", "{\\\"path\\\":\\\"code.c\\\"}"));
    answer(2, DELTA("Read it."));
    ask(ed, "/run look at code.c");
    CHECK(ed->ai->mode == AI_RUN && has(text_of(ed->ai->brief_buf), "# Mission: look at code.c"));
    CHECK(spin(ed) && ed->ai->failed);
    CHECK(has(transcript(ed), "budget is spent: 1 of 1 steps"));
    CHECK(count_of(body(1), "\"role\":\"user\"") == 1 && has(body(1), "budget = 1 steps, 50k tok"));
    CHECK(has(body(1), "```\\n\\nlook at code.c\""));
    send_prompt(ed);                                       /* still spent */
    CHECK(has(ed->msg, "budget is spent") && ed->ai->state == AI_IDLE);
    CHECK(ai_brief_set(&ed->ai->brief, "budget", "5 steps", &err) == 0);
    ai_brief_changed(ed, 0);
    send_prompt(ed);                                       /* an empty Prompt goes on */
    CHECK(spin(ed) && !ed->ai->failed && has(transcript(ed), "Read it."));

    ed->ai->in = 1000;                                     /* what the server did not have */
    ed->ai->cached = 400;
    ed->ai->out = 100;
    long before = ed->ai->mission_tokens;
    ai_budget_count(ed->ai);
    CHECK(ed->ai->mission_tokens == before + 700);
    ed->ai->mission_tokens = 50000;
    CHECK(ai_budget_spent(ed) && has(ed->msg, "50000 of 50000 tokens"));

    command(ed, "ai! clear");                              /* the Brief stays, the launch not */
    CHECK(!ed->ai->launched && !ai_budget_spent(ed) && ai_brief_ready(ed->ai));
    ask(ed, "/run");
    CHECK(has(ed->msg, "/run needs a task"));
    command(ed, "ai brief");
    type(ed, "ggOmodel = nope");
    keymap_handle(ed, KEY_ESC);
    command(ed, "ai go");
    CHECK(has(ed->msg, "no [model.nope]") && ed->ai->state == AI_IDLE && !ed->ai->launched);
    finish(ed);
}

void run_ai_brief_tests(void)
{
    RUN(test_brief_parse);
    RUN(test_brief_agents);
    RUN(test_brief_scope);
    RUN(test_brief_update);
    RUN(test_brief_go);
    RUN(test_brief_run_budget);
}
