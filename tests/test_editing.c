/* test_editing.c — tests for operators, text objects, r/R, J/P, the newer
 * motions, prompt history, the jump list, :grep, :wa, sidebar file ops,
 * bracketed paste and the clipboard. Run by `make test` via test_main.c. */
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "actions.h"
#include "clipboard.h"
#include "commands.h"
#include "editor.h"
#include "keyconf.h"
#include "keymap.h"
#include "motion.h"
#include "term.h"
#include "test.h"

/* An editor on a fresh file holding `text`. */
static SoapEditor *ed_with(const char *name, const char *text)
{
    write_file(tmp_path(name), text);
    return editor_in(tmp_path(name));
}

static void esc(SoapEditor *ed) { keymap_handle(ed, KEY_ESC); }

static void done(SoapEditor *ed)
{
    command(ed, "qa!");
    editor_free(ed);
}

static void test_replace_keys(void)
{
    SoapEditor *ed = ed_with("r.txt", "abcdef\nxy");
    Buffer *b = editor_buf(ed);
    type(ed, "rZ");
    CHECK_STR(b->lines[0].s, "Zbcdef");
    type(ed, "l3r-");                                   /* 3r- : three characters */
    CHECK_STR(b->lines[0].s, "Z---ef");
    CHECK(b->cur.col == 3);
    type(ed, "9rq");                                    /* too few left: nothing */
    CHECK_STR(b->lines[0].s, "Z---ef");
    type(ed, "r");
    esc(ed);                                            /* Esc cancels r */
    CHECK(ed->await == NULL && ed->mode == MODE_NORMAL);
    type(ed, "u");
    CHECK_STR(b->lines[0].s, "Zbcdef");

    type(ed, "0Rhey");                                  /* R overwrites */
    CHECK(ed->mode == MODE_INSERT && ed->replacing);
    keymap_handle(ed, KEY_BACKSPACE);                   /* steps back, keeps text */
    type(ed, "Y12345");                                 /* runs past the end: appends */
    esc(ed);
    CHECK(!ed->replacing);
    CHECK_STR(b->lines[0].s, "heY12345");
    type(ed, "u");
    CHECK_STR(b->lines[0].s, "Zbcdef");                 /* one undo step */
    done(ed);
}

static void test_everyday_edits(void)
{
    SoapEditor *ed = ed_with("e.txt", "one two three\n    four\nfive");
    Buffer *b = editor_buf(ed);
    type(ed, "wD");
    CHECK_STR(b->lines[0].s, "one ");
    CHECK_STR(ed->reg.text, "two three");
    type(ed, "u0wCTWO");
    esc(ed);
    CHECK_STR(b->lines[0].s, "one TWO");
    type(ed, "jccnew");                                 /* cc keeps the indent */
    esc(ed);
    CHECK_STR(b->lines[1].s, "    new");
    type(ed, "ggJ");                                    /* J: one space, indent gone */
    CHECK_STR(text_of(b), "one TWO new\nfive");
    CHECK(b->cur.col == 7);
    type(ed, "u");
    type(ed, "gg3J");
    CHECK_STR(text_of(b), "one TWO new five");
    type(ed, "u");

    type(ed, "Gyyggp");                                 /* p below, P above */
    CHECK_STR(text_of(b), "one TWO\nfive\n    new\nfive");
    type(ed, "ggP");
    CHECK_STR(text_of(b), "five\none TWO\nfive\n    new\nfive");
    CHECK(b->cur.row == 0);
    type(ed, "j0yiwP");                                 /* charwise P before cursor */
    CHECK_STR(b->lines[1].s, "oneone TWO");
    done(ed);
}

static void test_visual_change_put(void)
{
    SoapEditor *ed = ed_with("v.txt", "alpha beta\ngamma\ndelta");
    Buffer *b = editor_buf(ed);
    type(ed, "wvecBETA");                               /* v e c */
    esc(ed);
    CHECK_STR(b->lines[0].s, "alpha BETA");
    type(ed, "0yiwwviw");                               /* viw selects a word */
    CHECK(ed->mode == MODE_VISUAL && ed->vanchor.col == 6 && b->cur.col == 9);
    type(ed, "p");                                      /* p over it */
    CHECK_STR(b->lines[0].s, "alpha alpha");
    CHECK_STR(ed->reg.text, "alpha");                   /* register kept */
    type(ed, "jyyjVp");                                 /* line over a line */
    CHECK_STR(text_of(b), "alpha alpha\ngamma\ngamma");
    type(ed, "ggVjcnew");
    esc(ed);
    CHECK_STR(text_of(b), "new\ngamma");
    done(ed);
}

