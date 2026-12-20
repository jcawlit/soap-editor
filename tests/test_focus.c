/* test_focus.c — going between windows and workspaces (actions_focus.c), and
 * keys.conf files with lines that cannot be used (keymap_conf.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "editor.h"
#include "editor_term.h"
#include "keymap.h"
#include "render.h"
#include "term.h"
#include "test.h"

static void alt(SoapEditor *ed, int c) { keymap_handle(ed, KEY_ALT(c)); }
static size_t pane(const SoapEditor *ed) { return layout_ws(&ed->layout)->active; }

/* A file on the left; on the right a terminal, focused. */
static SoapEditor *file_and_term(void)
{
    setenv("SHELL", "/bin/sh", 1);
    write_file(tmp_path("focus.txt"), "one\ntwo\n");
    SoapEditor *ed = editor_in(tmp_path("focus.txt"));
    ed->screen_rows = 30;
    ed->screen_cols = 120;
    keymap_handle(ed, CTRL_KEY('t'));
    return ed;
}

static void test_focus_lands_in_normal(void)
{
    SoapEditor *ed = file_and_term();
    CHECK(ed->mode == MODE_TERM && pane(ed) == 1);
    alt(ed, 'h');
    CHECK(ed->mode == MODE_NORMAL && pane(ed) == 0);
    type(ed, "A!");                                 /* after the last character */
    alt(ed, 'l');
    CHECK(ed->mode == MODE_NORMAL && pane(ed) == 1); /* i types into it */
    type(ed, "i");
    CHECK(ed->mode == MODE_TERM);
    alt(ed, 'h');
    CHECK(ed->mode == MODE_NORMAL && editor_buf(ed)->cur.col == 3); /* as after Esc */
    type(ed, "a?");
    CHECK_STR(text_of(editor_buf(ed)), "one!?\ntwo");
    keymap_handle(ed, KEY_ESC);
    type(ed, "u");                                  /* each visit is its own undo step */
    CHECK_STR(text_of(editor_buf(ed)), "one!\ntwo");

    alt(ed, 'l');
    type(ed, "i");                                  /* by way of the sidebar too */
    alt(ed, 'h');
    alt(ed, 'h');
    CHECK(ed->mode == MODE_TREE);
    alt(ed, 'l');
    alt(ed, 'l');
    CHECK(ed->mode == MODE_NORMAL && pane(ed) == 1);
    type(ed, "i");
    alt(ed, 'l');                                   /* nowhere to go: you type on */
    alt(ed, 'i');
    alt(ed, '1');
    CHECK(ed->mode == MODE_TERM);
    alt(ed, 'h');
    type(ed, "v");
    alt(ed, 'l');
    alt(ed, 'h');
    CHECK(ed->mode == MODE_NORMAL);                 /* a selection is not kept */
    editor_free(ed);
    CHECK(no_children());
}

/* A terminal you went to shows new output, until you move the cursor. */
static void test_term_normal_follows(void)
{
    SoapEditor *ed = file_and_term();
    editor_scroll(ed);
    TermPane *tp = editor_term(ed);
    alt(ed, 'h');
    alt(ed, 'l');
    editor_term_sync(ed);
    CHECK(ed->mode == MODE_NORMAL);
    for (int i = 0; i < 100; i++)
        vterm_feed(&tp->vt, "line\r\n", 6);
    tp->gen++;
    editor_term_sync(ed);
    editor_scroll(ed);
    CHECK(tp->back == 0);
    CHECK(editor_buf(ed)->cur.row == (size_t)(tp->vt.sb_count + tp->vt.cy));
    type(ed, "5k");
    size_t row = editor_buf(ed)->cur.row;
    for (int i = 0; i < 100; i++)
        vterm_feed(&tp->vt, "more\r\n", 6);
    tp->gen++;
    editor_term_sync(ed);
    editor_scroll(ed);
    CHECK(editor_buf(ed)->cur.row == row && tp->back > 0); /* reading: it stays */
    type(ed, "i");
    CHECK(tp->back == 0);                           /* and back to the newest */
    alt(ed, 'h');
    alt(ed, 'l');
    editor_term_sync(ed);
    CHECK(editor_buf(ed)->cur.row == (size_t)(tp->vt.sb_count + tp->vt.cy));
    editor_free(ed);
}

