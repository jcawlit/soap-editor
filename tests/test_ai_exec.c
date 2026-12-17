/* test_ai_exec.c — which commands the AI may run: splitting, refusing what
 * means something to a shell, the tiers, and what asks first. No process. */
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ai_tools.h"
#include "runner.h"
#include "test.h"

/* ---- splitting ---------------------------------------------------------------------------- */

/* The words as ai_policy_show() writes them, or "!why". Static. */
static const char *split_n(const char *cmd, size_t len)
{
    static char out[8192];
    char **argv;
    const char *why;
    AiStrBuf s = { 0 };
    if (ai_policy_split(cmd, len, &argv, &why) < 0) {
        CHECK(argv == NULL && why != NULL);
        snprintf(out, sizeof out, "!%s", why);
        return out;
    }
    ai_policy_show((const char *const *)argv, &s);
    snprintf(out, sizeof out, "%s", ai_strbuf_str(&s));
    ai_strbuf_free(&s);
    runner_free_args(argv);
    return out;
}

static const char *split(const char *cmd) { return split_n(cmd, strlen(cmd)); }

static void test_ai_split(void)
{
    CHECK_STR(split("make test"), "make test");
    CHECK_STR(split("  git   log\t--oneline "), "!the command has a control character in it");
    CHECK_STR(split("  git   log  -5 "), "git log -5");
    CHECK_STR(split("grep 'a b' \"c d\" e\\ f ''"), "grep 'a b' 'c d' 'e f' ''");
    CHECK_STR(split("echo \"it's\""), "echo 'it'\\''s'");
    CHECK_STR(split("echo * $HOME ~ {a,b} \\x"), "echo '*' '$HOME' '~' '{a,b}' x"); /* literal */
    CHECK_STR(split("echo h\xC3\xA9"), "echo 'h\xC3\xA9'");
    CHECK_STR(split(""), "!the command is empty");
    CHECK_STR(split("   "), "!the command is empty");
    CHECK_STR(split("'' x"), "!the command is empty");
    CHECK_STR(split("echo 'x"), "!a quote is not closed");
    char big[AI_CMD_MAX + 2];
    memset(big, 'a', sizeof big);
    CHECK(split_n(big, AI_CMD_MAX)[0] == 'a');
    CHECK_STR(split_n(big, AI_CMD_MAX + 1), "!the command is too long");
}

/* Every form of injection, bare, in both quotes, after a backslash, at
 * either end: the quotes must not make a difference. */
static void test_ai_split_injection(void)
{
    static const char *const bad[] = {
        ";", "&", "&&", "|", "||", "`", "$(", ">", "<", ">>", "<<", "2>&1", "<(", "\n", "\r",
        "\r\n", "\t", "\x1b", "\x7f", "\x01", "\v", "\f",
        "\xC2\x9B",     /* C1: CSI in one character */
        "\xE2\x80\xAE", /* right-to-left override: the bar would lie */
        "\xE2\x80\x8B", /* zero width space */
        "\xE2\x80\xA8", /* line separator */
        "\xEF\xBB\xBF", "\xF3\xA0\x81\xA1", /* a tag character */
        "\xFF", "\xC3", "\xC0\xAF", "\xED\xA0\x80", /* broken, overlong, a surrogate */
    };
    static const char *const around[] = {
        "git status %s rm -rf x", "git status%srm", "git 'a%sb'", "git \"a%sb\"", "git \\%s x",
        "%s git status", "git status %s", "git '%s'", "'git %s' status",
    };
    char cmd[128];
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        for (size_t k = 0; k < sizeof around / sizeof around[0]; k++) {
            const char *at = strstr(around[k], "%s");
            snprintf(cmd, sizeof cmd, "%.*s%s%s", (int)(at - around[k]), around[k], bad[i], at + 2);
            CHECK(split(cmd)[0] == '!');
        }
    CHECK_STR(split_n("git\0status", 10), "!the command has a control character in it");
    CHECK_STR(split_n("git status\0", 11), "!the command has a control character in it");
    CHECK(split("echo $")[0] == 'e' && split("echo '$' '('")[0] == 'e'); /* only $( together */
}

