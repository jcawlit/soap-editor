/* test_ai_review.c — the review: accepting and rejecting the AI's edits, files
 * that changed in between, and edits accepted into files that are not open. */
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

#define TEN "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n"

/* edit_file, as the model would call it. */
static void stage(SoapEditor *ed, const char *path, const char *old, const char *fresh)
{
    AiStrBuf args = { 0 };
    AiToolEnv env = ai_tool_env(ed);
    AiToolResult r;
    ai_strbuf_printf(&args, "{\"path\":\"%s\",\"old_str\":\"%s\",\"new_str\":\"%s\"}", path, old,
                     fresh);
    ai_tool_run(&env, "edit_file", args.s, args.len, &r);
    CHECK(r.edited && !r.failed);
    ai_review_edited(ed);
    ai_tool_result_free(&r);
    ai_strbuf_free(&args);
}

static Buffer *find(const SoapEditor *ed, const char *name)
{
    char *full = layout_normalize_path(tmp_path(name));
    Buffer *b = layout_find_buffer(&ed->layout, full);
    free(full);
    return b;
}

/* A command with a file of the project. */
static void on_file(SoapEditor *ed, const char *cmd, const char *name)
{
    char line[600];
    snprintf(line, sizeof line, "%s %s", cmd, tmp_path(name));
    command(ed, line);
}

static const char *saved(const Buffer *b) /* as :w would write it */
{
    static char out[500];
    AiStrBuf text = { 0 };
    ai_buffer_text(b, &text);
    snprintf(out, sizeof out, "%s", ai_strbuf_str(&text));
    ai_strbuf_free(&text);
    return out;
}

/* code.c is open with TEN in it, and the AI wants two edits; in the diff. */
static SoapEditor *reviewing(void)
{
    SoapEditor *ed = ai_editor("exit 1");
    write_file(tmp_path("code.c"), TEN);
    write_file(tmp_path("other.c"), "x\ny\n");
    editor_check_disk(ed);
    stage(ed, "code.c", "1\\n2\\n3", "1\\ntwo\\nmore\\n3");
    stage(ed, "code.c", "\\n11\\n", "\\n");
    command(ed, "ai diff");
    CHECK(editor_buf(ed) == ed->ai->diff && ed->ai->hunks == 2);
    return ed;
}

static void test_review_keys(void)
{
    SoapEditor *ed = reviewing();
    Buffer *d = ed->ai->diff, *b = find(ed, "code.c");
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

    type(ed, "a");                                       /* accept: in the Buffer, not on disk */
    CHECK(ed->mode == MODE_NORMAL && ed->ai->hunks == 1 && b->dirty);
    CHECK_STR(saved(b), "1\ntwo\nmore\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n");
    CHECK_STR(read_file(tmp_path("code.c")), TEN);
    CHECK(d->cur.row == 2 && has(text_of(d), "@@ -9,5 +9,4 @@"));
    type(ed, "x");                                       /* reject */
    CHECK(ed->ai->hunks == 0 && ed->ai->overlay.n == 0 && has(text_of(d), "No edits"));
    CHECK(has(saved(b), "\n11\n"));
    type(ed, "a");
    CHECK(has(ed->msg, "no edit on this line"));
    buffer_undo(b);
    CHECK_STR(saved(b), TEN);
    finish(ed);
}

static void test_review_file_and_undo(void)
{
    SoapEditor *ed = reviewing();
    Buffer *b = find(ed, "code.c");
    for (size_t i = 0; i < layout_ws(&ed->layout)->npanes; i++) /* the window on code.c */
        if (layout_ws(&ed->layout)->panes[i].view.buf == b)
            layout_ws(&ed->layout)->panes[i].view.cur = (Pos){ 11, 0 };
    type(ed, "A");
    CHECK_STR(saved(b), "1\ntwo\nmore\n3\n4\n5\n6\n7\n8\n9\n10\n12\n");
    CHECK(ed->ai->hunks == 0);
    for (size_t i = 0; i < layout_ws(&ed->layout)->npanes; i++)
        if (layout_ws(&ed->layout)->panes[i].view.buf == b) {
            CHECK(layout_ws(&ed->layout)->panes[i].view.cur.row == 11); /* still on "12" */
            layout_focus_pane(&ed->layout, i);
        }
    CHECK(editor_buf(ed) == b);
    type(ed, "u");                                       /* one step for the whole file */
    CHECK_STR(saved(b), TEN);
    keymap_handle(ed, CTRL_KEY('r'));
    command(ed, "w");
    CHECK_STR(read_file(tmp_path("code.c")), "1\ntwo\nmore\n3\n4\n5\n6\n7\n8\n9\n10\n12\n");
    finish(ed);
}

