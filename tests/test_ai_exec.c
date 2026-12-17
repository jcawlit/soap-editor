/* test_ai_exec.c — which command lines the AI may run: reading them as sh
 * would, the tiers, the scoped shell, and what asks first. No process. */
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ai_brief.h"
#include "ai_tools.h"
#include "test.h"

/* ---- reading the line ---------------------------------------------------------------------- */

/* The segments as text: words as ai_policy_show() writes them, joined by
 * their operators, redirections as <file >file; "!why" if it is refused;
 * "?odd " before it if sh might run something else. Static. */
static const char *shell_n(const char *cmd, size_t len)
{
    static char out[8192];
    static const char *const joins[] = { "", " ; ", " && ", " || ", " | " };
    AiShell sh;
    const char *why;
    AiStrBuf s = { 0 };
    if (ai_shell_parse(&sh, cmd, len, &why) < 0) {
        CHECK(sh.n == 0 && why != NULL);
        snprintf(out, sizeof out, "!%s", why);
        return out;
    }
    if (sh.odd)
        ai_strbuf_printf(&s, "?%s ", sh.odd);
    for (size_t i = 0; i < sh.n; i++) {
        const AiShellSeg *g = &sh.segs[i];
        ai_strbuf_puts(&s, joins[g->join]);
        ai_policy_show((const char *const *)g->words, &s);
        for (size_t k = 0; k < g->nredirs; k++)
            ai_strbuf_printf(&s, " %c%s", g->redirs[k].writes ? '>' : '<',
                             g->redirs[k].target ? g->redirs[k].target : "&");
    }
    snprintf(out, sizeof out, "%s", ai_strbuf_str(&s));
    ai_strbuf_free(&s);
    ai_shell_free(&sh);
    return out;
}

static const char *shell(const char *cmd) { return shell_n(cmd, strlen(cmd)); }

static void test_ai_shell_parse(void)
{
    CHECK_STR(shell("make test"), "make test");
    CHECK_STR(shell("  git   log\t--oneline "), "git log --oneline");
    CHECK_STR(shell("grep 'a b' \"c d\" e\\ f ''"), "grep 'a b' 'c d' 'e f' ''");
    CHECK_STR(shell("echo \"it's\" \"a\\\"b\" \"\\x\""), "echo 'it'\\''s' 'a\"b' '\\x'");
    CHECK_STR(shell("echo * ~ {a,b} \\x '$HOME'"), "echo '*' '~' '{a,b}' x '$HOME'");
    CHECK_STR(shell("make && make test || echo no; ls\nwc"),
              "make && make test || echo no ; ls ; wc");
    CHECK_STR(shell("make 2>&1 | tail -20"), "make | tail -20");
    CHECK_STR(shell("a>x b >>y 2> z <in >|w"), "a b >x >y >z <in >w");
    CHECK_STR(shell("cat 'a;b' \"c|d\" e\\&\\&f"), "cat 'a;b' 'c|d' 'e&&f'"); /* quoted: words */
    CHECK_STR(shell("echo a#b"), "echo 'a#b'");
    CHECK_STR(shell("make;\n\n"), "make");
    CHECK_STR(shell("\n make\n"), "make");
    /* what sh would expand or treat specially: not followed */
    static const char *const odd[][2] = {
        { "echo $(id)", "?$( )" }, { "echo \"$(id)\"", "?$( )" }, { "echo `id`", "?backquotes" },
        { "echo \"`id`\"", "?backquotes" }, { "echo $HOME", "?a variable" },
        { "echo \"${X}\"", "?a variable" }, { "echo $1", "?a variable" }, { "make &", "?&" },
        { "(make)", "?( )" }, { "cat <<EOF", "?a here-document" }, { "make # x", "?a # comment" },
        { "a >&x", "?>& with a file" }, { "a |& b", "?|&" }, { "a <>f", "?<>" },
        { "a \\\nb", "?a backslash" }, { "cat > *.c", "?a pattern after" },
    };
    for (size_t i = 0; i < sizeof odd / sizeof odd[0]; i++)
        CHECK(strncmp(shell(odd[i][0]), odd[i][1], strlen(odd[i][1])) == 0);
    CHECK(shell("echo $")[0] != '?' && shell("echo '$(x)'")[0] != '?' && shell("a=$")[0] != '?');
    static const char *const refused[][2] = {
        { "", "!the command is empty" }, { "   \n ", "!the command is empty" },
        { "echo 'x", "!a quote is not closed" }, { "echo \"x", "!a quote is not closed" },
        { "a &&", "!an operator has no command" }, { "&& a", "!an operator has no command" },
        { "a | | b", "!an operator has no command" }, { "; a", "!an operator has no command" },
        { "a ;; b", "!an operator has no command" }, { "a |", "!an operator has no command" },
        { "a >", "!a redirection has no file" }, { "a > | b", "!a redirection has no file" },
        { "> x", "!a redirection has no command" }, { "a \\", "!the command ends with a backslash" },
    };
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; i++)
        CHECK(strncmp(shell(refused[i][0]), refused[i][1], strlen(refused[i][1])) == 0);
    char big[AI_CMD_MAX + 2];
    memset(big, 'a', sizeof big);
    CHECK(shell_n(big, AI_CMD_MAX)[0] == 'a');
    CHECK_STR(shell_n(big, AI_CMD_MAX + 1), "!the command is too long");
    char many[200] = "a";
    for (size_t i = 0; i < 40; i++)
        memcpy(many + 1 + 2 * i, ";a", 3);
    CHECK_STR(shell(many), "!the command has too many parts");
}