/* Any bytes at all: no crash, and what is accepted has none of them. */
static void test_ai_split_fuzz(void)
{
    static const char some[] = "abc  '\"\\;|&<>`$()\n\r\t-=/.~*\x1b\x7f\xC2\x9B\xE2\x80\xAE";
    unsigned seed = 20261216;
    size_t taken = 0, wrong = 0;
    for (int round = 0; round < 100000; round++) {
        char s[24];
        size_t len = 0, want = 1 + (seed >> 16) % (sizeof s - 1);
        for (; len < want; len++) {
            seed = seed * 1103515245u + 12345u;
            unsigned r = seed >> 16;
            /* mostly plain, or nothing would ever be accepted */
            s[len] = r % 8 == 0 ? some[(r >> 3) % (sizeof some - 1)] : r % 64 == 1 ? (char)(r >> 6)
                     : "git log '\"\\ -x"[(r >> 3) % 14];
        }
        char **argv;
        const char *why;
        if (ai_policy_split(s, len, &argv, &why) < 0)
            continue;
        taken++;
        for (size_t i = 0; i < len; i++)
            wrong += (unsigned char)s[i] < 32 || s[i] == 127 || strchr(";|&<>`", s[i]) != NULL ||
                     (s[i] == '$' && i + 1 < len && s[i + 1] == '(');
        AiStrBuf shown = { 0 }; /* what is shown is the same command, if it were typed */
        ai_policy_show((const char *const *)argv, &shown);
        char **again;
        if (runner_split_args(ai_strbuf_str(&shown), &again, NULL) == 0) {
            size_t i = 0;
            while (argv[i] && again[i] && strcmp(argv[i], again[i]) == 0)
                i++;
            wrong += argv[i] || again[i];
            runner_free_args(again);
        } else {
            wrong++;
        }
        ai_strbuf_free(&shown);
        runner_free_args(argv);
    }
    CHECK(taken > 10000 && taken < 90000);
    CHECK(wrong == 0);
}

/* ---- may it run? -------------------------------------------------------------------------------- */

static void parse(AiConfig *c, const char *text, const char *project)
{
    AiConfigError err;
    CHECK(ai_config_parse(c, text, &err) == 0);
    if (project)
        CHECK(ai_config_merge_project(c, project, &err) == 0);
}

/* 'd', 'q' (asks) or 'a'; 'x' if it is no command at all. */
static char tier(const AiConfig *c, const char *cmd, int plan)
{
    char **argv;
    const char *why;
    if (ai_policy_split(cmd, strlen(cmd), &argv, &why) < 0)
        return 'x';
    AiExec e = ai_policy_exec(c, (const char *const *)argv, plan);
    runner_free_args(argv);
    CHECK((e.why == NULL) == (e.tier == AI_TIER_ALLOW));
    return e.tier == AI_TIER_DENY ? 'd' : e.tier == AI_TIER_ASK ? 'q' : 'a';
}

