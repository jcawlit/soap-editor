/* test_review.c — what an agent changed: baselines, accepting, rejecting. The
 * agent is a shell script in a terminal window. */
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "actions.h"
#include "editor.h"
#include "editor_alert.h"
#include "editor_refresh.h"
#include "editor_term.h"
#include "keymap.h"
#include "render.h"
#include "review.h"
#include "runner.h"
#include "term.h"
#include "test.h"
#include "turn.h"

static char g_repo[600];

static const char *at(const char *name)
{
    static char path[4][800];
    static int i;
    i = (i + 1) % 4;
    snprintf(path[i], sizeof path[i], "%s/%s", g_repo, name);
    return path[i];
}

static void git(const char *a, const char *b, const char *c)
{
    AiStrBuf why = { 0 };
    AiGit g = { .cwd = g_repo };
    CHECK(ai_git_line(&g, NULL, &why, a, b, c, NULL) == 0);
    ai_strbuf_free(&why);
}

#define TEN "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15\n"

static SoapEditor *in_repo(const char *name)
{
    snprintf(g_repo, sizeof g_repo, "%s", tmp_path(name));
    CHECK(mkdir(g_repo, 0755) == 0);
    git("init", "-q", NULL);
    write_file(at("a.txt"), TEN);
    write_file(at("b.txt"), "b\n");
    git("add", "-A", NULL);
    write_file(at("b.txt"), "b, edited by you\n"); /* neither staged nor committed */
    write_file(at("mine.txt"), "untracked\n");
    SoapEditor *ed = editor_in(at("a.txt"));
    ed->screen_rows = 40;
    ed->screen_cols = 140;
    return ed;
}

static void settle(SoapEditor *ed)
{
    for (int i = 0; i < 500; i++) {
        int busy = 0;
        turn_tick(ed, now_ms());
        for (int k = 0; ed->turns && k < TURNS_MAX; k++)
            busy |= ed->turns->t[k].job.pid != 0;
        if (!busy)
            return;
        poll(NULL, 0, 5);
    }
    CHECK(!"git is still running");
}

static int shows(const SoapEditor *ed, const char *text)
{
    return strstr(text_of(editor_buf(ed)), text) != NULL;
}

static void agent_edits(void)
{
    write_file(at("a.txt"), "ONE\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\nFIFTEEN\n");
    write_file(at("new file.txt"), "new\n");
    remove(at("b.txt"));
}