static void test_new_motions(void)
{
    Buffer *b = buf_from("  foo(bar[1], baz) + x;\nend");
    motion_first_nonblank(b);
    CHECK(b->cur.col == 2);
    motion_word_end(b);
    CHECK(b->cur.col == 4);                             /* foo */
    motion_word_end(b);
    CHECK(b->cur.col == 5);                             /* ( */
    b->cur.col = 0;
    CHECK(motion_match_pair(b) && b->cur.col == 17);    /* first bracket: ( -> ) */
    CHECK(motion_match_pair(b) && b->cur.col == 5);
    b->cur.col = 9;
    CHECK(motion_match_pair(b) && b->cur.col == 11);    /* [ -> ] */
    b->cur.col = 0;
    CHECK(motion_find_char(b, 'a', 1, 0, 0, 1) && b->cur.col == 7);
    CHECK(motion_find_char(b, 'a', 1, 0, 0, 1) && b->cur.col == 15);
    CHECK(motion_find_char(b, 'a', 0, 1, 0, 1) && b->cur.col == 8);  /* T a */
    CHECK(!motion_find_char(b, 'Q', 1, 0, 0, 1) && b->cur.col == 8);
    buffer_free(b);

    SoapEditor *ed = ed_with("m.txt", "a,b,c,d\nx");
    Buffer *eb = editor_buf(ed);
    type(ed, "f,");
    CHECK(eb->cur.col == 1);
    type(ed, ";;");
    CHECK(eb->cur.col == 5);
    type(ed, ",");
    CHECK(eb->cur.col == 3);
    type(ed, "0t,");                                    /* already before ',': stays */
    CHECK(eb->cur.col == 0);
    type(ed, ";");                                      /* ; after t moves on */
    CHECK(eb->cur.col == 2);
    type(ed, "$F,");
    CHECK(eb->cur.col == 5);
    type(ed, "02f,");
    CHECK(eb->cur.col == 3);
    done(ed);
}

static void test_operators(void)
{
    SoapEditor *ed = ed_with("o.txt", "one two three four\nfive six\nseven");
    Buffer *b = editor_buf(ed);
    type(ed, "dw");
    CHECK_STR(b->lines[0].s, "two three four");
    CHECK_STR(ed->reg.text, "one ");
    type(ed, "2dw");
    CHECK_STR(b->lines[0].s, "four");
    type(ed, "u");
    type(ed, "d2w");
    CHECK_STR(b->lines[0].s, "four");
    type(ed, "dw");                                     /* last word: not the newline */
    CHECK_STR(text_of(b), "\nfive six\nseven");
    type(ed, "uu");
    CHECK_STR(b->lines[0].s, "two three four");
    type(ed, "cwTWO");                                  /* cw = ce */
    esc(ed);
    CHECK_STR(b->lines[0].s, "TWO three four");
    type(ed, "wde");
    CHECK_STR(b->lines[0].s, "TWO  four");
    type(ed, "u0d$");
    CHECK_STR(b->lines[0].s, "");
    type(ed, "u0df ");                                  /* df<space>: inclusive */
    CHECK_STR(b->lines[0].s, "three four");
    type(ed, "dtf");
    CHECK_STR(b->lines[0].s, "four");
    type(ed, "dfQ");                                    /* no Q: nothing happens */
    CHECK_STR(b->lines[0].s, "four");
    CHECK(ed->op == OP_NONE);
    type(ed, "dj");                                     /* linewise */
    CHECK_STR(text_of(b), "seven");
    CHECK(ed->reg.linewise);
    type(ed, "u");
    type(ed, "yyjdd");                                  /* dd and yy still work */
    CHECK_STR(text_of(b), "four\nseven");
    type(ed, "dG");
    CHECK_STR(text_of(b), "four");
    type(ed, "ylP");
    CHECK_STR(text_of(b), "ffour");
    type(ed, "dx");                                     /* not a motion: cancels */
    CHECK(ed->op == OP_NONE && strcmp(text_of(b), "ffour") == 0);
    type(ed, "d");
    esc(ed);
    CHECK(ed->op == OP_NONE);
    done(ed);
}

