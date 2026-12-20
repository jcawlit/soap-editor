/* test_trust.c — nothing is lost: kept undo, programs still running at :q, text
 * rescued when soap is cut off, and yanks that survive a delete. */
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "editor.h"
#include "editor_refresh.h"
#include "editor_rescue.h"
#include "editor_term.h"
#include "keymap.h"
#include "term.h"
#include "test.h"

static SoapEditor *on(const char *name, const char *text)
{
    write_file(tmp_path(name), text);
    SoapEditor *ed = editor_in(tmp_path(name));
    ed->screen_rows = 30;
    ed->screen_cols = 120;
    return ed;
}

static void open_file(SoapEditor *ed, const char *name)
{
    char cmd[700];
    snprintf(cmd, sizeof cmd, "e %s", tmp_path(name));
    command(ed, cmd);
}

static void test_undo_kept(void)
{
    write_file(tmp_path("tb.txt"), "b\n");
    SoapEditor *ed = on("ta.txt", "one\ntwo\nthree\n");
    type(ed, "jx");
    command(ed, "w");
    open_file(ed, "tb.txt");
    open_file(ed, "ta.txt");
    CHECK(editor_buf(ed)->cur.row == 1);              /* where you were */
    type(ed, "u");
    CHECK_STR(text_of(editor_buf(ed)), "one\ntwo\nthree");
    command(ed, "w");
    open_file(ed, "tb.txt");
    write_file(tmp_path("ta.txt"), "another program\n"); /* it changed meanwhile */
    open_file(ed, "ta.txt");
    CHECK_STR(text_of(editor_buf(ed)), "another program");
    type(ed, "u");
    CHECK_STR(text_of(editor_buf(ed)), "one\ntwo\nthree");
    command(ed, "w!");
    open_file(ed, "tb.txt");
    remove(tmp_path("ta.txt"));                       /* gone: an empty new file, no ghost */
    open_file(ed, "ta.txt");
    CHECK_STR(text_of(editor_buf(ed)), "");
    open_file(ed, "tb.txt");
    type(ed, "x");
    command(ed, "e! /dev/null");                      /* thrown away: not kept */
    open_file(ed, "tb.txt");
    CHECK_STR(text_of(editor_buf(ed)), "b");
    for (int i = 0; i < LAYOUT_PARKED + 3; i++) {     /* only so many */
        char name[32];
        snprintf(name, sizeof name, "park%d.txt", i);
        write_file(tmp_path(name), "x\n");
        open_file(ed, name);
    }
    CHECK(ed->layout.nparked == LAYOUT_PARKED);
    editor_free(ed);
}

static int wait_busy(TermPane *tp, int want)
{
    for (int i = 0; i < 200; i++) {
        struct pollfd p = { tp->fd, POLLIN, 0 };
        poll(&p, 1, 20);
        termpane_pump(tp);
        if (termpane_at_prompt(tp) != want)
            return 1;
    }
    return 0;
}

static void test_quit_asks(void)
{
    setenv("SHELL", "/bin/sh", 1);
    SoapEditor *ed = on("q.txt", "q\n");
    keymap_handle(ed, CTRL_KEY('t'));
    TermPane *tp = editor_term(ed);
    type(ed, "sleep 60");
    keymap_handle(ed, KEY_ENTER);
    CHECK(wait_busy(tp, 1));
    keymap_handle(ed, CTRL_KEY('\\'));
    command(ed, "q");
    CHECK(ed->msg_error && strstr(ed->msg, "still running (:q!") && editor_term(ed) == tp);
    command(ed, "ws new");
    command(ed, "qa");
    CHECK(!ed->quit && strstr(ed->msg, "still running in workspace 1 (:qa!"));
    command(ed, "ws 1");
    command(ed, "ws close");
    CHECK(ed->layout.nws == 2 && strstr(ed->msg, "still running"));
    command(ed, "ws! close");
    CHECK(ed->layout.nws == 1 && !editor_term(ed));
    command(ed, "qa");                                /* nothing runs: no question */
    CHECK(ed->quit);
    editor_free(ed);
    CHECK(no_children());

    ed = on("q2.txt", "q\n");
    keymap_handle(ed, CTRL_KEY('t'));
    tp = editor_term(ed);
    type(ed, "sleep 60");
    keymap_handle(ed, KEY_ENTER);
    CHECK(wait_busy(tp, 1));
    keymap_handle(ed, CTRL_KEY('\\'));
    command(ed, "q!");
    CHECK(!editor_term(ed));
    command(ed, "qa");                                /* nothing runs: no question */
    CHECK(ed->quit);
    editor_free(ed);
    CHECK(no_children());
}

