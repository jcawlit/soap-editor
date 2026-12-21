/* test_features.c — search, :s on a selection, moving blocks, ".", the file
 * finder, change marks, window folders, word wrap, languages, alerts, paint. */
#define _XOPEN_SOURCE 700 /* realpath() is an XSI part of POSIX.1-2008 */
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "actions.h"
#include "commands.h"
#include "complete.h"
#include "editor.h"
#include "editor_alert.h"
#include "editor_changes.h"
#include "editor_find.h"
#include "editor_paths.h"
#include "editor_root.h"
#include "editor_term.h"
#include "fuzzy.h"
#include "keymap.h"
#include "linediff.h"
#include "render.h"
#include "runner.h"
#include "search.h"
#include "syntax.h"
#include "term.h"
#include "term_color.h"
#include "termpane.h"
#include "tree.h"
#include "test.h"
#include "wrap.h"

static SoapEditor *on(const char *text)
{
    write_file(tmp_path("feat.txt"), text);
    SoapEditor *ed = editor_in(tmp_path("feat.txt"));
    ed->screen_rows = 24;
    ed->screen_cols = 100;
    return ed;
}

/* Does s[0..n) contain `what`? */
static int holds(const char *s, size_t n, const char *what, size_t len)
{
    for (size_t i = 0; i + len <= n; i++)
        if (memcmp(s + i, what, len) == 0)
            return 1;
    return 0;
}

static const char *now(SoapEditor *ed) { return text_of(editor_buf(ed)); }

static void done(SoapEditor *ed)
{
    command(ed, "qa!");
    editor_free(ed);
}

/* ---- search --------------------------------------------------------------------------- */

static void test_smart_case(void)
{
    Buffer *b = buf_from("foo Foo\nFOO");
    unsigned char m[16];
    Pos at;
    CHECK(search_next(b, "foo", (Pos){ 0, 0 }, 1, &at) == SEARCH_FOUND && at.col == 4);
    CHECK(search_next(b, "Foo", (Pos){ 0, 4 }, 1, &at) == SEARCH_WRAPPED && at.col == 4);
    CHECK(search_mark_line(&b->lines[0], "foo", m) == 2 && m[0] && !m[3] && m[6]);
    CHECK(search_mark_line(&b->lines[0], "Foo", m) == 1 && !m[0] && m[4]);
    SubSpec s = { .pattern = "foo", .replacement = "x", .global = 1 };
    CHECK(search_replace(b, 0, 1, &s) == 1); /* :s stays exact */
    CHECK_STR(text_of(b), "x Foo\nFOO");
    buffer_free(b);
}

static void test_search_as_you_type(void)
{
    SoapEditor *ed = on("one\ntwo\nthree\ntwo");
    Buffer *b = editor_buf(ed);
    type(ed, "/tw");
    CHECK(b->cur.row == 1 && strcmp(editor_search_pattern(ed), "tw") == 0);
    keymap_handle(ed, KEY_BACKSPACE);
    type(ed, "h");
    CHECK(b->cur.row == 2);
    type(ed, "zzz");
    CHECK(b->cur.row == 0);                      /* no match: where it began */
    keymap_handle(ed, KEY_ESC);
    CHECK(b->cur.row == 0 && ed->mode == MODE_NORMAL && !editor_search_pattern(ed));
    type(ed, "/two");
    keymap_handle(ed, KEY_ENTER);
    CHECK(b->cur.row == 1 && editor_search_pattern(ed));
    type(ed, "n");
    CHECK(b->cur.row == 3);
    keymap_handle(ed, CTRL_KEY('o'));            /* the jump began before typing */
    CHECK(b->cur.row == 1);
    keymap_handle(ed, KEY_ESC);
    CHECK(!editor_search_pattern(ed));
    type(ed, "n");
    CHECK(editor_search_pattern(ed) != NULL);
    done(ed);
}

/* ---- :s on a selection, :42 ------------------------------------------------------------- */

static void test_substitute_selection(void)
{
    SoapEditor *ed = on("a a a\na a a\na a a\na a a");
    type(ed, "jVj:s/a/b/g");
    CHECK(ed->mode == MODE_COMMAND);
    Pos s, e;
    CHECK(editor_visual_bounds(ed, &s, &e) && s.row == 1 && e.row == 2); /* still shown */
    keymap_handle(ed, KEY_ENTER);
    CHECK_STR(now(ed), "a a a\nb b b\nb b b\na a a");
    CHECK(ed->mode == MODE_NORMAL && !editor_visual_bounds(ed, &s, &e));
    type(ed, "u");
    CHECK_STR(now(ed), "a a a\na a a\na a a\na a a");
    type(ed, "ggllvl:s/a/b/g");                  /* only the selected characters */
    keymap_handle(ed, KEY_ENTER);
    CHECK_STR(now(ed), "a b a\na a a\na a a\na a a");
    type(ed, "ggv:");
    keymap_handle(ed, KEY_ESC);                  /* cancelled: the next :s is normal */
    command(ed, "s/a/c/g");
    CHECK_STR(now(ed), "c b c\na a a\na a a\na a a");
    type(ed, "v:%s/a/d/");                       /* % still means the whole file */
    keymap_handle(ed, KEY_ENTER);
    CHECK_STR(now(ed), "c b c\nd a a\nd a a\nd a a");
    done(ed);
}