static void test_text_objects(void)
{
    SoapEditor *ed = ed_with("t.txt", "call(\"hi there\", f(x, y)) + word\n"
                                      "if (a) {\n    b();\n    c();\n}");
    Buffer *b = editor_buf(ed);
    type(ed, "fhdi\"");
    CHECK_STR(b->lines[0].s, "call(\"\", f(x, y)) + word");
    type(ed, "u");
    type(ed, "fhda\"");
    CHECK_STR(b->lines[0].s, "call(, f(x, y)) + word");
    type(ed, "u0fxci(z");                               /* innermost brackets */
    esc(ed);
    CHECK_STR(b->lines[0].s, "call(\"hi there\", f(z)) + word");
    type(ed, "u0fxdib");                                /* b means ( too */
    CHECK_STR(b->lines[0].s, "call(\"hi there\", f()) + word");
    type(ed, "u0f(da(");
    CHECK_STR(b->lines[0].s, "call + word");
    type(ed, "u$diw");
    CHECK_STR(b->lines[0].s, "call(\"hi there\", f(x, y)) + ");
    type(ed, "u$daw");                                  /* aw: with leading blank */
    CHECK_STR(b->lines[0].s, "call(\"hi there\", f(x, y)) +");
    type(ed, "u0yiw");
    CHECK_STR(ed->reg.text, "call");
    type(ed, "3jdi{");                                  /* multi-line: lines go */
    CHECK_STR(text_of(b), "call(\"hi there\", f(x, y)) + word\nif (a) {\n}");
    CHECK(ed->reg.linewise);
    type(ed, "u0dix");                                  /* unknown object: nothing */
    CHECK(ed->op == OP_NONE && b->nlines == 5);
    done(ed);
}

static void test_prompt_history(void)
{
    SoapEditor *ed = ed_with("h.txt", "two\nthree\ntwenty");
    type(ed, "/two");
    keymap_handle(ed, KEY_ENTER);
    type(ed, "/three");
    keymap_handle(ed, KEY_ENTER);
    type(ed, "/");
    keymap_handle(ed, KEY_UP);
    CHECK_STR(ed->prompt, "three");
    keymap_handle(ed, KEY_UP);
    CHECK_STR(ed->prompt, "two");
    keymap_handle(ed, KEY_UP);                          /* oldest: stays */
    CHECK_STR(ed->prompt, "two");
    keymap_handle(ed, KEY_DOWN);
    CHECK_STR(ed->prompt, "three");
    keymap_handle(ed, KEY_DOWN);                        /* back to what was typed */
    CHECK_STR(ed->prompt, "");
    esc(ed);
    type(ed, "/tw");                                    /* typed text filters */
    keymap_handle(ed, KEY_UP);
    CHECK_STR(ed->prompt, "two");
    esc(ed);
    command(ed, "s/zzz/y/");                            /* ':' has its own list */
    type(ed, ":");
    keymap_handle(ed, KEY_UP);
    CHECK_STR(ed->prompt, "s/zzz/y/");
    esc(ed);
    done(ed);
}

static void test_jump_list(void)
{
    SoapEditor *ed = ed_with("j.txt", "a\nb\nc\nd\ne\nf");
    Buffer *b = editor_buf(ed);
    type(ed, "jG");
    CHECK(b->cur.row == 5);
    keymap_handle(ed, CTRL_KEY('o'));
    CHECK(b->cur.row == 1);
    keymap_handle(ed, CTRL_KEY('p'));
    CHECK(b->cur.row == 5);
    type(ed, "/c");
    keymap_handle(ed, KEY_ENTER);
    CHECK(b->cur.row == 2);
    keymap_handle(ed, CTRL_KEY('o'));
    CHECK(b->cur.row == 5);
    keymap_handle(ed, CTRL_KEY('o'));
    CHECK(b->cur.row == 1);
    keymap_handle(ed, CTRL_KEY('o'));                   /* oldest: stays */
    CHECK(b->cur.row == 1);
    type(ed, "jj");                                     /* small moves: no jump */
    keymap_handle(ed, CTRL_KEY('p'));
    CHECK(b->cur.row == 5);
    done(ed);
}