/* Characters that make a line look like something else are refused
 * anywhere: bare, in both quotes, after a backslash, at either end. */
static void test_ai_shell_hidden(void)
{
    static const char *const bad[] = {
        "\r", "\r\n", "\x1b", "\x7f", "\x01", "\v", "\f",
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
            CHECK(shell(cmd)[0] == '!');
        }
    CHECK_STR(shell_n("git\0status", 10), "!the command has a control character in it");
    CHECK_STR(shell_n("git status\0", 11), "!the command has a control character in it");
}

/* The parse written out again as a line, for the fuzz below. */
static void rewrite(const AiShell *sh, AiStrBuf *out)
{
    static const char *const joins[] = { "", " ; ", " && ", " || ", " | " };
    for (size_t i = 0; i < sh->n; i++) {
        ai_strbuf_puts(out, joins[sh->segs[i].join]);
        ai_policy_show((const char *const *)sh->segs[i].words, out);
        for (size_t k = 0; k < sh->segs[i].nredirs; k++) {
            const AiShellRedir *d = &sh->segs[i].redirs[k];
            const char *t[] = { d->target, NULL };
            ai_strbuf_puts(out, d->writes ? " >" : " <");
            if (d->target)
                ai_policy_show(t, out);
            else
                ai_strbuf_puts(out, "&1");
        }
    }
}

static int same(const AiShell *a, const AiShell *b)
{
    if (a->n != b->n)
        return 0;
    for (size_t i = 0; i < a->n; i++) {
        const AiShellSeg *x = &a->segs[i], *y = &b->segs[i];
        if (x->join != y->join || x->nwords != y->nwords || x->nredirs != y->nredirs)
            return 0;
        for (size_t k = 0; k < x->nwords; k++)
            if (strcmp(x->words[k], y->words[k]))
                return 0;
        for (size_t k = 0; k < x->nredirs; k++)
            if (x->redirs[k].writes != y->redirs[k].writes ||
                strcmp(x->redirs[k].target ? x->redirs[k].target : "",
                       y->redirs[k].target ? y->redirs[k].target : ""))
                return 0;
    }
    return 1;
}

/* Any bytes at all: no crash, and what is read can be written out again and
 * read the same, so the words are what they seem. */