static void test_goto_line(void)
{
    SoapEditor *ed = on("1\n2\n  3\n4\n5");
    Buffer *b = editor_buf(ed);
    command(ed, "3");
    CHECK(b->cur.row == 2 && b->cur.col == 2);
    command(ed, "99");
    CHECK(b->cur.row == 4);
    command(ed, "0");
    CHECK(b->cur.row == 0);
    command(ed, "$");
    CHECK(b->cur.row == 4);
    keymap_handle(ed, CTRL_KEY('o'));
    CHECK(b->cur.row == 0);
    command(ed, "3x");
    CHECK(ed->msg_error);
    done(ed);
}

/* ---- moving blocks ------------------------------------------------------------------------ */

static void test_move_block(void)
{
    SoapEditor *ed = on("a\nb\nc\nd\ne");
    Buffer *b = editor_buf(ed);
    type(ed, "jVjJ");
    CHECK_STR(now(ed), "a\nd\nb\nc\ne");
    CHECK(ed->mode == MODE_VLINE && ed->vanchor.row == 2 && b->cur.row == 3);
    type(ed, "J");
    CHECK_STR(now(ed), "a\nd\ne\nb\nc");
    type(ed, "J");                               /* the end: stays */
    CHECK_STR(now(ed), "a\nd\ne\nb\nc");
    CHECK(ed->msg[0]);
    type(ed, "9K");
    CHECK_STR(now(ed), "b\nc\na\nd\ne");
    CHECK(ed->vanchor.row == 0 && b->cur.row == 1);
    type(ed, "K");
    CHECK_STR(now(ed), "b\nc\na\nd\ne");
    keymap_handle(ed, KEY_ESC);
    type(ed, "u");                               /* one u for the whole trip */
    CHECK_STR(now(ed), "a\nb\nc\nd\ne");
    keymap_handle(ed, CTRL_KEY('r'));
    CHECK_STR(now(ed), "b\nc\na\nd\ne");
    type(ed, "vJ");                              /* v moves whole lines too */
    CHECK_STR(now(ed), "b\na\nc\nd\ne");
    done(ed);
}

static void test_shift_block(void)
{
    SoapEditor *ed = on("if\n  x\n\ny");
    type(ed, "VjjL");
    CHECK_STR(now(ed), "    if\n      x\n\ny");
    type(ed, "HH");
    CHECK_STR(now(ed), "if\nx\n\ny");
    keymap_handle(ed, KEY_ESC);
    type(ed, "u");
    CHECK_STR(now(ed), "if\n  x\n\ny");
    done(ed);
    Buffer *b = buf_from("int a;\n/* x\ny */\nint b;"); /* colours follow the move */
    b->syntax = syntax_for_path("x.c");
    syntax_update(b, 3);
    CHECK(buffer_move_lines(b, 1, 1, 1) == 1 && buffer_move_lines(b, 0, 0, -1) == 0);
    syntax_update(b, 3);
    CHECK(b->lines[2].in_comment == 0 && b->lines[3].in_comment == 1);
    buffer_free(b);
}

/* ---- "." ------------------------------------------------------------------------------------ */

static void test_repeat(void)
{
    SoapEditor *ed = on("one two three four five six seven\nx\ny\nz");
    type(ed, ".");
    CHECK(strstr(ed->msg, "Nothing to repeat"));
    type(ed, "dw.");
    CHECK_STR(now(ed), "three four five six seven\nx\ny\nz");
    type(ed, "w.");                              /* moving does not change it */
    CHECK_STR(now(ed), "three five six seven\nx\ny\nz");
    type(ed, "u");
    type(ed, ".");                               /* nor does undo */
    CHECK_STR(now(ed), "three five six seven\nx\ny\nz");
    type(ed, "0ciwNEW");
    keymap_handle(ed, KEY_ESC);
    type(ed, "w.");
    CHECK_STR(now(ed), "NEW NEW six seven\nx\ny\nz");
    type(ed, "jdd.");
    CHECK_STR(now(ed), "NEW NEW six seven\nz");
    type(ed, "gg0x3.");                          /* 3. = three times */
    CHECK_STR(now(ed), "NEW six seven\nz");
    type(ed, "0rQl.");
    CHECK_STR(now(ed), "QQW six seven\nz");
    done(ed);
}