static void test_rescue(void)
{
    SoapEditor *ed = on("r1.txt", "saved\n");
    type(ed, "ihello ");
    char vs[700];
    snprintf(vs, sizeof vs, "vs %s", tmp_path("r1.txt")); /* in two windows: once */
    keymap_handle(ed, KEY_ESC);
    command(ed, vs);
    write_file(tmp_path("r2.txt"), "two\n");
    snprintf(vs, sizeof vs, "vs %s", tmp_path("r2.txt"));
    command(ed, vs);
    CHECK(rescue_save_all(ed) == 1);
    type(ed, "x");
    CHECK(rescue_save_all(ed) == 2);
    editor_free(ed);

    ed = editor_in(tmp_path("r1.txt"));
    CHECK(strstr(ed->msg, ":recover"));
    command(ed, "recover");
    CHECK_STR(text_of(editor_buf(ed)), "hello saved");
    CHECK(editor_buf(ed)->dirty && strstr(ed->msg, "2 more"));
    type(ed, "u");
    CHECK_STR(text_of(editor_buf(ed)), "saved");
    command(ed, "recover!");                          /* the second copy of the same file */
    CHECK(strstr(ed->msg, "gone"));
    CHECK_STR(text_of(editor_buf(ed)), "saved");
    command(ed, "w!");
    command(ed, "recover");                           /* no more here: the other file */
    CHECK(strstr(editor_buf(ed)->path, "r2.txt"));
    CHECK_STR(text_of(editor_buf(ed)), "wo");
    command(ed, "recover");
    CHECK(strstr(ed->msg, "Nothing to recover"));
    editor_free(ed);
}

static const char *g_clip;

static int fake_read(SoapEditor *ed, char **text, size_t *len)
{
    (void)ed;
    if (!g_clip)
        return -1;
    *text = strdup(g_clip);
    *len = strlen(g_clip);
    return 0;
}

static void test_yank_survives(void)
{
    SoapEditor *ed = on("y.txt", "one\ntwo\nthree\n");
    Buffer *b = editor_buf(ed);
    type(ed, "dd");
    type(ed, "p");                                    /* nothing yanked yet: the delete */
    CHECK_STR(text_of(b), "two\none\nthree");
    type(ed, "ggyyjddp");
    CHECK_STR(text_of(b), "two\nthree\ntwo");
    CHECK(strstr(ed->msg, "gp pastes what you deleted"));
    type(ed, "gp");
    CHECK_STR(text_of(b), "two\nthree\ntwo\none");
    type(ed, "gggP");
    CHECK_STR(text_of(b), "one\ntwo\nthree\ntwo\none");
    type(ed, "yyp");
    CHECK(!strstr(ed->msg, "gp"));                    /* the yank is newer */

    ed->clip_read = fake_read;
    g_clip = "from\r\nbrowser\r\n";
    type(ed, "ggp");
    CHECK_STR(b->lines[1].s, "from");
    CHECK_STR(b->lines[2].s, "browser");
    type(ed, "ggyy");
    g_clip = "one";                                   /* our own yank, still linewise */
    type(ed, "p");
    CHECK_STR(b->lines[1].s, "one");
    g_clip = NULL;                                    /* cannot be read */
    type(ed, "p");
    CHECK_STR(b->lines[2].s, "one");
    editor_free(ed);
}

static void test_yank_lights_up(void)
{
    SoapEditor *ed = on("l.txt", "one two\nthree\n");
    Pos s, e;
    int lines;
    CHECK(!editor_lit(ed, &s, &e, &lines) && editor_flash_timeout(ed, now_ms()) < 0);
    type(ed, "wyiw");
    CHECK(editor_lit(ed, &s, &e, &lines) && !lines && s.col == 4 && e.col == 6);
    CHECK(!editor_flash_tick(ed, ed->flash.until - 1) && editor_flash_tick(ed, ed->flash.until));
    CHECK(!editor_lit(ed, &s, &e, &lines));
    type(ed, "yy");
    CHECK(editor_lit(ed, &s, &e, &lines) && lines);
    type(ed, "x");
    CHECK(!editor_lit(ed, &s, &e, &lines));           /* the text moved */
    editor_free(ed);
}

static void test_wrapped_yank(void)
{
    SoapEditor *ed = on("w.txt", "w\n");
    char *const argv[] = { "cat", NULL };
    TermPane *tp = termpane_spawn(argv, NULL, 6, 10);
    CHECK(tp != NULL);
    layout_show_term(&ed->layout, tp);
    const char out[] = "0123456789abc\r\nshort\r\n012345678 next\r\n";
    vterm_feed(&tp->vt, out, sizeof out - 1);
    ed->mode = MODE_NORMAL;
    editor_term_sync(ed);
    type(ed, "ggVGy");
    CHECK(ed->reg.text && strncmp(ed->reg.text, "0123456789abc\nshort\n012345678 next", 34) == 0);
    type(ed, "ggjyy");                                /* from the middle of a line */
    CHECK_STR(ed->reg.text, "abc");
    editor_free(ed);
}

void run_trust_tests(void)
{
    RUN(test_undo_kept);
    RUN(test_quit_asks);
    RUN(test_rescue);
    RUN(test_yank_survives);
    RUN(test_yank_lights_up);
    RUN(test_wrapped_yank);
}