static void test_ai_shell_fuzz(void)
{
    static const char some[] = "abc  '\"\\;|&<>`$()\n\r\t-=/.~*#21\x1b\x7f\xC2\x9B\xE2\x80\xAE";
    unsigned seed = 20261216;
    size_t taken = 0, wrong = 0;
    for (int round = 0; round < 100000; round++) {
        char s[24];
        size_t len = 0, want = 1 + (seed >> 16) % (sizeof s - 1);
        for (; len < want; len++) {
            seed = seed * 1103515245u + 12345u;
            unsigned r = seed >> 16;
            /* mostly plain, or nothing would ever be accepted */
            s[len] = r % 6 == 0 ? some[(r >> 3) % (sizeof some - 1)] : r % 64 == 1 ? (char)(r >> 6)
                     : "git log '\"\\ -x"[(r >> 3) % 14];
        }
        AiShell sh, again;
        const char *why;
        if (ai_shell_parse(&sh, s, len, &why) < 0)
            continue;
        taken++;
        if (!sh.odd) {
            AiStrBuf line = { 0 };
            rewrite(&sh, &line);
            if (ai_shell_parse(&again, ai_strbuf_str(&line), line.len, &why) == 0) {
                wrong += !same(&sh, &again) || again.odd;
                ai_shell_free(&again);
            } else {
                wrong++;
            }
            ai_strbuf_free(&line);
        }
        ai_shell_free(&sh);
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

/* 'd', 'q' (asks), 's' (asks for scope) or 'a'; 'x' if it is no command at all. */
static char tier_in(const AiConfig *c, const AiBrief *b, const char *cmd, int plan)
{
    AiShell sh;
    const char *why;
    if (ai_shell_parse(&sh, cmd, strlen(cmd), &why) < 0)
        return 'x';
    AiExec e = ai_policy_exec(c, b, &sh, plan);
    ai_shell_free(&sh);
    CHECK((e.why == NULL) == (e.tier == AI_TIER_ALLOW));
    CHECK(!e.scopable || e.tier == AI_TIER_ASK);
    return e.tier == AI_TIER_DENY ? 'd' : e.scopable ? 's' : e.tier == AI_TIER_ASK ? 'q' : 'a';
}

/* The same without a Brief, where asking for scope is asking. */
static char tier(const AiConfig *c, const char *cmd, int plan)
{
    char t = tier_in(c, NULL, cmd, plan);
    return t == 's' ? 'q' : t;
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
        { "'git status'", 'q', 'd' }, { "'git status' push", 'q', 'd' }, /* one word */
        { "./git status", 'q', 'd' }, { "/usr/bin/git status", 'q', 'd' },
        { "GIT status", 'q', 'd' }, { "env git status", 'q', 'd' },
        { "A=b git status", 'q', 'd' }, { "sh -c 'git status'", 'q', 'd' },
        { "git -c alias.status=!x status", 'q', 'd' },   /* options before the word */
        { "rm -rf .", 'q', 'd' }, { "ls", 'q', 'd' },    /* plan alone permits nothing */
        { "git status && rm x", 'q', 'd' }, { "git status\nrm x", 'q', 'd' },
        /* outside the project: asks though `cat` is allowed */
        { "cat x", 'a', 'a' }, { "cat /etc/passwd", 'q', 'q' }, { "cat ../x", 'q', 'q' },
        { "cat a/../../x", 'q', 'q' }, { "cat ..", 'q', 'q' }, { "cat ~/x", 'q', 'q' },
        { "cat '~root/x'", 'q', 'q' }, { "cat --file=/x", 'q', 'q' },
        { "cat --file=~/x", 'q', 'q' }, { "cat a=b,/x", 'q', 'q' }, { "cat HEAD:/x", 'q', 'q' },
        { "cat -- -x a..b ...  a/..b x~ a/~b", 'a', 'a' },
        /* in the AI's copy a file may be written; in the user's own files it asks */
        { "cat -o x", 'a', 'q' }, { "cat --output=x", 'a', 'q' }, { "cat --outp x", 'a', 'q' },
    };
    AiConfig c;
    parse(&c, "[exec]\nallow = git status, git log, cat\nask = make\ndeny = git push\n"
              "plan = git status, cat, make, ls, git push\n", NULL);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        CHECK(tier(&c, cases[i].cmd, 0) == cases[i].stage);
        CHECK(tier(&c, cases[i].cmd, 1) == cases[i].plan);
    }
    parse(&c, "", NULL);                                  /* nothing is listed: all asks */
    CHECK(tier(&c, "git status", 0) == 'q' && tier(&c, "git status", 1) == 'd');
    CHECK(!ai_tools_exec(&c, NULL, 1) && !ai_tools_exec(NULL, NULL, 1));
    parse(&c, ai_config_template(), NULL);                /* what a new user gets */
    CHECK(tier(&c, "git diff", 0) == 'a' && tier(&c, "make test", 0) == 'q');
    CHECK(tier(&c, "git diff --output=src/main.c", 0) == 'a' && tier(&c, "git push", 0) == 'd');
    CHECK(tier(&c, "git status", 1) == 'd' && ai_tools_exec(&c, NULL, 1) &&
          !ai_tools_exec(&c, NULL, 0));
    AiStrBuf list = { 0 };
    ai_policy_commands(&c, 0, &list);
    CHECK_STR(ai_strbuf_str(&list), "git status, git diff, git log, make");
    ai_strbuf_free(&list);
}

/* The scoped shell: pipes and && within the Brief's run scope run, the
 * network, escapes and secrets ask, whatever is listed. */