static void test_repeat_more(void)
{
    SoapEditor *ed = on("a\nb\nc\nd");
    type(ed, "A;");
    keymap_handle(ed, KEY_ESC);
    type(ed, "j.j.");
    CHECK_STR(now(ed), "a;\nb;\nc;\nd");
    type(ed, "ggo");
    act_paste_text(ed, "p q\nr", 5);             /* a paste is part of the change */
    keymap_handle(ed, KEY_ESC);
    type(ed, "G.");
    CHECK_STR(now(ed), "a;\np q\nr\nb;\nc;\nd\np q\nr");
    type(ed, "ggVL");                            /* a VISUAL change */
    keymap_handle(ed, KEY_ESC);
    type(ed, "j.");
    CHECK_STR(now(ed), "    a;\n    p q\nr\nb;\nc;\nd\np q\nr");
    command(ed, "s/p/P/");                       /* commands are not repeated */
    type(ed, "j.");
    CHECK_STR(now(ed), "    a;\n    P q\n    r\nb;\nc;\nd\np q\nr");
    done(ed);
}

/* ---- keys.conf written before these keys existed ------------------------------------------- */

static void test_new_keys_yield(void)
{
    KeyConf *kc = calloc(1, sizeof *kc);
    KeyConfError err;
    CHECK(keyconf_load(keymap_schema(), "[visual]\nword_next = w J\n[normal]\nundo = u ]\n", kc,
                       &err) == 0);
    int next = 0, moves = 0, change = 0;
    for (size_t i = 0; i < kc->nbinds[KM_VISUAL]; i++) {
        KeyAction fn = keymap_schema()->actions[kc->binds[KM_VISUAL][i].action].fn;
        next += fn == act_word_next && kc->binds[KM_VISUAL][i].keys[0] == 'J';
        moves += fn == act_block_down;
    }
    for (size_t i = 0; i < kc->nbinds[KM_NORMAL]; i++)
        change += keymap_schema()->actions[kc->binds[KM_NORMAL][i].action].fn == act_change_next;
    CHECK(next == 1 && moves == 0 && change == 0); /* "]" would block "]c" */
    free(kc);
}

/* ---- the file finder ------------------------------------------------------------------------- */

static void test_fuzzy(void)
{
    unsigned char hits[64];
    CHECK(fuzzy_score("edgit", "src/editor_git.c", hits) > 0);
    CHECK(!hits[0] && hits[4] && hits[5] && hits[11] && hits[12] && hits[13]);
    CHECK(fuzzy_score("gx", "src/editor_git.c", NULL) == -1);
    CHECK(fuzzy_score("", "a", NULL) >= 0);
    CHECK(fuzzy_score("ed git", "src/editor_git.c", NULL) > 0);
    CHECK(fuzzy_score("READ", "readme.md", NULL) == -1 && fuzzy_score("read", "README.md", NULL) > 0);
    CHECK(fuzzy_score("main", "src/main.c", NULL) > fuzzy_score("main", "main/other.c", NULL));
    CHECK(fuzzy_score("main", "src/main.c", NULL) > fuzzy_score("main", "src/mxaxixn.c", NULL));
    CHECK(fuzzy_score("srcmain", "src/main.c", NULL) > 0);
}

static void test_finder(void)
{
    mkdir(tmp_path("fproj"), 0755);
    mkdir(tmp_path("fproj/sub"), 0755);
    write_file(tmp_path("fproj/alpha.c"), "alpha");
    write_file(tmp_path("fproj/sub/beta.c"), "beta");
    write_file(tmp_path("fproj/sub/gamma.txt"), "gamma");
    SoapEditor *ed = editor_in(tmp_path("fproj"));
    ed->screen_rows = 24;
    ed->screen_cols = 100;
    command(ed, "find");
    CHECK(ed->mode == MODE_FIND && ed->find.files.n == 3 && ed->find.nhits == 3);
    type(ed, "bet");
    CHECK(ed->find.nhits == 1);
    ABuf ab = { 0 };
    editor_scroll(ed);
    render_frame(ed, &ab);
    ab_append(&ab, "", 1);
    CHECK(!ab.oom && strstr(ab.data, "Find a file") && strstr(ab.data, " FIND "));
    ed->mode = MODE_COMMAND;
    render_frame(ed, &ab);
    ab_append(&ab, "", 1);
    CHECK(strstr(ab.data, " COMMAND ") && !strstr(ab.data, "Find a file"));
    ed->mode = MODE_FIND;
    free(ab.data);
    keymap_handle(ed, KEY_ENTER);
    CHECK(ed->mode == MODE_NORMAL && ed->find.files.n == 0 && editor_buf(ed));
    CHECK_STR(now(ed), "beta");
    keymap_handle(ed, CTRL_KEY('f'));
    type(ed, "zzzz");
    keymap_handle(ed, KEY_ENTER);                /* nothing matches: stay */
    CHECK(ed->mode == MODE_FIND && ed->find.nhits == 0);
    keymap_handle(ed, KEY_ESC);
    CHECK(ed->mode == MODE_NORMAL && !ed->find.files.n);
    command(ed, "find .c");
    size_t first = ed->find.hits[0].file;
    keymap_handle(ed, KEY_DOWN);
    CHECK(ed->find.sel == 1 && ed->find.hits[1].file != first);
    keymap_handle(ed, KEY_DOWN);
    CHECK(ed->find.sel == 0);
    keymap_handle(ed, CTRL_KEY('v'));
    CHECK(layout_ws(&ed->layout)->npanes == 2);
    done(ed);
}