static void test_review_decide(void)
{
    SoapEditor *ed = in_repo("rv1");
    command(ed, "review");
    CHECK(ed->msg_error && strstr(ed->msg, "Nothing to review"));
    command(ed, "review start");
    settle(ed);
    command(ed, "review");
    CHECK(shows(ed, "Nothing left") && strstr(ed->msg, "No changes"));
    agent_edits();
    command(ed, "review");
    CHECK(shows(ed, "+ONE") && shows(ed, "+FIFTEEN") && shows(ed, "new file.txt"));
    CHECK(shows(ed, "-b, edited by you") && !shows(ed, "mine.txt")); /* yours is no change */
    CHECK(turn_waiting(ed) && turn_waiting(ed)->changed == 3);

    type(ed, "a");                                    /* the first hunk only */
    CHECK(!shows(ed, "+ONE") && shows(ed, "+FIFTEEN") && strstr(ed->msg, "3 left"));
    type(ed, "x");                                    /* the next one: out of the file */
    CHECK_STR(read_file(at("a.txt")), "ONE\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15\n");
    CHECK(!shows(ed, "a.txt"));
    type(ed, "x");                                    /* b.txt is back, with your edit */
    CHECK_STR(read_file(at("b.txt")), "b, edited by you\n");
    type(ed, "x");
    CHECK(access(at("new file.txt"), F_OK) < 0);
    CHECK(shows(ed, "Nothing left") && strstr(ed->msg, "all reviewed") && !turn_waiting(ed));

    type(ed, "u");
    CHECK_STR(read_file(at("new file.txt")), "new\n");
    type(ed, "uu");
    CHECK(access(at("b.txt"), F_OK) < 0 && strstr(read_file(at("a.txt")), "FIFTEEN"));
    type(ed, "u");
    CHECK(shows(ed, "+ONE"));
    type(ed, "u");
    CHECK(strstr(ed->msg, "Nothing to undo"));

    type(ed, "n");
    CHECK(strstr(ed->msg, "2 of 4"));
    type(ed, "A");                                    /* the file: both hunks */
    CHECK(!shows(ed, "a.txt") && strstr(ed->msg, "2 left"));
    type(ed, "X");
    CHECK_STR(read_file(at("b.txt")), "b, edited by you\n");
    CHECK(access(at("new file.txt"), F_OK) < 0 && strstr(read_file(at("a.txt")), "ONE"));
    type(ed, "uL");
    CHECK(shows(ed, "Nothing left") && access(at("new file.txt"), F_OK) == 0);
    type(ed, "q");
    CHECK(editor_buf(ed) && editor_buf(ed)->kind == BUF_FILE);

    AiStrBuf out = { 0 };                             /* your own index is as it was */
    AiGit g = { .cwd = g_repo };
    CHECK(ai_git_line(&g, &out, NULL, "ls-files", NULL) == 0);
    CHECK_STR(ai_strbuf_str(&out), "a.txt\nb.txt");
    ai_strbuf_free(&out);
    char base[600];
    snprintf(base, sizeof base, "%s", ed->turns->t[0].base);
    CHECK(access(base, F_OK) == 0);
    editor_free(ed);
    CHECK(access(base, F_OK) < 0);
}

static void test_review_odd_files(void)
{
    SoapEditor *ed = in_repo("rv2");
    command(ed, "review start");
    settle(ed);
    FILE *f = fopen(at("bin"), "wb");
    CHECK(f && fwrite("\0\1\2", 1, 3, f) == 3 && fclose(f) == 0);
    write_file(at("empty"), "");
    write_file(at("q\"uote\t.txt"), "q");
    command(ed, "review");
    CHECK(shows(ed, "Binary files") && ed->turns->t[0].changed == 3);
    type(ed, "X");
    CHECK(!ed->msg_error && access(at("bin"), F_OK) < 0 && access(at("empty"), F_OK) < 0);
    CHECK(access(at("q\"uote\t.txt"), F_OK) < 0);
    type(ed, "u");
    CHECK(access(at("bin"), F_OK) == 0 && access(at("empty"), F_OK) == 0);
    type(ed, "a");                                    /* one at a time too */
    type(ed, "a");
    CHECK(strstr(ed->msg, "1 left"));
    CHECK_STR(read_file(at("q\"uote\t.txt")), "q");
    type(ed, "a");
    CHECK(strstr(ed->msg, "all reviewed"));
    editor_free(ed);
}

static void test_review_stale(void)
{
    SoapEditor *ed = in_repo("rv3");
    command(ed, "review start");
    settle(ed);
    agent_edits();
    command(ed, "review");
    write_file(at("a.txt"), "ONE again\n2\n3\n");     /* it goes on while you read */
    type(ed, "x");
    CHECK(ed->msg_error && strstr(ed->msg, "Not rejected") && shows(ed, "ONE again"));
    agent_edits();
    command(ed, "review");
    write_file(at("a.txt"), "other\n" TEN);
    type(ed, "a");                                    /* what you saw, not what came later */
    CHECK(!ed->msg_error && shows(ed, "-ONE") && shows(ed, "+other"));

    Buffer *a = layout_find_buffer(&ed->layout, at("a.txt"));
    CHECK(a && buffer_insert_text(a, (Pos){ 0, 0 }, "typed ", 6, NULL) == 0);
    type(ed, "x");
    CHECK(ed->msg_error && strstr(ed->msg, "unsaved edits"));
    editor_free(ed);
}