static void test_focus_not_repeated(void)
{
    SoapEditor *ed = file_and_term();
    alt(ed, 'h');
    type(ed, "x");
    type(ed, "iQ");
    alt(ed, 'l');
    alt(ed, 'h');
    keymap_handle(ed, KEY_ESC);
    type(ed, ".");                                  /* the x, not the trip to the terminal */
    CHECK(pane(ed) == 0 && ed->mode == MODE_NORMAL);
    CHECK_STR(text_of(editor_buf(ed)), "ne\ntwo");
    editor_free(ed);
}

static void test_workspace_keys(void)
{
    SoapEditor *ed = file_and_term();
    alt(ed, 'o');
    CHECK(pane(ed) == 0);
    alt(ed, 'o');
    CHECK(pane(ed) == 1 && ed->mode == MODE_NORMAL);
    type(ed, "i");
    alt(ed, '2');
    CHECK(ed->msg_error && strstr(ed->msg, "No workspace 2 (there is 1)") && ed->mode == MODE_TERM);
    alt(ed, 'h');
    command(ed, "ws new");
    CHECK(ed->layout.active == 1);
    alt(ed, 'o');                                   /* back over the workspace */
    CHECK(ed->layout.active == 0 && pane(ed) == 0);
    alt(ed, 'l');
    alt(ed, '2');                                   /* out of a terminal */
    CHECK(ed->layout.active == 1 && ed->mode == MODE_NORMAL);
    alt(ed, '1');
    CHECK(ed->layout.active == 0 && pane(ed) == 1 && ed->mode == MODE_NORMAL);
    type(ed, "i");
    alt(ed, 'H');                                   /* moving it keeps its place in the history */
    CHECK(ed->mode == MODE_TERM);
    alt(ed, '2');
    alt(ed, 'o');
    CHECK(ed->layout.active == 0 && editor_term(ed));
    alt(ed, '2');
    command(ed, "q");
    alt(ed, 'o');                                   /* that window is gone */
    CHECK(strstr(ed->msg, "No other window"));
    editor_free(ed);
}

static void test_zoom(void)
{
    SoapEditor *ed = file_and_term();
    Geometry g;
    ABuf ab = { 0 };
    editor_scroll(ed);
    TermPane *tp = editor_term(ed);
    int cols = tp->vt.cols;
    alt(ed, 'z');
    editor_geometry(ed, &g);
    CHECK(!g.sidebar_w && g.pane_w[1] == 120 && g.pane_w[0] == 0 && ed->mode == MODE_TERM);
    editor_scroll(ed);
    render_frame(ed, &ab);
    CHECK(tp->vt.cols == 120 && !ab.oom && strstr(ab.data, "(zoom)"));
    alt(ed, 'o');                                   /* swaps what fills the screen */
    editor_geometry(ed, &g);
    CHECK(pane(ed) == 0 && g.pane_w[0] == 120);
    editor_scroll(ed);
    render_frame(ed, &ab);
    CHECK(tp->vt.cols == 120);                      /* hidden: not resized */
    alt(ed, 'k');                                   /* nothing there: still zoomed */
    CHECK(layout_ws(&ed->layout)->zoom);
    alt(ed, 'l');                                   /* a direction shows them all */
    editor_scroll(ed);
    CHECK(!layout_ws(&ed->layout)->zoom && pane(ed) == 1 && tp->vt.cols == cols);

    alt(ed, 'h');
    alt(ed, 'h');
    CHECK(ed->mode == MODE_TREE);
    alt(ed, 'z');                                   /* from the sidebar, which it hides */
    CHECK(ed->mode == MODE_NORMAL && layout_ws(&ed->layout)->zoom);
    keymap_handle(ed, CTRL_KEY('b'));
    CHECK(ed->sidebar_visible && !layout_ws(&ed->layout)->zoom);
    alt(ed, 'z');
    command(ed, "vs");
    CHECK(!layout_ws(&ed->layout)->zoom);           /* a new window is seen */
    ab_free(&ab);
    editor_free(ed);
}