static void test_review_note_and_goto(void)
{
    SoapEditor *ed = reviewing();
    type(ed, "]c]cjjjj");                                 /* the line that goes, "11" */
    CHECK_STR(buffer_line(ed->ai->diff, ed->ai->diff->cur.row)->s, "-11");
    type(ed, "gf");                                      /* the live line, with a hunk above pending */
    CHECK(editor_buf(ed) == find(ed, "code.c") && editor_buf(ed)->cur.row == 10);
    command(ed, "ai diff");
    CHECK(editor_buf(ed) == ed->ai->diff);
    keymap_handle(ed, KEY_ENTER);
    CHECK(editor_buf(ed) == find(ed, "code.c") && editor_buf(ed)->cur.row == 10);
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
    CHECK(ed->ai->overlay.n == 0);
    finish(ed);
}

/* Whatever changed the file since the AI read it, nothing of it is lost. */
static void test_review_conflicts(void)
{
    SoapEditor *ed = reviewing();
    Buffer *b = find(ed, "code.c");
    unsigned long edits = b->edits;
    buffer_snapshot(b);
    buffer_insert_text(b, (Pos){ 5, 0 }, "mine ", 5, NULL);
    CHECK(b->edits != edits);
    for (const char *k = "aA"; *k; k++) {
        type(ed, (char[]){ *k, 0 });
        CHECK(ed->msg_error && has(ed->msg, "code.c: it has changed since the AI read it"));
        CHECK(ed->ai->hunks == 2 && has(saved(b), "\nmine 6\n") && has(saved(b), "\n2\n"));
    }
    command(ed, "ai apply");
    CHECK(ed->msg_error && has(ed->msg, "1 file left out") && ed->ai->hunks == 2);
    buffer_undo(b);                                      /* as it was: the counter moved, the text did not */
    CHECK(b->edits != edits);
    type(ed, "a");
    CHECK(ed->ai->hunks == 1 && has(saved(b), "two\nmore"));
    buffer_undo(b);                                      /* undone: the rest no longer fits */
    type(ed, "a");
    CHECK(ed->msg_error && ed->ai->hunks == 1);
    finish(ed);

    ed = reviewing();                                    /* another program, the file is open */
    b = find(ed, "code.c");
    write_file(tmp_path("code.c"), TEN "13\n");
    type(ed, "a");
    CHECK(ed->msg_error && ed->ai->hunks == 2 && has(saved(b), "13"));
    finish(ed);

    ed = reviewing();                                    /* ...and one that is not */
    stage(ed, "other.c", "y", "why");
    write_file(tmp_path("other.c"), "x\ny\nz\n");
    command(ed, "ai apply");
    CHECK(ed->msg_error && has(ed->msg, "Accepted 2 hunks; 1 file left out") && has(ed->msg, "other.c"));
    CHECK(ed->layout.nparked == 0 && !find(ed, "other.c") && ed->ai->hunks == 1);
    unlink(tmp_path("other.c"));                         /* gone */
    type(ed, "a");
    CHECK(ed->msg_error && ed->layout.nparked == 0);
    CHECK(symlink(tmp_path("code.c"), tmp_path("other.c")) == 0); /* a link to another file */
    type(ed, "a");
    CHECK(ed->msg_error && has(ed->msg, "link"));
    unlink(tmp_path("other.c"));
    type(ed, "x");
    CHECK(ed->ai->overlay.n == 0);
    finish(ed);

    ed = reviewing();                                    /* closed, changed and opened again */
    stage(ed, "other.c", "y", "why");
    on_file(ed, "e!", "other.c");
    command(ed, "q!");
    write_file(tmp_path("other.c"), "x\nY\n");
    command(ed, "ai diff");
    type(ed, "G");
    type(ed, "a");
    CHECK(ed->msg_error && has(ed->msg, "other.c"));
    write_file(tmp_path("other.c"), "x\ny\n");
    type(ed, "a");
    CHECK(!ed->msg_error && ed->layout.nparked == 1);
    finish(ed);
}

