/* test_director.c — unit tests for director-cut features:
 * themes, :set, :w <path>, smart Makefile/2sp indentation, >>/<<, new Vim
 * motions (W/B/E, {/}, zz/zt/zb, *, #, ?, o, ip/i<, m/', s/S, ~, C-a/C-x,
 * macros q/@), new syntax languages, clickable header/sidebar, and gs send-to-agent. */
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "editor.h"
#include "editor_term.h"
#include "keymap.h"
#include "mouse.h"
#include "syntax.h"
#include "term.h"
#include "test.h"

static void test_themes_and_settings(void)
{
    write_file(tmp_path("set_test.c"), "int main(void)\n{\n    return 0;\n}\n");
    SoapEditor *ed = editor_in(tmp_path("set_test.c"));
    CHECK_STR(ed->theme->name, "tokyo");
    CHECK(ed->opts.relnum == 1 && ed->opts.nonum == 0);

    command(ed, "theme");
    CHECK(!ed->msg_error && strstr(ed->msg, "*tokyo") && strstr(ed->msg, "paper"));
    command(ed, "theme forest");
    CHECK(!ed->msg_error && strcmp(ed->theme->name, "forest") == 0);
    command(ed, "theme rose");
    CHECK(!ed->msg_error && strcmp(ed->theme->name, "rose") == 0);
    command(ed, "theme paper");
    CHECK(!ed->msg_error && strcmp(ed->theme->name, "paper") == 0);
    command(ed, "theme bogus");
    CHECK(ed->msg_error);

    command(ed, "set nornu");
    CHECK(ed->opts.relnum == 0);
    command(ed, "set nonu");
    CHECK(ed->opts.nonum == 1 && editor_gutter_w(ed, editor_buf(ed)) == 1);
    command(ed, "set nu");
    CHECK(ed->opts.nonum == 0 && editor_gutter_w(ed, editor_buf(ed)) >= 5);
    command(ed, "set wrap");
    CHECK(editor_wraps_buf(ed, editor_buf(ed)) == 1);
    command(ed, "set nowrap");
    CHECK(editor_wraps_buf(ed, editor_buf(ed)) == 0);
    command(ed, "set ts=2");
    CHECK(editor_tab_width(ed, editor_buf(ed)) == 2);
    command(ed, "set noet");
    CHECK(editor_buf(ed)->use_tabs == 1);
    command(ed, "set et");
    CHECK(editor_buf(ed)->use_tabs == 0);
    editor_free(ed);
}

static void test_save_as_and_indent_detect(void)
{
    write_file(tmp_path("orig.txt"), "hello world\n");
    SoapEditor *ed = editor_in(tmp_path("orig.txt"));
    char cmd[1100];
    snprintf(cmd, sizeof cmd, "w %s", tmp_path("saved_copy.rs"));
    command(ed, cmd);
    CHECK(!ed->msg_error);
    CHECK(strstr(editor_buf(ed)->path, "saved_copy.rs") != NULL);
    CHECK(editor_buf(ed)->syntax == syntax_named("rust"));
    CHECK_STR(read_file(tmp_path("saved_copy.rs")), "hello world\n");

    /* Makefile uses literal '\t' when pressing Tab in INSERT! */
    write_file(tmp_path("Makefile"), "all:\n\techo hi\n");
    snprintf(cmd, sizeof cmd, "e %s", tmp_path("Makefile"));
    command(ed, cmd);
    CHECK(editor_buf(ed)->use_tabs == 1);
    type(ed, "jo");
    keymap_handle(ed, KEY_TAB);
    type(ed, "echo bye");
    keymap_handle(ed, KEY_ESC);
    CHECK(editor_buf(ed)->lines[2].s[0] == '\t');

    /* 2-space file auto-detected */
    write_file(tmp_path("two.ts"), "function f() {\n  const x = 1;\n  return x;\n}\n");
    snprintf(cmd, sizeof cmd, "e! %s", tmp_path("two.ts"));
    command(ed, cmd);
    CHECK(editor_buf(ed)->use_tabs == 0 && editor_tab_width(ed, editor_buf(ed)) == 2);
    type(ed, ">>");
    CHECK(strncmp(editor_buf(ed)->lines[0].s, "  function", 10) == 0);
    type(ed, "<<");
    CHECK(strncmp(editor_buf(ed)->lines[0].s, "function", 8) == 0);

    editor_free(ed);
}