/* ---- keys.conf ------------------------------------------------------------------------- */

static KeyAction bound(const SoapEditor *ed, Mode m, int k1, int k2)
{
    int keys[2] = { k1, k2 };
    return keymap_lookup(ed, m, keys, k2 ? 2 : 1);
}

static int load(SoapEditor *ed, const char *text)
{
    char path[1024];
    CHECK(keymap_config_path(path, sizeof path) == 0);
    write_file(path, text);
    int rc = keymap_load_user_config(ed);
    remove(path);
    return rc;
}

/* Files written before line_break and the Alt keys existed. */
static void test_old_keys_conf(void)
{
    SoapEditor *ed = editor_in(tmp_path("focus.txt"));
    CHECK(load(ed, "[normal]\nfocus_left = C-h\n[insert]\nescape = Esc jj\n"
                   "newline = Enter C-j\n[term]\nfocus_left = C-h\n") == 0);
    CHECK(!ed->msg_error && bound(ed, MODE_INSERT, 'j', 'j') == act_insert_escape);
    CHECK(bound(ed, MODE_INSERT, CTRL_KEY('j'), 0) == act_insert_newline);
    CHECK(bound(ed, MODE_INSERT, KEY_ALT_ENTER, 0) == act_insert_line_break);
    CHECK(bound(ed, MODE_TERM, KEY_ALT('h'), 0) == act_focus_left);
    CHECK(load(ed, "[normal]\nmove_left = M-h\n") == 0); /* Alt+h moved windows then */
    CHECK(bound(ed, MODE_NORMAL, KEY_ALT('h'), 0) == act_move_left);
    editor_free(ed);
}

static void test_bad_lines_skipped(void)
{
    SoapEditor *ed = editor_in(tmp_path("focus.txt"));
    CHECK(load(ed, "[normal]\nleft = C-\nundo = U\nfrobnicate = z\n[insert]\nescape = Esc jj\n") < 0);
    CHECK(ed->msg_error && strstr(ed->msg, "line 2 skipped") && strstr(ed->msg, "and 1 more"));
    CHECK(bound(ed, MODE_NORMAL, 'U', 0) == act_undo && bound(ed, MODE_NORMAL, 'h', 0) == act_left);
    CHECK(bound(ed, MODE_INSERT, 'j', 'j') == act_insert_escape);
    /* the lines of a bad section do not land in the one above it */
    CHECK(load(ed, "[normal]\nundo = U\n[inserts]\nredo = Q\n[insert]\nescape = Esc jk") < 0);
    CHECK(bound(ed, MODE_NORMAL, 'Q', 0) == NULL && bound(ed, MODE_NORMAL, 'U', 0) == act_undo);
    CHECK(bound(ed, MODE_INSERT, 'j', 'k') == act_insert_escape);
    CHECK(load(ed, "[normal]\ncommand =\nundo = U\n") < 0);   /* lockout: that line goes */
    CHECK(bound(ed, MODE_NORMAL, ':', 0) == act_command_prompt);
    CHECK(bound(ed, MODE_NORMAL, 'U', 0) == act_undo);
    editor_free(ed);
}

void run_focus_tests(void)
{
    RUN(test_focus_lands_in_normal);
    RUN(test_term_normal_follows);
    RUN(test_focus_not_repeated);
    RUN(test_workspace_keys);
    RUN(test_zoom);
    RUN(test_old_keys_conf);
    RUN(test_bad_lines_skipped);
}