static void test_review_new_and_odd_files(void)
{
    SoapEditor *ed = reviewing();
    unlink(tmp_path("new.c"));
    write_file(tmp_path("empty.c"), "");
    write_file(tmp_path("nonl.c"), "a\nb");
    write_file(tmp_path("crlf.c"), "a\r\nb\r\n");
    write_file(tmp_path("blank.c"), "a\n\n\n");
    command(ed, "ai apply");
    stage(ed, "new.c", "", "int n;\\n");
    command(ed, "ai diff");
    type(ed, "gf");
    CHECK(has(ed->msg, "new") && editor_buf(ed) == ed->ai->diff);
    stage(ed, "nonl.c", "b", "B");
    stage(ed, "crlf.c", "b\\r\\n", "B\\n");
    stage(ed, "blank.c", "a", "A");
    CHECK(has(text_of(ed->ai->diff), "-b␍\n+B"));           /* the line end can be seen */
    command(ed, "ai apply");
    CHECK(!ed->msg_error && has(ed->msg, "4 hunks in 4 files") && ed->layout.nparked == 4);
    CHECK(access(tmp_path("new.c"), F_OK) < 0);
    command(ed, "wa");
    CHECK_STR(read_file(tmp_path("new.c")), "int n;\n");
    CHECK_STR(read_file(tmp_path("nonl.c")), "a\nB\n");
    CHECK_STR(read_file(tmp_path("crlf.c")), "a\r\nB\n");
    CHECK_STR(read_file(tmp_path("blank.c")), "A\n\n\n");
    stage(ed, "new.c", "int n;\\n", "");                  /* all of it goes, and comes back */
    command(ed, "ai apply");
    CHECK_STR(saved(find(ed, "new.c")), "");
    buffer_undo(find(ed, "new.c"));
    CHECK_STR(saved(find(ed, "new.c")), "int n;\n");

    unlink(tmp_path("late.c"));
    stage(ed, "late.c", "", "mine");
    write_file(tmp_path("late.c"), "theirs\n");           /* somebody was first */
    command(ed, "ai apply");
    CHECK(ed->msg_error && has(ed->msg, "there is a file with that name now"));
    command(ed, "ai clear");
    CHECK(ed->msg_error && has(ed->msg, ":ai! clear") && ed->ai->hunks == 1);
    command(ed, "ai! clear");
    CHECK(!ed->msg_error && ed->ai->hunks == 0 && ed->ai->overlay.n == 0);
    finish(ed);
}

/* Random edits to an open file: every accept gives exactly base + hunk, and
 * undoing them all gives the file back. */
static void test_review_random(void)
{
    SoapEditor *ed = reviewing();
    Buffer *b = find(ed, "code.c");
    unsigned seed = 5;
    ai_review_discard(ed);
    for (int round = 0; round < 60; round++) {
        char before[500];
        snprintf(before, sizeof before, "%s", saved(b));
        AiStrBuf base = { 0 }, why = { 0 };
        ai_buffer_text(b, &base);
        AiStaged *s = ai_overlay_add(&ed->ai->overlay, "code.c", &base, 0, &why);
        CHECK(s != NULL);
        ai_strbuf_clear(&s->staged);
        for (size_t i = 0; i < base.len;) {
            const char *nl = memchr(base.s + i, '\n', base.len - i);
            size_t n = (size_t)(nl - base.s) + 1 - i;
            seed = seed * 1103515245u + 12345u;
            unsigned what = (seed >> 16) % 8;
            if (what != 0)
                ai_strbuf_add(&s->staged, base.s + i, n);
            if (what == 1 && base.len < 200)
                ai_strbuf_puts(&s->staged, "n\n\n");
            i += n;
        }
        ai_text_normalize(&s->staged);
        char want[500];
        snprintf(want, sizeof want, "%s", ai_strbuf_str(&s->staged));
        if (ai_overlay_settled(s))
            ai_overlay_drop(&ed->ai->overlay, s);
        ai_review_refresh(ed);
        size_t steps = 0;
        for (; ed->ai->hunks && steps < 50; steps++) {
            type(ed, steps % 2 ? "gg" : "G");
            type(ed, "a");
            CHECK(!ed->msg_error);
        }
        CHECK_STR(saved(b), want);
        while (round % 2 && steps--)
            buffer_undo(b);
        CHECK_STR(saved(b), round % 2 ? before : want);
        ai_strbuf_free(&base);
        ai_strbuf_free(&why);
    }
    finish(ed);
}