static void test_ai_exec_scoped(void)
{
    static const struct {
        const char *cmd;
        char stage, plan;
    } cases[] = {
        { "make && make test", 'a', 'd' }, { "make test 2>&1 | tail -20", 'a', 'd' },
        { "make 2>&1 | grep -c error | head -1", 'a', 'd' }, { "make check", 'a', 'd' },
        { "make test | tail -5 && git status", 'a', 'd' }, { "make; make test", 'a', 'd' },
        { "git status | wc -l", 'a', 'a' }, { "git status 2>/dev/null", 'a', 'a' },
        { "git diff | sed -n 1,20p", 'a', 'd' },          /* git diff: not in plan */
        { "cat a | sed -n '/x/p'", 'a', 'a' }, { "cat a | sed -n -e '$p'", 'a', 'a' },
        { "cat a | awk '{print $1}'", 'a', 'a' }, { "cat a | sort | uniq -c", 'a', 'a' },
        { "cat a | rg x | cut -d: -f1 | tr a b | nl", 'a', 'a' },
        /* filters that do more than read need listing */
        { "cat a | sed 's/a/b/'", 's', 'd' }, { "cat a | sed -n 'w x'", 's', 'd' },
        { "cat a | sed -n -i 1p x", 's', 'd' }, { "cat a | awk '{system(\"id\")}'", 's', 'd' },
        { "cat a | awk '{print > \"f\"}'", 's', 'd' }, { "cat a | awk -f p", 's', 'd' },
        { "cat a | sort -o x", 's', 'd' }, { "cat a | sort --compress-program=sh", 's', 'd' },
        { "cat a | uniq - out", 's', 'd' }, { "cat a | tail -f", 's', 'd' },
        { "cat a | grep -r x", 's', 'd' }, { "cat a | rg --pre sh x", 's', 'd' },
        { "cat a | xargs rm", 's', 'd' }, { "cat a | sh", 's', 'd' },
        { "head a", 's', 'd' },                            /* only after a | */
        { "cat a | tee out.txt", 'a', 'd' }, { "cat a | tee /tmp/out", 'q', 'd' },
        /* redirections */
        { "make > build.log 2>&1", 'a', 'd' }, { "git status > out", 'a', 'd' },
        { "git status > /tmp/out", 'q', 'd' }, { "git status >> ../out", 'q', 'd' },
        { "cat < /etc/passwd", 'q', 'q' }, { "cat < .env", 'q', 'q' }, { "cat < in", 'a', 'a' },
        /* the network, privileges, publishing: never without the user */
        { "curl http://x", 'q', 'd' }, { "wget x", 'q', 'd' }, { "ssh host", 'q', 'd' },
        { "make; curl x", 'q', 'd' }, { "make | nc h 80", 'q', 'd' },
        { "env A=1 curl x", 'q', 'd' }, { "timeout 5 nc -l 80", 'q', 'd' },
        { "/usr/bin/curl x", 'q', 'd' }, { "xargs -n1 wget", 'q', 'd' }, { "gh pr list", 'q', 'd' },
        { "docker run x", 'q', 'd' }, { "git remote -v", 'q', 'd' }, { "sudo make", 'q', 'd' },
        { "doas make", 'q', 'd' }, { "npm publish", 'q', 'd' }, { "cargo publish", 'q', 'd' },
        { "git push", 'd', 'd' },                          /* ai.conf denies it */
        /* paths that lead out, secrets */
        { "cat ../x", 'q', 'q' }, { "make -C /tmp", 'q', 'd' }, { "make -C ..", 'q', 'd' },
        { "rm -rf /", 'q', 'd' }, { "rm -rf ~", 'q', 'd' }, { "cat .env", 'q', 'q' },
        { "cat .env.local", 'q', 'q' }, { "cat key.pem", 'q', 'q' }, { "cat a/id_rsa", 'q', 'q' },
        { "cat --x=.netrc", 'q', 'q' }, { "cat .*", 'q', 'q' }, { "cat a/.*rc", 'q', 'q' },
        { "cat *.c", 'a', 'a' }, { "cat '$HOME'", 'a', 'a' },
        /* what sh would expand */
        { "echo $HOME", 'q', 'd' }, { "cat \"$HOME\"", 'q', 'd' }, { "make $(id)", 'q', 'd' },
        { "make `id`", 'q', 'd' }, { "make &", 'q', 'd' }, { "(make)", 'q', 'd' },
        { "make # x", 'q', 'd' },
        /* not in the scope: the user may add it */
        { "make test || true", 's', 'd' }, { "cd src && make", 's', 'd' }, { "pytest -x", 's', 'd' },
        { "./configure", 'q', 'd' }, { "A=1 make", 'q', 'd' },  /* nothing to add */
        { "make install", 'q', 'd' },                      /* listed under ask */
    };
    AiConfig c;
    AiBrief b;
    AiBriefError err;
    parse(&c, "[exec]\nallow = git status, git diff, cat\nask = make install\ndeny = git push\n"
              "plan = git status, cat\n", NULL);
    static const char brief[] = "run = make, make test\n";
    CHECK(ai_brief_parse(&b, brief, strlen(brief), &err) == 0);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char stage = tier_in(&c, &b, cases[i].cmd, 0), plan = tier_in(&c, &b, cases[i].cmd, 1);
        CHECK(stage == cases[i].stage);
        CHECK(plan == cases[i].plan);
        if (stage != cases[i].stage || plan != cases[i].plan)
            fprintf(stderr, "    %s: %c %c\n", cases[i].cmd, stage, plan);
    }
    CHECK(tier_in(&c, NULL, "make", 0) == 's');           /* without a Brief */
    CHECK(ai_tools_exec(&c, &b, 1));

    /* what [s] adds */
    static const char *const scope[][2] = {
        { "cargo build && cargo test | head", "cargo build\ncargo test\n" },
        { "pytest -x tests/ | tail", "pytest\n" }, { "npm run lint; npm run lint", "npm run\n" },
        { "make check", "" }, { "./configure && A=1 make x", "" }, { "git status", "" },
        { "go test ./... 2>&1 | grep FAIL", "go test\n" },
    };
    for (size_t i = 0; i < sizeof scope / sizeof scope[0]; i++) {
        AiShell sh;
        const char *why;
        AiStrBuf add = { 0 };
        CHECK(ai_shell_parse(&sh, scope[i][0], strlen(scope[i][0]), &why) == 0);
        ai_policy_scope(&c, &b, &sh, &add);
        CHECK_STR(ai_strbuf_str(&add), scope[i][1]);
        ai_strbuf_free(&add);
        ai_shell_free(&sh);
    }
    CHECK(ai_brief_add_run(&b, "pytest") == 0 && tier_in(&c, &b, "pytest -x | tail", 0) == 'a');
    ai_brief_free(&b);
}

