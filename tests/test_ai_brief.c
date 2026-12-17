/* test_ai_brief.c — the Mission Brief: reading, writing, update_brief, and
 * the questions about its scope. No editor. */
#include <string.h>

#include "ai_brief.h"
#include "test.h"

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
        { "role = builder\n", "line 1: this key is for several agents" },
        { "# M\n[agent.x]\n", "line 2: [agent.*] is for several agents" },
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

void run_ai_brief_tests(void)
{
    RUN(test_brief_parse);
    RUN(test_brief_scope);
    RUN(test_brief_update);
}