/* ---- change marks ------------------------------------------------------------------------------ */

static const char *marks_of(const char *old, const char *text)
{
    static char out[64];
    unsigned char m[64];
    Buffer *b = buf_from(text);
    CHECK(linediff(old, strlen(old), b, m) == 0);
    for (size_t i = 0; i < b->nlines; i++)
        out[i] = ".+~_^"[m[i]];
    out[b->nlines] = '\0';
    buffer_free(b);
    return out;
}

static void test_linediff(void)
{
    CHECK_STR(marks_of("a\nb\nc\n", "a\nb\nc"), "...");
    CHECK_STR(marks_of("a\nb\nc\n", "a\nX\nc"), ".~.");
    CHECK_STR(marks_of("a\nb\nc\n", "a\nX\nY\nc"), ".~+.");
    CHECK_STR(marks_of("a\nb\nc\n", "a\nc"), "_.");
    CHECK_STR(marks_of("a\nb\nc\n", "b\nc"), "^.");
    CHECK_STR(marks_of("a\nb\nc\n", "a\nb"), "._");
    CHECK_STR(marks_of("a\nb\nc\nd\ne\n", "a\nB\nc\nd\nnew\ne"), ".~..+.");
    CHECK_STR(marks_of("", "a\nb"), "~+");
}

/* Random texts: the unmarked lines must be a longest common subsequence. */
static void test_linediff_random(void)
{
    unsigned seed = 7;
    for (int round = 0; round < 400; round++) {
        char old[64] = "", text[64] = "";
        size_t n = 0, m = 0, same = 0, j = 0;
        for (int i = 0; i < 12; i++) {
            seed = seed * 1103515245u + 12345u;
            unsigned r = seed >> 16;
            if (r & 1)
                old[2 * n] = (char)('a' + (r >> 2) % 4), old[2 * n++ + 1] = '\n';
            if (r & 2)
                text[2 * m] = (char)('a' + (r >> 5) % 4), text[2 * m++ + 1] = '\n';
        }
        if (!n || !m)
            continue;
        text[2 * m - 1] = '\0';
        int lcs[16][16] = { { 0 } };
        for (size_t i = 1; i <= n; i++)
            for (size_t k = 1; k <= m; k++)
                lcs[i][k] = old[2 * i - 2] == text[2 * k - 2] ? lcs[i - 1][k - 1] + 1
                            : lcs[i - 1][k] > lcs[i][k - 1]   ? lcs[i - 1][k] : lcs[i][k - 1];
        const char *marks = marks_of(old, text);
        for (size_t k = 0; k < m; k++) {
            if (marks[k] == '+' || marks[k] == '~')
                continue;
            same++;
            while (j < n && old[2 * j] != text[2 * k])
                j++;
            j++;
        }
        CHECK((int)same == lcs[n][m] && j <= n);
    }
}

static void test_change_marks(void)
{
    SoapEditor *ed = on("a\nb\nc\nd\ne");
    Buffer *b = editor_buf(ed);
    type(ed, "]c");
    CHECK(strstr(ed->msg, "no committed version"));
    b->base = strdup("a\nb\nc\nd\ne\n");
    b->base_len = strlen(b->base);
    b->base_state = BASE_READY;
    type(ed, "jx");
    command(ed, "5");
    type(ed, "xgg]c");
    CHECK(b->cur.row == 1 && b->nmarks == 5 && b->marks[1] == LINE_CHANGED);
    type(ed, "]c");
    CHECK(b->cur.row == 4);
    type(ed, "]c");
    CHECK(b->cur.row == 4 && strstr(ed->msg, "No later change"));
    type(ed, "[c");
    CHECK(b->cur.row == 1);
    type(ed, "uu");
    editor_changes_update(b);
    CHECK(!memchr(b->marks, LINE_CHANGED, b->nmarks)); /* undone: no marks */
    done(ed);
}

/* ---- paths relative to the window ----------------------------------------------------------------- */