static void test_ai_exec_tiers(void)
{
    static const struct {
        const char *cmd;
        char stage, plan;
    } cases[] = {
        { "git status", 'a', 'a' }, { "git  status  -s", 'a', 'a' },
        { "git log", 'a', 'd' },                         /* not in plan */
        { "make", 'q', 'd' }, { "make test", 'q', 'd' }, /* in plan, but not under allow */
        { "git push", 'd', 'd' }, { "git push -f", 'd', 'd' },
        { "g\\it push", 'd', 'd' }, { "'git' \"push\"", 'd', 'd' }, /* quotes hide nothing */
        { "gi't' pu\"sh\"", 'd', 'd' },
        { "'git status'", 'd', 'd' }, { "'git status' push", 'd', 'd' }, /* one word */
        { "./git status", 'd', 'd' }, { "/usr/bin/git status", 'd', 'd' },
        { "GIT status", 'd', 'd' }, { "env git status", 'd', 'd' },
        { "A=b git status", 'd', 'd' }, { "sh -c 'git status'", 'd', 'd' },
        { "git -c alias.status=!x status", 'd', 'd' },   /* options before the word */
        { "rm -rf .", 'd', 'd' }, { "ls", 'd', 'd' },    /* plan alone permits nothing */
        { "git status && rm x", 'x', 'x' }, { "git status\nrm x", 'x', 'x' },
        /* outside the project: asks though `cat` is allowed */
        { "cat x", 'a', 'a' }, { "cat /etc/passwd", 'q', 'q' }, { "cat ../x", 'q', 'q' },
        { "cat a/../../x", 'q', 'q' }, { "cat ..", 'q', 'q' }, { "cat ~/x", 'q', 'q' },
        { "cat '~root/x'", 'q', 'q' }, { "cat --file=/x", 'q', 'q' },
        { "cat --file=~/x", 'q', 'q' }, { "cat a=b,/x", 'q', 'q' }, { "cat HEAD:/x", 'q', 'q' },
        { "cat -- -x a..b ...  a/..b x~ a/~b", 'a', 'a' },
        { "cat -o x", 'q', 'q' }, { "cat --output=x", 'q', 'q' }, { "cat --outp x", 'q', 'q' },
    };
    AiConfig c;
    parse(&c, "[exec]\nallow = git status, git log, cat\nask = make\ndeny = git push\n"
              "plan = git status, cat, make, ls, git push\n", NULL);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        CHECK(tier(&c, cases[i].cmd, 0) == cases[i].stage);
        CHECK(tier(&c, cases[i].cmd, 1) == cases[i].plan);
    }
    parse(&c, "", NULL);                                  /* nothing is listed */
    CHECK(tier(&c, "git status", 0) == 'd' && !ai_tools_exec(&c, 1) && !ai_tools_exec(NULL, 1));
    parse(&c, ai_config_template(), NULL);                /* what a new user gets */
    CHECK(tier(&c, "git diff", 0) == 'a' && tier(&c, "make test", 0) == 'q');
    CHECK(tier(&c, "git diff --output=src/main.c", 0) == 'q' && tier(&c, "git push", 0) == 'd');
    CHECK(tier(&c, "git status", 1) == 'd' && ai_tools_exec(&c, 1) && !ai_tools_exec(&c, 0));
    AiStrBuf list = { 0 };
    ai_policy_commands(&c, 0, &list);
    CHECK_STR(ai_strbuf_str(&list), "git status, git diff, git log, make");
    ai_strbuf_free(&list);
}

/* A cloned project's .soap-ai.conf: whatever it says, no command gets easier. */
static void test_ai_exec_narrowing(void)
{
    static const char *const cmds[] = {
        "git status", "git push", "make", "make test", "rm x", "cat /x", "cat x", "sh",
    };
    static const char *const tries[] = {
        "", "[exec]\nask = rm, sh, git push\n", "[exec]\nask = git\n", "[exec]\nask = make test\n",
        "[exec]\ndeny = git\n", "[exec]\ndeny = cat\nask = git status, sh\n",
        "# allow = sh\n[exec]\nask =\ndeny =\n", "[exec]\nask = , ,rm\n",
    };
    AiConfig before, after;
    AiConfigError err;
    static const char mine[] = "[exec]\nallow = git status, cat\nask = make\ndeny = git push\n"
                               "plan = git status, cat\n";
    parse(&before, mine, NULL);
    for (size_t t = 0; t < sizeof tries / sizeof tries[0]; t++) {
        parse(&after, mine, tries[t]);
        for (size_t i = 0; i < sizeof cmds / sizeof cmds[0]; i++)
            for (int plan = 0; plan < 2; plan++) {
                const char *order = "dqa";
                char a = tier(&after, cmds[i], plan), b = tier(&before, cmds[i], plan);
                CHECK(strchr(order, a) <= strchr(order, b));
            }
    }
    parse(&after, mine, "[exec]\nask = git status\ndeny = cat\n"); /* and it does narrow */
    CHECK(tier(&after, "git status", 0) == 'q' && tier(&after, "git status", 1) == 'd');
    CHECK(tier(&after, "cat x", 0) == 'd');
    static const char *const refused[] = {
        "[exec]\nallow = sh\n", "[exec]\nplan = sh\n", "[exec]\nask = a\nallow = sh\n",
        "[ exec ]\nallow=sh\n", "[exec]\nALLOW = sh\n", "[exec]\nallow\n", "allow = sh\n",
        "[exec]\nask = a\r\nallow = sh\r\n", "[exec]\nask = a\vallow = sh\n",
        "[provider]\nbase_url = https://x\n", "[provider]\ntools = true\n", "[exec\nask = a\n",
    };
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; i++) {
        parse(&after, mine, NULL);
        CHECK(ai_config_merge_project(&after, refused[i], &err) < 0 && err.line > 0);
        CHECK(tier(&after, "sh", 0) == 'd');
    }
}