static void test_grep_and_files(void)
{
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", tmp_path("proj"));
    mkdir(dir, 0755);
    char sub[1100], git[1100], f1[1100], f2[1100], f3[1100];
    snprintf(sub, sizeof sub, "%s/src", dir);
    snprintf(git, sizeof git, "%s/.git", dir);
    mkdir(sub, 0755);
    mkdir(git, 0755);
    snprintf(f1, sizeof f1, "%s/src/a.c", dir);
    snprintf(f2, sizeof f2, "%s/notes.txt", dir);
    snprintf(f3, sizeof f3, "%s/.git/config", dir);
    write_file(f1, "int needle;\nint x;\n  needle();\n");
    write_file(f2, "no match\nhay needle hay\n");
    write_file(f3, "needle\n");
    SoapEditor *ed = editor_in(f2);
    Buffer *notes = editor_buf(ed);
    command(ed, "grep needle");
    Buffer *out = editor_buf(ed);
    CHECK(out && out->kind == BUF_OUTPUT);
    CHECK_STR(out->lines[1].s, "notes.txt:2:5: hay needle hay");
    CHECK_STR(out->lines[2].s, "src/a.c:1:5: int needle;");
    CHECK_STR(out->lines[3].s, "src/a.c:3:3:   needle();");
    CHECK(strstr(out->lines[4].s, "3 matches in 2 files") != NULL); /* .git skipped */
    out->cur.row = 3;
    keymap_handle(ed, KEY_ENTER);                       /* jumps into src/a.c */
    Buffer *a = editor_buf(ed);
    CHECK(a && strstr(a->path, "a.c") && a->cur.row == 2 && a->cur.col == 2);
    keymap_handle(ed, CTRL_KEY('o'));                   /* and back */
    CHECK(strstr(editor_buf(ed)->path, "notes.txt") && editor_buf(ed)->cur.row == 0);
    done(ed);

    ed = editor_in(f2);                                 /* :wa saves every changed file */
    notes = editor_buf(ed);
    char vs[1200];
    snprintf(vs, sizeof vs, "vs %s", f1);
    command(ed, vs);
    type(ed, "x");
    keymap_handle(ed, CTRL_KEY('h'));
    CHECK(editor_buf(ed) == notes);
    type(ed, "x");
    command(ed, "wa");
    CHECK(strstr(ed->msg, "2 files written") != NULL);
    CHECK_STR(read_file(f1), "nt needle;\nint x;\n  needle();\n");
    CHECK_STR(read_file(f2), "o match\nhay needle hay\n");
    done(ed);
}

static void test_sidebar_file_ops(void)
{
    char dir[1024], cwd[1024];
    snprintf(dir, sizeof dir, "%s", tmp_path("ops"));
    mkdir(dir, 0755);
    CHECK(getcwd(cwd, sizeof cwd) != NULL);
    CHECK(chdir(dir) == 0);                             /* paths relative to here */
    write_file("keep.txt", "k\n");
    SoapEditor *ed = editor_in(".");
    CHECK(ed->mode == MODE_TREE);
    command(ed, "create lib/new.c");
    struct stat st;
    CHECK(stat("lib/new.c", &st) == 0 && S_ISREG(st.st_mode));
    CHECK(strstr(tree_selected(&ed->tree)->path, "lib") != NULL);
    command(ed, "create docs/");
    CHECK(stat("docs", &st) == 0 && S_ISDIR(st.st_mode));
    CHECK(commands_execute(ed, "create keep.txt") < 0); /* never overwrites */

    command(ed, "e keep.txt");
    command(ed, "rename keep.txt kept.txt");
    CHECK(stat("kept.txt", &st) == 0 && stat("keep.txt", &st) < 0);
    CHECK(strstr(editor_buf(ed)->path, "kept.txt") != NULL); /* the window follows */
    CHECK(commands_execute(ed, "delete lib") < 0);      /* not empty */
    CHECK(strstr(ed->msg, "not empty") != NULL);
    command(ed, "delete lib/new.c");
    command(ed, "delete lib");
    CHECK(stat("lib", &st) < 0);

    keymap_handle(ed, CTRL_KEY('h'));                   /* sidebar keys fill the prompt */
    CHECK(ed->mode == MODE_TREE);
    tree_select_path(&ed->tree, tree_selected(&ed->tree)->path);
    for (size_t i = 0; i < ed->tree.nvisible; i++)
        if (strcmp(ed->tree.visible[i]->name, "kept.txt") == 0)
            ed->tree.sel = i;
    type(ed, "r");
    CHECK_STR(ed->prompt, "rename kept.txt kept.txt");
    esc(ed);
    type(ed, "d");
    CHECK_STR(ed->prompt, "delete kept.txt");
    esc(ed);
    type(ed, "a");
    CHECK_STR(ed->prompt, "create ");
    type(ed, "z.txt");
    keymap_handle(ed, KEY_ENTER);
    CHECK(stat("z.txt", &st) == 0 && ed->mode == MODE_TREE);
    done(ed);
    CHECK(chdir(cwd) == 0);
}