static void test_window_paths(void)
{
    char out[4096], dir[4096];
    SoapEditor *ed = editor_in(tmp_path("fproj"));
    command(ed, "e sub/beta.c");                 /* proj has no file open yet */
    CHECK(editor_buf(ed) == NULL || ed->msg_error || editor_buf(ed)->path);
    editor_free(ed);
    ed = editor_in(tmp_path("fproj/sub/beta.c"));
    CHECK(window_dir(ed, dir, sizeof dir) && strstr(dir, "/fproj/sub"));
    command(ed, "e gamma.txt");                  /* beside beta.c */
    CHECK_STR(now(ed), "gamma");
    command(ed, "e ../alpha.c");
    CHECK_STR(now(ed), "alpha");
    free(ed->cwd);
    ed->cwd = strdup(tmp_path("fproj"));
    command(ed, "e sub/beta.c");
    command(ed, "e sub/gamma.txt");              /* not in sub/: where soap started */
    CHECK_STR(now(ed), "gamma");
    command(ed, "create fresh.txt");             /* new files go beside it */
    CHECK(access(tmp_path("fproj/sub/fresh.txt"), F_OK) == 0);
    command(ed, "rename fresh.txt newer.txt");
    CHECK(access(tmp_path("fproj/sub/newer.txt"), F_OK) == 0);
    command(ed, "delete newer.txt");
    CHECK(access(tmp_path("fproj/sub/newer.txt"), F_OK) != 0);
    CHECK(path_resolve(ed, "/etc/x", PATH_EXISTING, out, sizeof out) == 0);
    CHECK_STR(out, "/etc/x");
    CHECK(path_resolve(ed, "~/x", PATH_NEW, out, sizeof out) == 0);
    CHECK(strncmp(out, getenv("HOME"), strlen(getenv("HOME"))) == 0);
    type(ed, ":e gam");
    keymap_handle(ed, KEY_TAB);
    CHECK_STR(ed->prompt, "e gamma.txt");
    keymap_handle(ed, KEY_ESC);
    type(ed, ":e alp");                          /* Tab falls back as well */
    keymap_handle(ed, KEY_TAB);
    CHECK_STR(ed->prompt, "e alpha.c");
    keymap_handle(ed, KEY_ESC);
    done(ed);
}

/* ---- wrapping ------------------------------------------------------------------------------------------ */

static void test_wrap(void)
{
    Buffer *b = buf_from("hello brave new world\n  - item one two three\nabcdefghijklmnop\n");
    const Line *l = &b->lines[0];
    CHECK(wrap_next(l, 0, 12) == 12 && wrap_next(l, 12, 12) == l->len);
    CHECK(wrap_next(l, 0, 11) == 12);            /* the blank hangs over the edge */
    CHECK(wrap_part_of(l, 11, 12) == 0 && wrap_part_of(l, 12, 12) == 12);
    CHECK(wrap_part_of(l, l->len, 12) == 12 && wrap_column(l, 12, 14, 12) == 2);
    l = &b->lines[1];
    size_t part = wrap_next(l, 0, 14);
    CHECK(part == 13 && wrap_indent(l, part, 14) == 4 && wrap_column(l, part, part, 14) == 4);
    l = &b->lines[2];
    CHECK(wrap_next(l, 0, 5) == 5 && wrap_next(l, 5, 5) == 10); /* no blank: cut */
    CHECK(wrap_next(l, 0, 0) == 1);              /* always moves on */
    WrapPos p = { 0, 0 };
    CHECK(wrap_move(b, &p, 3, 12) == 3 && p.row == 1 && p.start > 0);
    CHECK(wrap_move(b, &p, -3, 12) == 3 && p.row == 0 && p.start == 0);
    CHECK(wrap_move(b, &p, 999, 12) < 999 && p.row == b->nlines - 1);
    WrapPos top = wrap_scroll(b, (WrapPos){ 0, 0 }, (Pos){ 1, 0 }, 2, 12);
    CHECK(top.row == 0 && top.start == 12);      /* scrolls by rows, not lines */
    buffer_free(b);
}

static void test_wrap_on_screen(void)
{
    char text[900] = "";
    for (int i = 0; i < 80; i++)
        strcat(text, "word and "); /* 720 bytes */
    write_file(tmp_path("long.md"), text);
    SoapEditor *ed = editor_in(tmp_path("long.md"));
    ed->screen_rows = 12;
    ed->screen_cols = 80;
    type(ed, "$");
    ABuf ab = { 0 };
    editor_scroll(ed);
    render_frame(ed, &ab);
    const View *v = layout_view(&ed->layout);
    CHECK(!ab.oom && v->partoff > 0 && v->coloff == 0); /* inside one tall line */
    type(ed, "0");
    editor_scroll(ed);
    CHECK(v->partoff == 0);
    keymap_handle(ed, CTRL_KEY('d'));            /* half a page of rows */
    CHECK(editor_buf(ed)->cur.row == 0 && editor_buf(ed)->cur.col > 0);
    free(ab.data);
    done(ed);
}

/* ---- languages -------------------------------------------------------------------------------------------- */

static const char *toks(const SyntaxDef *d, const char *line, int in, int *state)
{
    static char out[200];
    unsigned char t[200];
    size_t len = strlen(line);
    int st = syntax_tokenize_line(d, line, len, in, t);
    for (size_t i = 0; i < len; i++)
        out[i] = "nkts#cphlC+-BIQ"[t[i]];
    out[len] = '\0';
    if (state)
        *state = st;
    return out;
}