/* A cloned project's .soap-ai.conf: whatever it says, no command gets easier. */
static void test_ai_exec_narrowing(void)
{
    static const char *const cmds[] = {
        "git status", "git push", "make", "make test", "rm x", "cat /x", "cat x", "sh",
        "cat x | head", "make && cat x",
    };
    static const char *const tries[] = {
        "", "[exec]\nask = rm, sh, git push\n", "[exec]\nask = git\n", "[exec]\nask = make test\n",
        "[exec]\ndeny = git\n", "[exec]\ndeny = cat\nask = git status, sh\n",
        "# allow = sh\n[exec]\nask =\ndeny =\n", "[exec]\nask = , ,rm\n", "[exec]\ndeny = head\n",
    };
    AiConfig before, after;
    AiConfigError err;
    AiBrief b;
    AiBriefError berr;
    static const char mine[] = "[exec]\nallow = git status, cat\nask = make\ndeny = git push\n"
                               "plan = git status, cat\n";
    CHECK(ai_brief_parse(&b, "run = rm, sh\n", 13, &berr) == 0);
    parse(&before, mine, NULL);
    for (size_t t = 0; t < sizeof tries / sizeof tries[0]; t++) {
        parse(&after, mine, tries[t]);
        for (size_t i = 0; i < sizeof cmds / sizeof cmds[0]; i++)
            for (int plan = 0; plan < 2; plan++) {
                const char *order = "dqsa";
                char a = tier_in(&after, &b, cmds[i], plan), was = tier_in(&before, &b, cmds[i], plan);
                CHECK(strchr(order, a) <= strchr(order, was));
            }
    }
    ai_brief_free(&b);
    parse(&after, mine, "[exec]\nask = git status\ndeny = cat\n"); /* and it does narrow */
    CHECK(tier(&after, "git status", 0) == 'q' && tier(&after, "git status", 1) == 'd');
    CHECK(tier(&after, "cat x", 0) == 'd' && tier(&after, "git status | cat", 0) == 'd');
    parse(&after, mine, "[exec]\ndeny = sh\n");           /* also what the Brief would run */
    CHECK(tier(&after, "sh x", 0) == 'd');
    static const char *const refused[] = {
        "[exec]\nallow = sh\n", "[exec]\nplan = sh\n", "[exec]\nask = a\nallow = sh\n",
        "[ exec ]\nallow=sh\n", "[exec]\nALLOW = sh\n", "[exec]\nallow\n", "allow = sh\n",
        "[exec]\nask = a\r\nallow = sh\r\n", "[exec]\nask = a\vallow = sh\n",
        "[provider]\nbase_url = https://x\n", "[provider]\ntools = true\n", "[exec\nask = a\n",
    };
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; i++) {
        parse(&after, mine, NULL);
        CHECK(ai_config_merge_project(&after, refused[i], &err) < 0 && err.line > 0);
        CHECK(tier(&after, "sh", 0) == 'q' && tier(&after, "sh", 1) == 'd');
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
    CHECK((r.cmd == NULL) == (r.failed != 0));
    snprintf(out, sizeof out, "%s", r.failed ? ai_strbuf_str(&r.text) : r.asks ? r.asks : "runs");
    ai_tool_result_free(&r);
    return out;
}