static void test_vim_motions_and_search(void)
{
    write_file(tmp_path("mot.txt"),
               "foo-bar baz-qux end\n"
               "second line\n"
               "\n"
               "para two alpha\n"
               "para two beta\n"
               "\n"
               "foo-bar again\n");
    SoapEditor *ed = editor_in(tmp_path("mot.txt"));
    Buffer *b = editor_buf(ed);

    /* W, B, E */
    type(ed, "W");
    CHECK(b->cur.col == 8); /* baz-qux */
    type(ed, "E");
    CHECK(b->cur.col == 14); /* 'x' */
    type(ed, "B");
    CHECK(b->cur.col == 8);

    /* } and { */
    type(ed, "}");
    CHECK(b->cur.row == 2); /* blank line */
    type(ed, "}");
    CHECK(b->cur.row == 5);
    type(ed, "{");
    CHECK(b->cur.row == 2);
    type(ed, "{");
    CHECK(b->cur.row == 0);

    /* * and # */
    type(ed, "*");
    CHECK(b->cur.row == 6 && b->cur.col == 0);
    type(ed, "#");
    CHECK(b->cur.row == 0 && b->cur.col == 0);

    /* ? backward search */
    keymap_handle(ed, '?');
    type(ed, "para");
    keymap_handle(ed, KEY_ENTER);
    CHECK(b->cur.row == 4);
    type(ed, "n"); /* continues backward! */
    CHECK(b->cur.row == 3);
    type(ed, "N"); /* reverses to forward! */
    CHECK(b->cur.row == 4);

    /* Marks m<a-z> and '<a-z> */
    b->cur = (Pos){ 3, 5 };
    type(ed, "ma");
    type(ed, "gg");
    CHECK(b->cur.row == 0);
    type(ed, "'a");
    CHECK(b->cur.row == 3 && b->cur.col == 5);

    /* VISUAL o swaps ends */
    b->cur = (Pos){ 0, 0 };
    type(ed, "vll");
    CHECK(b->cur.col == 2 && ed->vanchor.col == 0);
    type(ed, "o");
    CHECK(b->cur.col == 0 && ed->vanchor.col == 2);
    keymap_handle(ed, KEY_ESC);

    /* zz / zt / zb (screen_rows=10 -> text_rows=6) */
    ed->screen_rows = 10;
    b->cur = (Pos){ 6, 0 };
    type(ed, "zt");
    CHECK(layout_view(&ed->layout)->rowoff == 6);
    type(ed, "zz");
    CHECK(layout_view(&ed->layout)->rowoff == 3);
    type(ed, "zb");
    CHECK(layout_view(&ed->layout)->rowoff == 1);

    editor_free(ed);
}