static void test_languages(void)
{
    int st;
    const SyntaxDef *py = syntax_for_path("a.py"), *ts = syntax_for_path("a.tsx");
    CHECK_STR(toks(py, "def f(x): # hi", 0, &st), "kkknnnnnnncccc");
    CHECK_STR(toks(py, "@a.b", 0, NULL), "pppp");
    CHECK_STR(toks(py, "x = \"\"\"doc", 0, &st), "nnnnssssss");
    CHECK(st != 0);
    CHECK_STR(toks(py, "it's '''\"\"\" in", st, &st), "sssssssssssnkk");
    CHECK(st == 0);
    CHECK_STR(toks(py, "'''a''' 1", 0, &st), "sssssssn#");
    CHECK(st == 0);
    CHECK_STR(toks(ts, "let a: string = `x${", 0, &st), "kkknnnnttttttnnnssss");
    CHECK(st != 0);
    CHECK_STR(toks(ts, "\\`}` /* c", st, &st), "ssssncccc");
    CHECK(st == 1);
    CHECK_STR(toks(syntax_for_path("p.json"), "\"a\" : \"b\", 1, true", 0, NULL),
              "tttnnnsssnn#nnkkkk");
    CHECK(syntax_for_path("a.mjs") == syntax_named("javascript"));
}

static void test_markdown(void)
{
    int st;
    const SyntaxDef *md = syntax_named("markdown");
    CHECK_STR(toks(md, "a **b** *c* d_e_f", 0, NULL), "nnBBBBBnIIInnnnnn");
    CHECK_STR(toks(md, "2 * 3 * 4 ~~x~~", 0, NULL), "nnnnnnnnnnccccc");
    CHECK_STR(toks(md, "**a `b` c**", 0, NULL), "BBBBCCCBBBB");
    CHECK_STR(toks(md, "> *q*", 0, NULL), "QQIII");
    CHECK_STR(toks(md, "12. x", 0, &st), "kkknn");
    CHECK_STR(toks(md, "    - [x] y", st, &st), "nnnnkn+++nn"); /* nested list, no code */
    CHECK_STR(toks(md, "      more", st, &st), "nnnnnnnnnn");
    CHECK_STR(toks(md, "text", st, &st), "nnnn");
    CHECK_STR(toks(md, "    code x", st, &st), "CCCCCCCCCC");
    CHECK_STR(toks(md, "#tag", 0, NULL), "nnnn");
    CHECK_STR(toks(md, "---", 0, NULL), "ccc");
    CHECK_STR(toks(md, "| a | b |", 0, &st), "cBBBcBBBc");
    CHECK_STR(toks(md, "|---|---|", st, &st), "ccccccccc");
    CHECK_STR(toks(md, "| 1 | 2 |", st, &st), "cnnncnnnc");
    CHECK_STR(toks(md, "see https://x.y/z).", 0, NULL), "nnnnlllllllllllllnn");
    toks(md, "```python", 0, &st);
    CHECK_STR(toks(md, "x = '''", st, &st), "nnnnsss");
    CHECK_STR(toks(md, "def", st, &st), "sss");  /* the string goes on */
    CHECK_STR(toks(md, "''' if", st, &st), "sssnkk");
    CHECK_STR(toks(md, "~~~", st, &st), "nnn");  /* not how this block began */
    CHECK_STR(toks(md, "```", st, &st), "ccc");
    CHECK(st == 0);
    toks(md, "```nonsense", 0, &st);
    CHECK_STR(toks(md, "if x", st, &st), "CCCC");
    for (size_t i = 0; syntax_at(i); i++)        /* every language fits in in_comment */
        CHECK((i + 1) * 8 + 7 < 1024);
}

/* ---- alerts ---------------------------------------------------------------------------------------------------- */

static void feed(VTerm *vt, const char *s) { vterm_feed(vt, s, strlen(s)); }

static void test_vterm_sync_and_bell(void)
{
    VTerm vt;
    CHECK(vterm_init(&vt, 5, 20) == 0);
    feed(&vt, "\x1b[?2026h");
    CHECK(vt.sync);
    feed(&vt, "\x1b[?2026$p");
    CHECK(vt.reply_len && holds(vt.reply, vt.reply_len, "\x1b[?2026;1$y", 11));
    feed(&vt, "\x1b[?2026l\x1b]0;title\a");
    CHECK(!vt.sync && !vt.bell);                 /* that BEL only ends the title */
    feed(&vt, "\x1b]9;4;1;50\a");
    CHECK(!vt.bell);                             /* progress */
    feed(&vt, "\x1b]9;Done\a");
    CHECK(vt.bell);
    vt.bell = 0;
    feed(&vt, "\a");
    CHECK(vt.bell);
    vterm_free(&vt);
}