static void test_own_saves(void)
{
    SoapEditor *ed = in_repo("rv4");
    command(ed, "review start");
    settle(ed);
    type(ed, "x");
    command(ed, "w");                                 /* yours */
    command(ed, "review");
    CHECK(shows(ed, "Nothing left"));
    type(ed, "q");
    write_file(at("a.txt"), "agent\n");
    command(ed, "e!");
    type(ed, "x");
    command(ed, "w");                                 /* on top of the agent's */
    command(ed, "review");
    CHECK(shows(ed, "+gent"));
    editor_free(ed);
}

/* Read the terminal for `ms`, as the event loop does. */
static void live(SoapEditor *ed, TermPane *tp, int ms)
{
    for (long long end = now_ms() + ms; now_ms() < end;) {
        struct pollfd p = { tp->fd, POLLIN, 0 };
        poll(&p, 1, 10);
        if (termpane_pump(tp)) {
            turn_output(ed, tp, now_ms());
            editor_alert_output(ed, tp, now_ms());
        }
        turn_tick(ed, now_ms());
    }
}

static void test_turn_in_terminal(void)
{
    setenv("SHELL", "/bin/sh", 1);
    SoapEditor *ed = in_repo("rv5");
    write_file(at("agent.sh"), "while read line; do echo \"$line\" >> a.txt; echo ok; done\n");
    ed->msg[0] = '\0';
    keymap_handle(ed, CTRL_KEY('t'));
    TermPane *tp = editor_term(ed);
    char cd[700];
    snprintf(cd, sizeof cd, "cd '%s' && sh agent.sh", g_repo);
    type(ed, cd);
    keymap_handle(ed, KEY_ENTER);
    live(ed, tp, 400);
    CHECK(!ed->turns || !ed->turns->t[0].top);        /* to the shell: no turn */
    type(ed, "hello");
    keymap_handle(ed, KEY_ENTER);
    CHECK(ed->turns && ed->turns->t[0].top && strcmp(ed->turns->t[0].who, "agent") == 0);
    settle(ed);
    live(ed, tp, 300);
    CHECK(!turn_waiting(ed) && turn_timeout(ed, now_ms()) > 1000); /* too soon to tell */
    ed->msg[0] = '\0';
    turn_tick(ed, now_ms() + 3500);
    settle(ed);
    CHECK(turn_waiting(ed) && strstr(ed->msg, "agent changed 1 file  ·  Alt+r shows what"));
    ABuf ab = { 0 };
    render_frame(ed, &ab);
    ab_append(&ab, "", 1);
    CHECK(strstr(ab.data, "agent: 1 file to review · Alt+r"));
    ab_free(&ab);

    type(ed, "more");                                 /* unreviewed: the same baseline */
    keymap_handle(ed, KEY_ENTER);
    live(ed, tp, 300);
    turn_tick(ed, now_ms() + 3500);
    settle(ed);
    keymap_handle(ed, KEY_ALT('r'));
    CHECK(editor_buf(ed)->kind == BUF_REVIEW && shows(ed, "+hello") && shows(ed, "+more"));
    type(ed, "L");
    CHECK(!turn_waiting(ed));
    keymap_handle(ed, KEY_ALT('o'));                  /* all reviewed: a new one */
    CHECK(editor_term(ed) == tp);
    if (ed->mode != MODE_TERM)
        type(ed, "i");
    type(ed, "third");
    keymap_handle(ed, KEY_ENTER);
    settle(ed);
    live(ed, tp, 300);
    keymap_handle(ed, CTRL_KEY('\\'));
    command(ed, "review");
    CHECK(!shows(ed, "+hello") && shows(ed, "+third"));
    editor_free(ed);
    CHECK(no_children());
}

void run_review_tests(void)
{
    RUN(test_review_decide);
    RUN(test_review_odd_files);
    RUN(test_review_stale);
    RUN(test_own_saves);
    RUN(test_turn_in_terminal);
}