static void test_ai_exec_tool(void)
{
    static const char hidden[] = "it names a file hidden from the AI";
    static const char scope[] = "it is not in the mission's run scope";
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
    CHECK_STR(check(&env, "cat sub/../link"), "it points outside the project");
    CHECK_STR(check(&env, "cat nowhere"), hidden);
    CHECK_STR(check(&env, "cat --file=link"), hidden);
    CHECK_STR(check(&env, "cat .env"), "it names a file that may hold secrets");
    CHECK_STR(check(&env, "cat x.log"), hidden);
    CHECK_STR(check(&env, "git show HEAD:.env"), "it names a file that may hold secrets");
    CHECK_STR(check(&env, "cat < x.log"), hidden);
    CHECK_STR(check(&env, "cat a.c | cat > x.log"), hidden);
    CHECK_STR(check(&env, "cat a.c | tee link"), hidden);
    CHECK_STR(check(&env, "cat *.c && cat s*"), "runs");  /* patterns: what they stand for */
    CHECK_STR(check(&env, "cat *.log"), "a pattern in it stands for a hidden file");
    CHECK_STR(check(&env, "cat [x].log"), "a pattern in it stands for a hidden file");
    CHECK_STR(check(&env, "cat l?nk"), "a pattern in it stands for a hidden file");
    CHECK_STR(check(&env, "cat *.none"), "runs");
    CHECK_STR(check(&env, "make"), "listed under ask");
    CHECK_STR(check(&env, "rm a.c"), scope);
    CHECK_STR(check(&env, "rm x.log"), hidden);           /* not only for scope */
    CHECK_STR(check(&env, "cat a.c; rm a.c"), scope);
    CHECK_STR(check(&env, "cat a.c\\nrm a.c"), scope);
    CHECK_STR(check(&env, "cat a.c 2>&1 | head -1"), "runs");
    CHECK(strstr(check(&env, "cat a.c\\u0000"), "NUL character"));
    CHECK(strstr(check(&env, "cat \\u202Ex"), "cannot be shown"));
    CHECK(strstr(check(&env, "cat 'x"), "a quote is not closed"));
    env.stage = 0;
    CHECK_STR(check(&env, "cat a.c"), "runs");
    CHECK_STR(check(&env, "cat a.c | head -3"), "runs");
    CHECK(strstr(check(&env, "make"), "in SCOPE mode. These can run: cat"));
    CHECK(strstr(check(&env, "cat a.c > b"), "in SCOPE mode commands only read"));
    CHECK(strstr(check(&env, "cat $X"), "SCOPE mode runs no shell syntax"));
    parse(&c, "[exec]\nallow = cat\n", NULL);             /* plan is empty: no such tool */
    CHECK(strstr(check(&env, "cat a.c"), "no such tool in SCOPE mode"));
    env.conf = NULL;
    CHECK(strstr(check(&env, "cat a.c"), "no such tool"));
    free(root);
}

void run_ai_exec_tests(void)
{
    RUN(test_ai_shell_parse);
    RUN(test_ai_shell_hidden);
    RUN(test_ai_shell_fuzz);
    RUN(test_ai_exec_tiers);
    RUN(test_ai_exec_scoped);
    RUN(test_ai_exec_narrowing);
    RUN(test_ai_exec_tool);
}
