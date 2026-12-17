/* test_ai_review.c — the review: accepting and rejecting the AI's edits, files
 * that changed in between, and the same without git. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "actions.h"
#include "ai.h"
#include "ai_ui.h"
#include "editor.h"
#include "editor_refresh.h"
#include "keymap.h"
#include "term.h"
#include "test.h"
#include "test_ai_help.h"

#define DONE "1\ntwo\nmore\n3\n4\n5\n6\n7\n8\n9\n10\n12\n"

/* A tool, as the model would call it. */
static void call(SoapEditor *ed, const char *tool, const char *fmt, ...)
{
    char args[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(args, sizeof args, fmt, ap);
    va_end(ap);
    AiStrBuf why = { 0 };
    CHECK(ai_work_begin(ed, &why) == 0);
    CHECK_STR(ai_strbuf_str(&why), "");
    AiToolEnv env = ai_tool_env(ed);
    env.stage = 1;
    AiToolResult r;
    ai_tool_run(&env, tool, args, strlen(args), &r);
    CHECK(r.edited && !r.failed);
    ai_review_edited(ed);
    ai_review_flush(ed);
    ai_tool_result_free(&r);
    ai_strbuf_free(&why);
}

static void stage(SoapEditor *ed, const char *path, const char *old, const char *fresh)
{
    call(ed, "edit_file", "{\"path\":\"%s\",\"old_str\":\"%s\",\"new_str\":\"%s\"}", path, old, fresh);
}

static Buffer *find(const SoapEditor *ed, const char *path)
{
    char *full = layout_normalize_path(path);
    Buffer *b = layout_find_buffer(&ed->layout, full);
    free(full);
    return b;
}

static void look(SoapEditor *ed) /* what the event loop does after a change on disk */
{
    ed->refresh.due = 1;
    editor_refresh_tick(ed);
}

/* code.c is open with TEN in it, and the AI wants two edits; in the diff. */
static SoapEditor *reviewing(void)
{
    SoapEditor *ed = repo_editor("exit 1");
    stage(ed, "code.c", "1\\n2\\n3", "1\\ntwo\\nmore\\n3");
    stage(ed, "code.c", "\\n11\\n", "\\n");
    command(ed, "ai diff");
    CHECK(editor_buf(ed) == ed->ai->diff && ed->ai->hunks == 2 && ed->ai->work.kind == AI_WT_GIT);
    CHECK_STR(read_file(IN_REPO("code.c")), TEN);
    return ed;
}

static void test_review_keys(void)
{
    SoapEditor *ed = reviewing();
    Buffer *d = ed->ai->diff, *b = find(ed, IN_REPO("code.c"));
    CHECK(b && drawn(ed, "@@ -1,5 +1,6 @@") && drawn(ed, "2hunks]") && drawn(ed, "a:accept"));
    CHECK(d->readonly && d->cur.row == 0);
    type(ed, "]c");
    CHECK(d->cur.row == 2);
    type(ed, "]c");
    CHECK(d->cur.row == 10);
    type(ed, "]c");
    CHECK(d->cur.row == 10 && has(ed->msg, "No later hunk"));
    type(ed, "[c");
    CHECK(d->cur.row == 2);
    type(ed, "[c");
    CHECK(d->cur.row == 2 && has(ed->msg, "No earlier hunk"));

    type(ed, "a");                                       /* accept: on disk, and in the window */
    CHECK(!ed->msg_error && ed->mode == MODE_NORMAL && ed->ai->hunks == 1);
    CHECK_STR(read_file(IN_REPO("code.c")), "1\ntwo\nmore\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n");
    look(ed);
    CHECK(!b->dirty && has(text_of(b), "two\nmore"));
    CHECK_STR(git_says(tmp_path("repo"), "status", "--porcelain", NULL), " M code.c"); /* not staged */
    CHECK(d->cur.row == 2 && has(text_of(d), "@@ -9,5 +9,4 @@"));
    type(ed, "x");                                       /* reject */
    CHECK(ed->ai->hunks == 0 && ed->ai->changes.n == 0 && has(text_of(d), "No edits"));
    CHECK(has(read_file(IN_REPO("code.c")), "\n11\n"));
    type(ed, "a");
    CHECK(has(ed->msg, "no edit on this line"));
    finish(ed);
}

/* Guided review: L lands all that is left, after a hunk or two; X drops
 * it all, asking first; :ai! drop does not ask. */
static void test_review_land_drop(void)
{
    SoapEditor *ed = reviewing();
    CHECK(drawn(ed, "L:land all") || has(ed->msg, "L land all"));
    type(ed, "]c");
    type(ed, "a");                                       /* one hunk, then the rest */
    CHECK(ed->ai->hunks == 1 && has(read_file(IN_REPO("code.c")), "\n11\n"));
    type(ed, "L");
    CHECK(!ed->msg_error && ed->ai->hunks == 0 && ed->ai->changes.n == 0);
    CHECK_STR(read_file(IN_REPO("code.c")), "1\ntwo\nmore\n3\n4\n5\n6\n7\n8\n9\n10\n12\n");
    CHECK_STR(git_says(tmp_path("repo"), "status", "--porcelain", NULL), " M code.c");
    finish(ed);

    ed = reviewing();                                    /* all at once */
    type(ed, "L");
    CHECK(ed->ai->hunks == 0);
    CHECK_STR(read_file(IN_REPO("code.c")), "1\ntwo\nmore\n3\n4\n5\n6\n7\n8\n9\n10\n12\n");
    finish(ed);

    ed = reviewing();
    type(ed, "X");                                       /* it asks first */
    CHECK(has(ed->msg, "once more") && ed->ai->hunks == 2);
    type(ed, "X");
    CHECK(has(ed->msg, "Dropped") && ed->ai->hunks == 0 && ed->ai->work.kind == AI_WT_NONE);
    CHECK_STR(read_file(IN_REPO("code.c")), TEN);
    layout_focus_pane(&ed->layout, 0);
    type(ed, "L");                                       /* elsewhere: only a hint */
    CHECK(has(ed->msg, "in its diff"));
    finish(ed);

    ed = reviewing();
    command(ed, "ai! drop");                             /* without asking */
    CHECK(has(ed->msg, "Dropped") && ed->ai->work.kind == AI_WT_NONE);
    CHECK_STR(read_file(IN_REPO("code.c")), TEN);
    finish(ed);
}

static void test_review_file_and_goto(void)
{
    SoapEditor *ed = reviewing();
    type(ed, "A");
    CHECK(!ed->msg_error && ed->ai->hunks == 0);
    CHECK_STR(read_file(IN_REPO("code.c")), DONE);
    finish(ed);

    ed = reviewing();
    type(ed, "]c]cjjjj");                                 /* the line that goes, "11" */
    CHECK_STR(buffer_line(ed->ai->diff, ed->ai->diff->cur.row)->s, "-11");
    type(ed, "gf");                                      /* the user's line, with a hunk above pending */
    CHECK(editor_buf(ed) == find(ed, IN_REPO("code.c")) && editor_buf(ed)->cur.row == 10);
    command(ed, "ai diff");
    CHECK(editor_buf(ed) == ed->ai->diff);
    keymap_handle(ed, KEY_ENTER);
    CHECK(editor_buf(ed) == find(ed, IN_REPO("code.c")) && editor_buf(ed)->cur.row == 10);
    command(ed, "ai diff");
    type(ed, "r");
    CHECK(ed->mode == MODE_INSERT && editor_buf(ed) == ed->ai->prompt && ed->ai->hunks == 1);
    type(ed, "keep it");
    CHECK_STR(text_of(ed->ai->prompt), "code.c:11 rejected: keep it");
    keymap_handle(ed, KEY_ESC);
    command(ed, "ai diff");
    type(ed, "r");
    type(ed, "no");
    CHECK_STR(text_of(ed->ai->prompt), "code.c:11 rejected: keep it\ncode.c:2 rejected: no");
    CHECK(ed->ai->changes.n == 0);
    CHECK_STR(read_file(IN_REPO("code.c")), TEN);
    finish(ed);
}

/* Whatever changed the file since the AI got its copy, nothing of it is lost. */
static void test_review_conflicts(void)
{
    SoapEditor *ed = reviewing();
    Buffer *b = find(ed, IN_REPO("code.c"));
    buffer_snapshot(b);
    buffer_insert_text(b, (Pos){ 5, 0 }, "mine ", 5, NULL);
    for (const char *k = "aA"; *k; k++) {                /* not saved: it waits for the user */
        type(ed, (char[]){ *k, 0 });
        CHECK(ed->msg_error && has(ed->msg, "code.c has unsaved edits") && ed->ai->hunks == 2);
    }
    command(ed, "ai land");
    CHECK(ed->msg_error && has(ed->msg, "unsaved edits") && ed->ai->hunks == 2);
    CHECK_STR(read_file(IN_REPO("code.c")), TEN);
    command(ed, "wa");
    command(ed, "ai diff");
    type(ed, "a");                                       /* an edit elsewhere in the file: both */
    CHECK(!ed->msg_error && ed->ai->hunks == 1);
    CHECK_STR(read_file(IN_REPO("code.c")), "1\ntwo\nmore\n3\n4\n5\nmine 6\n7\n8\n9\n10\n11\n12\n");
    finish(ed);

    ed = reviewing();                                    /* on the same line */
    write_file(IN_REPO("code.c"), "1\nzwei\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n");
    type(ed, "a");
    CHECK(ed->msg_error && has(ed->msg, "Conflict: resolve <<<<<<< in code.c") && ed->ai->hunks == 2);
    CHECK(has(read_file(IN_REPO("code.c")), "zwei\n=======\ntwo\nmore\n"));
    CHECK(!has(git_says(tmp_path("repo"), "status", "--porcelain", NULL), "UU"));
    type(ed, "x");
    CHECK(!ed->msg_error && ed->ai->hunks == 1);
    finish(ed);

    ed = reviewing();                                    /* a file that is gone */
    stage(ed, "other.c", "y", "why");
    unlink(IN_REPO("other.c"));
    type(ed, "G");
    type(ed, "a");
    CHECK(ed->msg_error && ed->ai->hunks == 3);
    write_file(IN_REPO("other.c"), "x\ny\n");
    type(ed, "a");
    CHECK(!ed->msg_error && ed->ai->hunks == 2);
    CHECK_STR(read_file(IN_REPO("other.c")), "x\nwhy\n");

    write_file(tmp_path("away.c"), "z\n");               /* the AI's copy moved on since the diff */
    AiStrBuf p = { 0 };
    ai_strbuf_printf(&p, "%s/code.c", ed->ai->work.path);
    write_file(p.s, "something else\n");
    type(ed, "gga");
    CHECK(ed->msg_error && has(ed->msg, "changed since the diff") && ed->ai->changes.n == 1);
    CHECK_STR(read_file(IN_REPO("code.c")), TEN);
    ai_strbuf_free(&p);
    finish(ed);
}

static void test_review_new_and_odd_files(void)
{
    SoapEditor *ed = repo_editor("exit 1");
    write_file(IN_REPO("nonl.c"), "a\nb");
    write_file(IN_REPO("crlf.c"), "a\r\nb\r\n");
    write_file(IN_REPO("gone.c"), "g\n");
    write_file(IN_REPO("bin"), "\x01\x02");
    chmod(IN_REPO("bin"), 0755);
    git_says(tmp_path("repo"), "add", "-A", NULL);
    git_says(tmp_path("repo"), "commit", "-q", "-mtwo");
    call(ed, "write_file", "{\"path\":\"d/new.c\",\"content\":\"int n;\\n\"}");
    call(ed, "write_file", "{\"path\":\"empty\",\"content\":\"\"}");
    call(ed, "delete_file", "{\"path\":\"gone.c\"}");
    stage(ed, "nonl.c", "b", "B");
    stage(ed, "crlf.c", "b\\r\\n", "B\\n");
    AiStrBuf p = { 0 };
    ai_strbuf_printf(&p, "%s/bin", ed->ai->work.path);
    write_file(p.s, "\x01\x03");                          /* a command did that */
    ai_strbuf_free(&p);
    command(ed, "ai diff");
    const char *d = text_of(ed->ai->diff);
    CHECK(ed->ai->hunks == 6 && ed->ai->changes.n == 6);
    CHECK(has(d, "-b␍\n+B"));                             /* the line end can be seen */
    CHECK(has(d, "+++ b/gone.c\n\\ The file is deleted\n@@ -1,1 +0,0 @@\n-g"));
    CHECK(has(d, "+++ b/empty\n\\ New and empty\n"));
    CHECK(has(d, "--- /dev/null\n+++ b/d/new.c\n@@ -0,0 +1,1 @@\n+int n;"));
    while (!has(buffer_line(ed->ai->diff, ed->ai->diff->cur.row)->s, "d/new.c"))
        type(ed, "j");
    type(ed, "gf");
    CHECK(has(ed->msg, "new") && editor_buf(ed) == ed->ai->diff);
    for (int i = 0; i < 6; i++) {
        type(ed, "gga");
        CHECK(!ed->msg_error);
    }
    CHECK(ed->ai->hunks == 0);
    CHECK_STR(read_file(IN_REPO("d/new.c")), "int n;\n");
    CHECK_STR(read_file(IN_REPO("empty")), "");
    CHECK_STR(read_file(IN_REPO("nonl.c")), "a\nB");
    CHECK_STR(read_file(IN_REPO("crlf.c")), "a\r\nB\n");
    CHECK_STR(read_file(IN_REPO("bin")), "\x01\x03");
    CHECK(access(IN_REPO("bin"), X_OK) == 0 && access(IN_REPO("gone.c"), F_OK) < 0);
    finish(ed);

    ed = reviewing();                                     /* the same, rejected */
    call(ed, "write_file", "{\"path\":\"d/new.c\",\"content\":\"int n;\\n\"}");
    call(ed, "delete_file", "{\"path\":\"other.c\"}");
    for (int i = 0; i < 4; i++) {
        type(ed, "ggx");
        CHECK(!ed->msg_error);
    }
    CHECK(ed->ai->hunks == 0 && ed->ai->changes.n == 0);
    finish(ed);
}

/* Random edits: accepted one by one they give exactly what the AI wrote. */
static void test_review_random(void)
{
    SoapEditor *ed = reviewing();
    unsigned seed = 5;
    AiStrBuf p = { 0 };
    ai_strbuf_printf(&p, "%s/code.c", ed->ai->work.path);
    write_file(p.s, TEN);
    for (int round = 0; round < 12; round++) {
        char now[500], want[900] = "";
        snprintf(now, sizeof now, "%s", read_file(IN_REPO("code.c")));
        for (char *s = strtok(now, "\n"); s; s = strtok(NULL, "\n")) {
            seed = seed * 1103515245u + 12345u;
            unsigned what = (seed >> 16) % 6;
            size_t n = strlen(want);
            if (what && n < 300)
                snprintf(want + n, sizeof want - n, "%s\n%s", s, what == 1 ? "n\nm\n" : "");
        }
        if (round % 2 && want[0])
            want[strlen(want) - 1] = '\0';                /* no \n at the end */
        write_file(p.s, want);
        ai_review_refresh(ed);
        for (size_t steps = 0; ed->ai->hunks && steps < 50; steps++) {
            type(ed, steps % 2 ? "gg" : "G");
            type(ed, "a");
            CHECK(!ed->msg_error);
        }
        CHECK_STR(read_file(IN_REPO("code.c")), want);
    }
    ai_strbuf_free(&p);
    finish(ed);
}

/* ---- the rest ------------------------------------------------------------------------------------ */

static void test_review_keys_elsewhere(void)
{
    SoapEditor *ed = reviewing();
    type(ed, "gf");
    Buffer *b = editor_buf(ed);
    type(ed, "ggx");                                     /* as always */
    CHECK_STR(buffer_line(b, 0)->s, "");
    type(ed, "a7");
    keymap_handle(ed, KEY_ESC);
    type(ed, "r8");
    CHECK_STR(buffer_line(b, 0)->s, "8");
    CHECK(ed->ai->hunks == 2);
    type(ed, "gf");
    CHECK(!ed->msg_error && has(ed->msg, "gf opens"));
    finish(ed);

    ed = reviewing();                                    /* the keys follow a remap */
    KeyConfError err;
    CHECK(keymap_apply_text(ed, "[normal]\nappend = Q\ndelete_char = U\n", &err) == 0);
    type(ed, "a");
    CHECK(ed->ai->hunks == 2);
    type(ed, "Q");
    CHECK(ed->ai->hunks == 1);
    type(ed, "U");
    CHECK(ed->ai->hunks == 0);
    finish(ed);
}

/* A whole turn: the model edits, the user reviews, the model sees it. */
static void test_stage_turn(void)
{
    SoapEditor *ed = agent_editor();
    CHECK(ed->ai->mode == AI_RUN);
    answer(1, CALL(0, "c1", "edit_file", "{\\\"path\\\":\\\"code.c\\\",\\\"old_str\\\":\\\"int b;\\\","
                                         "\\\"new_str\\\":\\\"long b;\\\"}")
              CALL(1, "c2", "edit_file", "{\\\"path\\\":\\\"code.c\\\",\\\"old_str\\\":\\\"int\\\","
                                         "\\\"new_str\\\":\\\"x\\\"}"));
    answer(2, CALL(0, "c3", "read_file", "{\\\"path\\\":\\\"code.c\\\"}"));
    answer(3, DELTA("Done."));
    ask(ed, "@code.c longer");
    CHECK(spin(ed) && !ed->ai->failed);
    CHECK(has(body(1), "RUN mode") && has(body(1), "\"name\":\"edit_file\""));
    CHECK(has(body(2), "Edited code.c (+1 -1)\\n@@ -1,3 +1,3 @@\\n") && has(body(2), "-   2 | int b;\\n+   2 | long b;"));
    CHECK(has(body(2), "Error: old_str is in the file 2 times") && has(body(2), "[soap: there is no git here"));
    CHECK(has(body(3), "   1 | int a;\\n   2 | long b;\\n   3 | int c;"));
    CHECK(has(transcript(ed), "▸ edit_file code.c (+1 -1)\n") &&
          has(transcript(ed), "1 edit to review in 1 file: :ai diff shows them"));
    check_in_step(ed);
    CHECK_STR(text_of(ed->ai->brief_buf), "");
    CHECK_STR(read_file(tmp_path("code.c")), "int a;\nlong b;\nint c;\n");
    CHECK(drawn(ed, "1hunk · no-git: snapshot]") && has(transcript(ed), "changes your files directly"));
    command(ed, "ai land");
    CHECK(!ed->msg_error && ed->ai->hunks == 0);
    CHECK_STR(read_file(tmp_path("code.c")), "int a;\nlong b;\nint c;\n");
    answer(4, DELTA("ok"));
    ask(ed, "thanks");
    CHECK(spin(ed) && !has(transcript(ed) + strlen(transcript(ed)) - 40, "to review"));
    finish(ed);
}

/* A project that is in no git repository: the files change at once, and can
 * be brought back. */
static void test_review_without_git(void)
{
    SoapEditor *ed = ai_editor("exit 1");
    write_file(tmp_path("code.c"), TEN);
    write_file(tmp_path("other.c"), "x\ny\n");
    look(ed);
    stage(ed, "code.c", "1\\n2\\n3", "1\\ntwo\\nmore\\n3");
    stage(ed, "code.c", "\\n11\\n", "\\n");
    stage(ed, "other.c", "y", "why");
    CHECK(ed->ai->work.kind == AI_WT_SNAPSHOT && ed->refresh.due);
    CHECK_STR(read_file(tmp_path("code.c")), DONE);
    command(ed, "ai diff");
    CHECK(ed->ai->hunks == 3);
    type(ed, "a");                                       /* accepting: it is there already */
    CHECK(!ed->msg_error && ed->ai->hunks == 2);
    CHECK_STR(read_file(tmp_path("code.c")), DONE);
    type(ed, "x");
    CHECK(!ed->msg_error && ed->ai->hunks == 1);
    CHECK_STR(read_file(tmp_path("code.c")), "1\ntwo\nmore\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n");
    stage(ed, "code.c", "12", "twelve");
    write_file(tmp_path("other.c"), "x\nwhy\nmine\n");   /* the user was there: not all of it goes */
    type(ed, "gax");
    CHECK(has(ed->msg, "once more") && ed->ai->changes.n == 2);
    type(ed, "gax");
    CHECK(ed->msg_error && has(ed->msg, "other.c") && ed->ai->changes.n == 1);
    CHECK_STR(read_file(tmp_path("code.c")), "1\ntwo\nmore\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n");
    CHECK_STR(read_file(tmp_path("other.c")), "x\nwhy\nmine\n");
    type(ed, "x");                                       /* the hunk, as it was shown */
    CHECK_STR(read_file(tmp_path("other.c")), "x\ny\n");
    CHECK(ed->ai->changes.n == 0);
    finish(ed);
}

void run_ai_review_tests(void)
{
    RUN(test_review_keys);
    RUN(test_review_land_drop);
    RUN(test_review_file_and_goto);
    RUN(test_review_conflicts);
    RUN(test_review_new_and_odd_files);
    RUN(test_review_random);
    RUN(test_review_keys_elsewhere);
    RUN(test_stage_turn);
    RUN(test_review_without_git);
}