/* ---- files that are not open ----------------------------------------------------------------- */

/* An edit in other.c, which no window shows, was accepted. */
static SoapEditor *parked(void)
{
    SoapEditor *ed = reviewing();
    command(ed, "ai! clear");
    stage(ed, "other.c", "x", "X");
    type(ed, "a");
    CHECK(has(ed->msg, "Accepted into") && has(ed->msg, "not open") && ed->layout.nparked == 1);
    CHECK(find(ed, "other.c") && layout_is_parked(&ed->layout, find(ed, "other.c")));
    return ed;
}

static void test_parked_open(void)
{
    SoapEditor *ed = parked();
    Buffer *b = find(ed, "other.c");
    stage(ed, "other.c", "y", "Y");                      /* a second one: the same Buffer */
    type(ed, "a");
    CHECK(ed->layout.nparked == 1 && find(ed, "other.c") == b);
    on_file(ed, "e", "other.c");
    CHECK(editor_buf(ed) == b && ed->layout.nparked == 0 && b->refs == 1 && drawn(ed, "[+]"));
    CHECK_STR(text_of(b), "X\nY");
    command(ed, "q");
    CHECK(ed->msg_error && editor_buf(ed) == b);         /* it would be lost */
    type(ed, "u");
    CHECK_STR(text_of(b), "X\ny");
    type(ed, "u");
    CHECK_STR(text_of(b), "x\ny");
    finish(ed);
}

static void test_parked_write(void)
{
    SoapEditor *ed = parked();
    Buffer *b = find(ed, "other.c");
    command(ed, "wa");
    CHECK_STR(read_file(tmp_path("other.c")), "X\ny\n");
    CHECK(!b->dirty && layout_is_parked(&ed->layout, b));
    command(ed, "qa");
    CHECK(ed->quit);
    finish(ed);

    ed = parked();
    write_file(tmp_path("other.c"), "another program\n");
    editor_check_disk(ed);
    CHECK_STR(text_of(find(ed, "other.c")), "X\ny");     /* edits are not thrown away */
    command(ed, "wa");
    CHECK(ed->msg_error);
    CHECK_STR(read_file(tmp_path("other.c")), "another program\n");
    command(ed, "wa!");
    CHECK_STR(read_file(tmp_path("other.c")), "X\ny\n");
    write_file(tmp_path("other.c"), "newer than that\n");
    editor_check_disk(ed);                               /* clean: follows the disk */
    CHECK_STR(text_of(find(ed, "other.c")), "newer than that");
    finish(ed);
}

static void test_parked_quit(void)
{
    SoapEditor *ed = parked();
    command(ed, "qa");
    CHECK(!ed->quit && ed->msg_error && has(ed->msg, "other.c") && has(ed->msg, ":wa"));
    command(ed, "ai clear");
    CHECK(!ed->msg_error && ed->layout.nparked == 1);
    command(ed, "ws close");
    CHECK(ed->layout.nparked == 1 && ed->layout.nws == 1);
    while (layout_ws(&ed->layout)->npanes > 1)
        command(ed, "q");
    static const char *const tries[] = { "q", "q!", "wq" };
    for (size_t i = 0; i < 3; i++) {
        command(ed, tries[i]);
        CHECK(!ed->quit && ed->msg_error && has(ed->msg, "other.c"));
        CHECK(layout_ws(&ed->layout)->npanes == 1 && editor_buf(ed));
    }
    command(ed, "wiki");                                 /* q in a tool window, the only one */
    while (layout_ws(&ed->layout)->npanes > 1) {
        layout_focus_pane(&ed->layout, editor_buf(ed)->kind == BUF_WIKI);
        command(ed, "q!");
        if (editor_buf(ed)->kind == BUF_WIKI)
            break;
    }
    type(ed, "q");
    CHECK(!ed->quit && ed->layout.nparked == 1);
    command(ed, "qa!");
    CHECK(ed->quit);
    CHECK_STR(read_file(tmp_path("other.c")), "x\ny\n");
    finish(ed);
}