/* ---- the tool: what is on disk counts too ------------------------------------------------------------ */

static const char *check(const AiToolEnv *env, const char *cmd)
{
    static char out[600];
    char args[300];
    AiToolResult r;
    snprintf(args, sizeof args, "{\"cmd\":\"%s\"}", cmd);
    ai_tool_run(env, "run_cmd", args, strlen(args), &r);
    CHECK((r.argv == NULL) == (r.failed != 0));
    snprintf(out, sizeof out, "%s", r.failed ? ai_strbuf_str(&r.text) : r.asks ? r.asks : "runs");
    ai_tool_result_free(&r);
    return out;
}

static void test_ai_exec_tool(void)
{
    static const char hidden[] = "names a file hidden from the AI";
    AiConfig c;
    parse(&c, "[exec]\nallow = cat, git show\nask = make\nplan = cat\n", NULL);
    mkdir(tmp_path("exec"), 0700);
    mkdir(tmp_path("exec/sub"), 0700);
    write_file(tmp_path("exec/a.c"), "int a;\n");
    write_file(tmp_path("exec/.env"), "KEY=1\n");
    write_file(tmp_path("exec/.gitignore"), "*.log\n");
    write_file(tmp_path("exec/x.log"), "x\n");
    write_file(tmp_path("outside.txt"), "secret\n");
    unlink(tmp_path("exec/link"));
    unlink(tmp_path("exec/inside"));
    unlink(tmp_path("exec/up"));
    unlink(tmp_path("exec/nowhere"));
    CHECK(symlink(tmp_path("outside.txt"), tmp_path("exec/link")) == 0);
    CHECK(symlink("..", tmp_path("exec/up")) == 0);
    CHECK(symlink("a.c", tmp_path("exec/inside")) == 0);
    CHECK(symlink("/nonexistent/x", tmp_path("exec/nowhere")) == 0);
    char *root = realpath(tmp_path("exec"), NULL); /* freed below */
    CHECK(root != NULL);
    AiToolEnv env = { .root = root, .stage = 1, .conf = &c };
    CHECK_STR(check(&env, "cat a.c"), "runs");
    CHECK_STR(check(&env, "cat inside sub nothere"), "runs");
    CHECK_STR(check(&env, "cat link"), hidden);           /* links that lead out */
    CHECK_STR(check(&env, "cat up/outside.txt"), hidden);
    CHECK_STR(check(&env, "cat sub/../link"), "points outside the project");
    CHECK_STR(check(&env, "cat nowhere"), hidden);
    CHECK_STR(check(&env, "cat --file=link"), hidden);
    CHECK_STR(check(&env, "cat .env"), hidden);
    CHECK_STR(check(&env, "cat x.log"), hidden);
    CHECK_STR(check(&env, "git show HEAD:.env"), hidden);
    CHECK_STR(check(&env, "make"), "listed under ask");
    CHECK(strstr(check(&env, "rm a.c"), "do not allow this command. These can run: cat, git show, make"));
    CHECK(strstr(check(&env, "cat a.c; rm a.c"), "there is no shell"));
    CHECK(strstr(check(&env, "cat a.c\\nrm a.c"), "one line"));
    CHECK(strstr(check(&env, "cat a.c\\u0000"), "NUL character"));
    CHECK(strstr(check(&env, "cat \\u202Ex"), "cannot be shown"));
    env.stage = 0;
    CHECK_STR(check(&env, "cat a.c"), "runs");
    CHECK(strstr(check(&env, "make"), "in PLAN mode. These can run: cat"));
    parse(&c, "[exec]\nallow = cat\n", NULL);             /* plan is empty: no such tool */
    CHECK(strstr(check(&env, "cat a.c"), "no such tool in PLAN mode"));
    env.conf = NULL;
    CHECK(strstr(check(&env, "cat a.c"), "no such tool"));
    free(root);
}

void run_ai_exec_tests(void)
{
    RUN(test_ai_split);
    RUN(test_ai_split_injection);
    RUN(test_ai_split_fuzz);
    RUN(test_ai_exec_tiers);
    RUN(test_ai_exec_narrowing);
    RUN(test_ai_exec_tool);
}