/* Black text, dark grey on black, default text on white: all readable. */
static void test_term_colours(void)
{
    const unsigned int bg = 0x1f1d1b;
    CHECK(term_rgb(VT_RGB | 0x123456) == 0x123456);
    CHECK(term_rgb(16) == 0x000000 && term_rgb(231) == 0xffffff && term_rgb(232) == 0x080808);
    CHECK(term_readable(0xd8cfc4, bg) == 0xd8cfc4);      /* readable: left alone */
    for (unsigned int c = 0; c < 256; c++)
        CHECK(term_contrast(term_readable(term_rgb(c), bg), bg) >= TERM_MIN_CONTRAST);
    CHECK(term_contrast(term_readable(0xd8cfc4, 0xffffff), 0xffffff) >= TERM_MIN_CONTRAST);
    CHECK(term_readable(0x000000, 0xffffff) == 0x000000);

    SoapEditor *ed = on("x");
    char *argv[] = { "/bin/cat", NULL };
    TermPane *tp = termpane_spawn(argv, "/", 3, 20);
    CHECK(tp != NULL);
    if (!tp) {
        done(ed);
        return;
    }
    feed(&tp->vt, "\x1b[30mdark\x1b[0m \x1b[47mlight\x1b[0m \x1b[7mrev");
    ABuf ab = { 0 };
    render_term_row(ed, &ab, tp, 0, 20);
    ab_append(&ab, "", 1);
    CHECK(strstr(ab.data, "38;5;") == NULL);              /* never the outer palette */
    char black[32];
    snprintf(black, sizeof black, "38;2;%u;%u;%u", 0x28, 0x28, 0x28);
    CHECK(strstr(ab.data, black) == NULL);                /* lifted off the background */
    CHECK(strstr(ab.data, "48;2;200;190;178") != NULL);   /* colour 7 behind "light" */
    char rev[32];
    snprintf(rev, sizeof rev, "48;2;%u;%u;%u", (ed->theme->term_fg >> 16) & 255,
             (ed->theme->term_fg >> 8) & 255, ed->theme->term_fg & 255);
    CHECK(strstr(ab.data, rev) != NULL);                 /* reverse: the text colour */
    free(ab.data);
    termpane_free(tp);
    done(ed);
}

/* ---- the folder each workspace works in ---------------------------------------------------- */

static int root_is(const SoapEditor *ed, const char *dir)
{
    char *want = realpath(dir, NULL);
    int ok = want && ed->tree.root.path && strcmp(ed->tree.root.path, want) == 0 &&
             strcmp(editor_root(ed), want) == 0;
    free(want);
    return ok;
}

/* :cd, :cd -, new workspaces inheriting, Tab back, C and - in the sidebar,
 * paths typed there, and a root that disappears. */
static void test_workspace_roots(void)
{
    char a[512], b[512], gone[512], cmd[600];
    mkdir(tmp_path("roots"), 0700);
    snprintf(a, sizeof a, "%s", tmp_path("roots/a"));
    snprintf(b, sizeof b, "%s", tmp_path("roots/b"));
    snprintf(gone, sizeof gone, "%s", tmp_path("roots/gone"));
    mkdir(a, 0700);
    mkdir(b, 0700);
    mkdir(tmp_path("roots/b/inner"), 0700);
    mkdir(gone, 0700);
    write_file(tmp_path("roots/a/fa.txt"), "in a\n");
    SoapEditor *ed = editor_in(tmp_path("roots"));
    CHECK(root_is(ed, tmp_path("roots")) && !layout_ws(&ed->layout)->root);

    snprintf(cmd, sizeof cmd, "cd %s", a);
    command(ed, cmd);
    CHECK(root_is(ed, a) && strstr(ed->msg, "Workspace 1 works in") != NULL);
    command(ed, "e fa.txt");                      /* typed paths start at the root */
    CHECK(editor_buf(ed) && strstr(editor_buf(ed)->path, "/roots/a/fa.txt") != NULL);
    command(ed, "ws new other");
    CHECK(ed->layout.nws == 2 && root_is(ed, a));  /* made from ws 1: works there too */
    command(ed, "cd -");
    CHECK(root_is(ed, tmp_path("roots")) && !layout_ws(&ed->layout)->root);
    command(ed, "ws 1");
    CHECK(root_is(ed, a));
    command(ed, "ws");
    CHECK(strstr(ed->msg, "/roots/a") != NULL);
    command(ed, "ws 2");
    CHECK(root_is(ed, tmp_path("roots")));

    editor_set_mode(ed, MODE_TREE);                /* C: the selected folder */
    CHECK(tree_select_path(&ed->tree, b) == 1);
    type(ed, "C");
    CHECK(root_is(ed, b));
    type(ed, "-");                                 /* -: one up, b selected */
    CHECK(root_is(ed, tmp_path("roots")) && tree_selected(&ed->tree) &&
          strcmp(tree_selected(&ed->tree)->name, "b") == 0);
    CHECK(!layout_ws(&ed->layout)->root);          /* the start folder needs no copy */
    command(ed, "cd");                             /* the sidebar has no folder of its own */
    CHECK(ed->msg_error && strstr(ed->msg, ":cd alone") != NULL);
    snprintf(cmd, sizeof cmd, "cd %s/nope", b);
    command(ed, cmd);
    CHECK(ed->msg_error && root_is(ed, tmp_path("roots")));

    snprintf(cmd, sizeof cmd, "cd %s", gone);     /* a root removed behind soap's back */
    command(ed, cmd);
    command(ed, "ws 1");
    rmdir(gone);
    command(ed, "ws 2");
    CHECK(ed->msg_error && root_is(ed, tmp_path("roots")) && !layout_ws(&ed->layout)->root);
    editor_free(ed);
}