static void test_parked_rename_delete(void)
{
    SoapEditor *ed = parked();
    unlink(tmp_path("moved.c"));
    char to[300], line[700];
    snprintf(to, sizeof to, "%s", tmp_path("moved.c"));
    snprintf(line, sizeof line, "rename %s %s", tmp_path("other.c"), to);
    command(ed, line);
    CHECK(!ed->msg_error && find(ed, "moved.c") && !find(ed, "other.c"));
    command(ed, "wa");
    CHECK_STR(read_file(tmp_path("moved.c")), "X\ny\n");
    CHECK(access(tmp_path("other.c"), F_OK) < 0);
    on_file(ed, "delete", "moved.c");
    CHECK(has(ed->msg, "accepted edits are kept") && access(tmp_path("moved.c"), F_OK) < 0);
    command(ed, "wa");
    CHECK_STR(read_file(tmp_path("moved.c")), "X\ny\n");
    unlink(tmp_path("moved.c"));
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
    CHECK(ed->ai->mode == AI_STAGE);
    answer(1, CALL(0, "c1", "edit_file", "{\\\"path\\\":\\\"code.c\\\",\\\"old_str\\\":\\\"int b;\\\","
                                         "\\\"new_str\\\":\\\"long b;\\\"}")
              CALL(1, "c2", "edit_file", "{\\\"path\\\":\\\"code.c\\\",\\\"old_str\\\":\\\"int\\\","
                                         "\\\"new_str\\\":\\\"x\\\"}"));
    answer(2, CALL(0, "c3", "read_file", "{\\\"path\\\":\\\"code.c\\\"}"));
    answer(3, DELTA("Done."));
    ask(ed, "@code.c longer");
    CHECK(spin(ed) && !ed->ai->failed);
    CHECK(has(body(1), "STAGE mode") && has(body(1), "\"name\":\"edit_file\""));
    CHECK(has(body(2), "Staged in code.c, line 2") && has(body(2), "Error: old_str is in the file 2 times"));
    CHECK(has(body(3), "   1 | int a;\\n   2 | long b;\\n   3 | int c;"));
    CHECK(has(transcript(ed), "▸ edit_file code.c:2 (staged)\n") &&
          has(transcript(ed), "1 edit to review in 1 file: :ai diff shows them"));
    check_in_step(ed);
    CHECK_STR(text_of(ed->ai->plan), "");
    CHECK_STR(read_file(tmp_path("code.c")), "int a;\nint b;\nint c;\n");
    CHECK(drawn(ed, "1hunk]"));
    command(ed, "ai apply");
    CHECK(!ed->msg_error && ed->ai->hunks == 0);
    CHECK_STR(saved(find(ed, "code.c")), "int a;\nlong b;\nint c;\n");
    answer(4, DELTA("ok"));
    ask(ed, "thanks");
    CHECK(spin(ed) && !has(transcript(ed) + strlen(transcript(ed)) - 40, "to review"));
    finish(ed);
}

/* A project that is in no git repository works the same. */
static void test_review_without_git(void)
{
    char dir[] = "/tmp/soap-nogit-XXXXXX", file[100];
    CHECK(mkdtemp(dir) != NULL);
    snprintf(file, sizeof file, "%s/a.c", dir);
    write_file(file, "one\ntwo\n");
    conf("");
    SoapEditor *ed = editor_in(dir);
    ed->screen_cols = 140;
    command(ed, "ai");
    CHECK(ed->ai != NULL);
    stage(ed, "a.c", "two", "2");
    command(ed, "ai diff");
    CHECK(drawn(ed, "+2"));
    type(ed, "a");
    CHECK(!ed->msg_error && ed->layout.nparked == 1);
    command(ed, "wa");
    CHECK_STR(read_file(file), "one\n2\n");
    finish(ed);
    unlink(file);
    CHECK(rmdir(dir) == 0);
}

void run_ai_review_tests(void)
{
    RUN(test_review_keys);
    RUN(test_review_file_and_undo);
    RUN(test_review_note_and_goto);
    RUN(test_review_conflicts);
    RUN(test_review_new_and_odd_files);
    RUN(test_review_random);
    RUN(test_parked_open);
    RUN(test_parked_write);
    RUN(test_parked_quit);
    RUN(test_parked_rename_delete);
    RUN(test_review_keys_elsewhere);
    RUN(test_stage_turn);
    RUN(test_review_without_git);
}