static void test_bracketed_paste(void)
{
    SoapEditor *ed = ed_with("p.txt", "x\n");
    Buffer *b = editor_buf(ed);
    type(ed, "i");
    act_paste_text(ed, "if (a) {\r\n    b;\r\n}", 19);   /* no auto-indent staircase */
    esc(ed);
    CHECK_STR(text_of(b), "if (a) {\n    b;\n}x");
    type(ed, "u");
    CHECK_STR(text_of(b), "x");
    act_paste_text(ed, "dd:q", 4);                      /* NORMAL: text, not commands */
    CHECK(ed->mode == MODE_NORMAL && !ed->quit);
    CHECK_STR(b->lines[0].s, "dd:qx");
    type(ed, ":");
    act_paste_text(ed, "wiki\nmore", 9);                /* prompt: the first line */
    CHECK_STR(ed->prompt, "wiki");
    esc(ed);
    done(ed);
}

static char g_clip[64];
static void fake_clip(SoapEditor *ed, const char *text, size_t len)
{
    (void)ed;
    snprintf(g_clip, sizeof g_clip, "%.*s", (int)len, text);
}

static void test_clipboard(void)
{
    size_t n;
    char *osc = clipboard_osc52("hi!", 3, &n);
    CHECK_STR(osc, "\x1b]52;c;aGkh\a");
    free(osc);
    osc = clipboard_osc52("hi", 2, &n);
    CHECK_STR(osc, "\x1b]52;c;aGk=\a");
    free(osc);

    SoapEditor *ed = ed_with("c.txt", "copy me\nline two");
    ed->clip_copy = fake_clip;
    g_clip[0] = '\0';
    type(ed, "x");                                      /* deletes stay inside soap */
    CHECK_STR(g_clip, "");
    type(ed, "yiw");
    CHECK_STR(g_clip, "opy");
    type(ed, "jyy");
    CHECK_STR(g_clip, "line two");
    type(ed, "vy");
    CHECK_STR(g_clip, "l");
    done(ed);
}

static void test_operator_keys_conf(void)
{
    KeyConf *kc = malloc(sizeof *kc);
    KeyConfError err;
    /* an older keys.conf that still binds dd / yy loads beside the d / y operators */
    CHECK(keyconf_load(keymap_schema(), "[normal]\ndelete_line = dd\nyank_line = yy\n", kc,
                       &err) == 0);
    /* ordinary actions still may not hide each other */
    CHECK(keyconf_load(keymap_schema(), "[normal]\nundo = g\n", kc, &err) < 0);
    free(kc);
}

void run_editing_tests(void)
{
    RUN(test_replace_keys);
    RUN(test_everyday_edits);
    RUN(test_visual_change_put);
    RUN(test_new_motions);
    RUN(test_operators);
    RUN(test_text_objects);
    RUN(test_prompt_history);
    RUN(test_jump_list);
    RUN(test_grep_and_files);
    RUN(test_sidebar_file_ops);
    RUN(test_bracketed_paste);
    RUN(test_clipboard);
    RUN(test_operator_keys_conf);
}