/* :cd alone on a terminal follows its shell; :tabterm DIR works in DIR. */
static void test_workspace_root_from_terminal(void)
{
    char inner[512], dir[4096], cmd[600];
    mkdir(tmp_path("roots2"), 0700);
    mkdir(tmp_path("roots2/inner"), 0700);
    snprintf(inner, sizeof inner, "%s", tmp_path("roots2/inner"));
    SoapEditor *ed = editor_in(tmp_path("roots2"));
    CHECK(editor_term_open_in(ed, TERM_AUTO, inner) == 0);
    char *want = realpath(inner, NULL);
    for (int i = 0; i < 300 && !(window_dir(ed, dir, sizeof dir) && want && !strcmp(dir, want)); i++)
        poll(NULL, 0, 10);                         /* until the shell is in there */
    free(want);
    keymap_handle(ed, CTRL_KEY('\\'));
    command(ed, "cd");
    CHECK(root_is(ed, inner));
    command(ed, "cd -");
    snprintf(cmd, sizeof cmd, "tabterm %s", inner);
    command(ed, cmd);
    CHECK(ed->layout.nws == 2 && root_is(ed, inner) && layout_view(&ed->layout)->term);
    snprintf(cmd, sizeof cmd, "tabterm %s/nope", inner);
    keymap_handle(ed, CTRL_KEY('\\'));
    command(ed, cmd);
    CHECK(ed->msg_error && ed->layout.nws == 2);
    editor_free(ed);
}

static void test_alerts(void)
{
    SoapEditor *ed = on("x");
    char *argv[] = { "/bin/cat", NULL };
    TermPane *tp = termpane_spawn(argv, "/", 5, 20);
    CHECK(tp != NULL);
    if (!tp)
        return;
    layout_show_term(&ed->layout, tp);
    command(ed, "ws new");
    const Workspace *first = &ed->layout.ws[0];
    editor_alert_tick(ed, 1000);
    editor_alert_output(ed, tp, 1000);
    CHECK(editor_alert_of(first) == ALERT_NONE);
    tp->vt.bell = 1;
    editor_alert_output(ed, tp, 1100);
    CHECK(editor_alert_of(first) == ALERT_WANTS);
    ABuf ab = { 0 };
    editor_scroll(ed);
    render_frame(ed, &ab);
    ab_append(&ab, "", 1);
    CHECK(strstr(ab.data, " !] ") != NULL);
    free(ab.data);
    command(ed, "ws 1");
    CHECK(editor_alert_tick(ed, 1200) == 1 && editor_alert_of(first) == ALERT_NONE);
    editor_alert_output(ed, tp, 1300);           /* on screen: no alert */
    tp->vt.bell = 1;
    editor_alert_output(ed, tp, 1300);
    CHECK(editor_alert_of(first) == ALERT_NONE);
    done(ed);
}

/* ---- paint -------------------------------------------------------------------------------------------------------- */

static void test_paint(void)
{
    SoapEditor *ed = on("one\ntwo\nthree");
    Painter p = { 0 };
    ABuf f = { 0 };
    editor_scroll(ed);
    render_frame(ed, &f);
    const ABuf *out = paint_update(&p, &f, 24, 100);
    CHECK(out->len > f.len);                     /* the first time: everything */
    CHECK(paint_update(&p, &f, 24, 100)->len == 0);
    size_t full = f.len;
    type(ed, "x");
    editor_scroll(ed);
    render_frame(ed, &f);
    out = paint_update(&p, &f, 24, 100);
    CHECK(out->len > 0 && out->len < full / 2);
    CHECK(out->len && holds(out->data, out->len, "ne", 2) && !holds(out->data, out->len, "three", 5));
    CHECK(paint_update(&p, &f, 24, 90)->len > full / 2); /* another size: everything */
    ab_free(&f);
    paint_free(&p);
    done(ed);
}

void run_feature_tests(void)
{
    RUN(test_smart_case);
    RUN(test_search_as_you_type);
    RUN(test_substitute_selection);
    RUN(test_goto_line);
    RUN(test_move_block);
    RUN(test_shift_block);
    RUN(test_repeat);
    RUN(test_repeat_more);
    RUN(test_new_keys_yield);
    RUN(test_fuzzy);
    RUN(test_finder);
    RUN(test_linediff);
    RUN(test_linediff_random);
    RUN(test_change_marks);
    RUN(test_window_paths);
    RUN(test_wrap);
    RUN(test_wrap_on_screen);
    RUN(test_languages);
    RUN(test_markdown);
    RUN(test_vterm_sync_and_bell);
    RUN(test_term_colours);
    RUN(test_workspace_roots);
    RUN(test_workspace_root_from_terminal);
    RUN(test_alerts);
    RUN(test_paint);
}