static void test_vim_edits_objects_and_macros(void)
{
    write_file(tmp_path("edit2.txt"), "hello <world> 41\nfoo\nbar\n\nbaz\n");
    SoapEditor *ed = editor_in(tmp_path("edit2.txt"));
    Buffer *b = editor_buf(ed);

    /* ~ toggle case in NORMAL and VISUAL */
    type(ed, "3~");
    CHECK(strncmp(b->lines[0].s, "HELlo", 5) == 0);
    b->cur = (Pos){ 0, 0 };
    type(ed, "vll~");
    CHECK(strncmp(b->lines[0].s, "hello", 5) == 0);

    /* Ctrl+a and Ctrl+x */
    b->cur = (Pos){ 0, 0 };
    keymap_handle(ed, CTRL_KEY('a'));
    CHECK_STR(b->lines[0].s, "hello <world> 42");
    type(ed, "5");
    keymap_handle(ed, CTRL_KEY('x'));
    CHECK_STR(b->lines[0].s, "hello <world> 37");

    /* ci< angle bracket text object */
    b->cur = (Pos){ 0, 8 };
    type(ed, "ci<rust");
    keymap_handle(ed, KEY_ESC);
    CHECK_STR(b->lines[0].s, "hello <rust> 37");

    /* dip paragraph text object */
    b->cur = (Pos){ 1, 0 };
    type(ed, "dip");
    CHECK_STR(b->lines[0].s, "");
    type(ed, "u");
    CHECK_STR(b->lines[0].s, "hello <rust> 37");

    /* s and S */
    b->cur = (Pos){ 1, 0 };
    type(ed, "sF");
    keymap_handle(ed, KEY_ESC);
    CHECK_STR(b->lines[1].s, "Foo");
    type(ed, "SNEW");
    keymap_handle(ed, KEY_ESC);
    CHECK_STR(b->lines[1].s, "NEW");

    /* Macros: qa ... q, @a, @@ */
    b->cur = (Pos){ 1, 0 };
    type(ed, "qaA!");
    keymap_handle(ed, KEY_ESC);
    type(ed, "jq");
    CHECK(!ed->macro.rec);
    CHECK_STR(b->lines[1].s, "NEW!");
    type(ed, "@a");
    CHECK_STR(b->lines[2].s, "bar!");

    editor_free(ed);
}

static void test_new_languages_and_clickable_chrome(void)
{
    CHECK(syntax_for_path("main.rs") == syntax_named("rust"));
    CHECK(syntax_for_path("srv.go") == syntax_named("go"));
    CHECK(syntax_for_path("app.cpp") == syntax_named("cpp"));
    CHECK(syntax_for_path("cfg.yaml") == syntax_named("yaml"));
    CHECK(syntax_for_path("Cargo.toml") == syntax_named("toml"));
    CHECK(syntax_for_path("schema.sql") == syntax_named("sql"));
    CHECK(syntax_for_path("index.html") == syntax_named("html"));
    CHECK(syntax_for_path("style.css") == syntax_named("css"));

    /* Alt+t creates a new workspace; clicking row 1 switches back */
    write_file(tmp_path("ws1.c"), "int a;\n");
    SoapEditor *ed = editor_in(tmp_path("ws1.c"));
    keymap_handle(ed, KEY_ALT('t'));
    CHECK(ed->layout.nws == 2 && ed->layout.active == 1);
    MouseEvent ev = { .kind = MOUSE_PRESS, .button = 0, .row = 1, .col = 9 };
    mouse_handle(ed, &ev);
    CHECK(ed->layout.active == 0);
    editor_free(ed);
}

static void test_send_to_agent_gs(void)
{
    write_file(tmp_path("ctx.c"), "int alpha = 1;\nint beta = 2;\nint gamma = 3;\n");
    SoapEditor *ed = editor_in(tmp_path("ctx.c"));
    ed->screen_rows = 30;
    ed->screen_cols = 120;
    keymap_handle(ed, CTRL_KEY('t')); /* pane 1 = live shell */
    keymap_handle(ed, KEY_ALT('h'));  /* back to pane 0 (ctx.c) */
    CHECK(layout_ws(&ed->layout)->active == 0);

    type(ed, "jgs"); /* NORMAL gs on line 2 */
    CHECK(!ed->msg_error && strstr(ed->msg, "ctx.c:2"));

    type(ed, "Vjgs"); /* VISUAL gs on lines 2-3 */
    CHECK(!ed->msg_error && strstr(ed->msg, "ctx.c:L2-L3"));
    CHECK(ed->mode == MODE_NORMAL);

    command(ed, "qa!");
    editor_free(ed);
    CHECK(no_children());
}

void run_director_tests(void)
{
    RUN(test_themes_and_settings);
    RUN(test_save_as_and_indent_detect);
    RUN(test_vim_motions_and_search);
    RUN(test_vim_edits_objects_and_macros);
    RUN(test_new_languages_and_clickable_chrome);
    RUN(test_send_to_agent_gs);
}
