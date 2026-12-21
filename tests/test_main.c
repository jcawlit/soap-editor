/* test_main.c — soap's zero-dependency unit tests. Run with `make test`
 * (always under AddressSanitizer + UndefinedBehaviorSanitizer). */
#include <dirent.h>
#include <poll.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "actions.h"
#include "buffer.h"
#include "commands.h"
#include "complete.h"
#include "editor.h"
#include "keyconf.h"
#include "keymap.h"
#include "indent.h"
#include "lookup.h"
#include "layout.h"
#include "motion.h"
#include "render.h"
#include "runner.h"
#include "search.h"
#include "syntax.h"
#include "term.h"
#include "editor_term.h"
#include "termpane.h"
#include "vterm.h"
#include "tree.h"
#include "wiki.h"

#include "test.h"

/* ---- tiny test harness (CHECK, CHECK_STR, RUN: tests/test.h) ----------------------- */

int g_checks, g_failures;

/* ---- helpers --------------------------------------------------------------------- */

static char g_tmp[512];
static char g_home[600];  /* fake $HOME so tests never touch the real keys.conf */

static void make_tmpdir(void)
{
    const char *base = getenv("TMPDIR");
    snprintf(g_tmp, sizeof g_tmp, "%s/soap-test-XXXXXX", base && *base ? base : "/tmp");
    if (!mkdtemp(g_tmp)) {
        perror("mkdtemp");
        exit(1);
    }
}

void rm_rf(const char *path)
{
    struct stat st;
    if (lstat(path, &st) < 0)
        return;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        struct dirent *e;
        while (d && (e = readdir(d)) != NULL) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
                continue;
            char child[1024];
            snprintf(child, sizeof child, "%s/%s", path, e->d_name);
            rm_rf(child);
        }
        if (d)
            closedir(d);
        rmdir(path);
    } else {
        unlink(path);
    }
}

const char *tmp_path(const char *name)
{
    static char buf[4][1024];
    static int i;
    i = (i + 1) % 4;
    snprintf(buf[i], sizeof buf[i], "%s/%s", g_tmp, name);
    return buf[i];
}

void write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (!f) {
        perror(path);
        exit(1);
    }
    fputs(text, f);
    fclose(f);
}

char *read_file(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return NULL;
    static char buf[65536];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    buf[n] = '\0';
    fclose(f);
    return buf;
}

Buffer *buf_from(const char *text)
{
    Buffer *b = buffer_new();
    buffer_insert_text(b, (Pos){ 0, 0 }, text, strlen(text), NULL);
    b->cur = (Pos){ 0, 0 };
    b->dirty = 0;
    return b;
}

/* Whole buffer as one string, lines joined by '\n' (static storage). */
const char *text_of(const Buffer *b)
{
    static char out[32768];
    size_t len;
    char *s = buffer_get_range(b, (Pos){ 0, 0 }, (Pos){ b->nlines - 1, b->lines[b->nlines - 1].len }, &len);
    snprintf(out, sizeof out, "%s", s ? s : "");
    free(s);
    return out;
}

SoapEditor *editor_in(const char *dir)
{
    SoapEditor *ed = editor_new();
    if (!ed || keymap_init(ed) < 0 || editor_start(ed, dir) < 0) {
        fprintf(stderr, "cannot start editor in %s\n", dir);
        exit(1);
    }
    ed->screen_rows = 24;
    ed->screen_cols = 100;
    return ed;
}

/* Feed ordinary characters as keystrokes. */
void type(SoapEditor *ed, const char *keys)
{
    for (; *keys; keys++)
        keymap_handle(ed, (unsigned char)*keys);
}

void command(SoapEditor *ed, const char *line)
{
    keymap_handle(ed, ':');
    type(ed, line);
    keymap_handle(ed, KEY_ENTER);
}

/* ---- buffer ---------------------------------------------------------------------- */

static void test_buffer_insert_delete(void)
{
    Buffer *b = buf_from("hello world");
    CHECK(b->nlines == 1);
    buffer_insert_text(b, (Pos){ 0, 5 }, ",", 1, NULL);
    CHECK_STR(text_of(b), "hello, world");

    b->cur = (Pos){ 0, 6 };            /* split the line */
    buffer_newline(b);
    CHECK(b->nlines == 2);
    CHECK(b->cur.row == 1 && b->cur.col == 0);
    CHECK_STR(text_of(b), "hello,\n world");

    CHECK(buffer_backspace(b) == 1);   /* join it back */
    CHECK_STR(text_of(b), "hello, world");
    CHECK(b->cur.row == 0 && b->cur.col == 6);

    b->cur = (Pos){ 0, 12 };           /* delete at EOL joins only on request */
    buffer_insert_text(b, (Pos){ 0, 12 }, "\nnext", 5, NULL);
    CHECK(buffer_delete_char(b, 0) == 0);
    CHECK(buffer_delete_char(b, 1) == 1);
    CHECK_STR(text_of(b), "hello, worldnext");

    buffer_insert_text(b, (Pos){ 0, 0 }, "a\nb\nc\n", 6, NULL);
    CHECK(b->nlines == 4);
    buffer_delete_range(b, (Pos){ 0, 1 }, (Pos){ 2, 0 });
    CHECK_STR(text_of(b), "ac\nhello, worldnext");
    CHECK(b->dirty);

    b->cur = (Pos){ 0, 0 };            /* backspace at buffer start is a no-op */
    CHECK(buffer_backspace(b) == 0);
    buffer_free(b);
}

static void test_buffer_lines_and_ranges(void)
{
    Buffer *b = buf_from("one\ntwo\nthree\nfour");
    size_t len;
    char *s = buffer_get_range(b, (Pos){ 1, 1 }, (Pos){ 2, 2 }, &len);
    CHECK_STR(s, "wo\nth");
    CHECK(len == 5);
    free(s);
    s = buffer_get_range(b, (Pos){ 2, 2 }, (Pos){ 1, 1 }, &len); /* reversed */
    CHECK_STR(s, "wo\nth");
    free(s);

    buffer_delete_lines(b, 1, 2);
    CHECK_STR(text_of(b), "one\nfour");
    buffer_delete_lines(b, 0, 99);       /* deleting everything leaves one line */
    CHECK(b->nlines == 1 && b->lines[0].len == 0);
    CHECK(buffer_delete_lines(b, 5, 1) < 0);
    buffer_free(b);
}

static void test_buffer_utf8(void)
{
    Buffer *b = buf_from("aé\tb");      /* é is 2 bytes */
    const Line *l = buffer_line(b, 0);
    CHECK(buffer_next_col(l, 1) == 3);
    CHECK(buffer_prev_col(l, 3) == 1);
    CHECK(buffer_display_col(l, 3, 4) == 2);
    CHECK(buffer_display_col(l, 4, 4) == 4); /* tab expands to the next stop */
    b->cur = (Pos){ 0, 2 };                  /* mid-sequence → snapped back */
    buffer_clamp(b, 0);
    CHECK(b->cur.col == 1);
    b->cur = (Pos){ 0, 3 };
    CHECK(buffer_backspace(b) == 1);
    CHECK_STR(text_of(b), "a\tb");
    buffer_free(b);
}

static void test_buffer_save_reload(void)
{
    const char *p = tmp_path("roundtrip.txt");
    write_file(p, "alpha\nbeta\n\ngamma");   /* no trailing newline */
    Buffer *b = buffer_new();
    CHECK(buffer_load(b, p) == 0);
    CHECK(b->nlines == 4);
    CHECK(!b->dirty);
    CHECK_STR(b->lines[2].s, "");
    buffer_insert_text(b, (Pos){ 3, 5 }, "!", 1, NULL);
    CHECK(b->dirty);
    CHECK(buffer_save(b) == 19);
    CHECK(!b->dirty);
    CHECK_STR(read_file(p), "alpha\nbeta\n\ngamma!\n");

    Buffer *again = buffer_new();
    CHECK(buffer_load(again, p) == 0);
    CHECK_STR(text_of(again), "alpha\nbeta\n\ngamma!");
    buffer_free(again);
    buffer_free(b);

    Buffer *fresh = buffer_new();            /* missing file = new empty buffer */
    CHECK(buffer_load(fresh, tmp_path("does-not-exist.txt")) == 0);
    CHECK(fresh->nlines == 1 && !fresh->dirty);
    buffer_free(fresh);

    write_file(p, "");
    Buffer *empty = buffer_new();
    CHECK(buffer_load(empty, p) == 0 && empty->nlines == 1);
    buffer_free(empty);

    write_file(p, "x\ny\n");                 /* reload from its own path */
    Buffer *self = buffer_new();
    CHECK(buffer_load(self, p) == 0);
    CHECK(buffer_load(self, self->path) == 0 && self->nlines == 2);
    buffer_free(self);

    Buffer *dir = buffer_new();              /* a directory is an error */
    CHECK(buffer_load(dir, g_tmp) < 0);
    buffer_free(dir);
}

/* ---- undo / redo -------------------------------------------------------------------- */

static void test_undo_redo(void)
{
    Buffer *b = buf_from("base");
    CHECK(buffer_undo(b) < 0);
    CHECK(buffer_redo(b) < 0);

    buffer_snapshot(b);
    buffer_insert_text(b, (Pos){ 0, 4 }, " A", 2, NULL);
    buffer_snapshot(b);
    buffer_insert_text(b, (Pos){ 0, 6 }, " B", 2, NULL);
    CHECK_STR(text_of(b), "base A B");

    CHECK(buffer_undo(b) == 0);
    CHECK_STR(text_of(b), "base A");
    CHECK(buffer_undo(b) == 0);
    CHECK_STR(text_of(b), "base");
    CHECK(buffer_undo(b) < 0);
    CHECK(buffer_redo(b) == 0);
    CHECK_STR(text_of(b), "base A");
    CHECK(buffer_redo(b) == 0);
    CHECK_STR(text_of(b), "base A B");
    CHECK(buffer_redo(b) < 0);
    buffer_free(b);
}

static void test_undo_branching(void)
{
    Buffer *b = buf_from("x");
    buffer_snapshot(b);
    buffer_insert_text(b, (Pos){ 0, 1 }, "1", 1, NULL);
    buffer_snapshot(b);
    buffer_insert_text(b, (Pos){ 0, 2 }, "2", 1, NULL);
    buffer_undo(b);                       /* back to "x1" */
    buffer_snapshot(b);                   /* new branch drops the "x12" redo */
    buffer_insert_text(b, (Pos){ 0, 2 }, "C", 1, NULL);
    CHECK_STR(text_of(b), "x1C");
    CHECK(buffer_redo(b) < 0);
    buffer_undo(b);
    CHECK_STR(text_of(b), "x1");
    buffer_undo(b);
    CHECK_STR(text_of(b), "x");
    CHECK(buffer_redo(b) == 0);
    CHECK_STR(text_of(b), "x1");
    buffer_free(b);
}

static void test_undo_limit_and_multiline(void)
{
    Buffer *b = buf_from("");
    for (int i = 0; i < UNDO_LIMIT + 20; i++) {
        buffer_snapshot(b);
        buffer_insert_text(b, b->cur, "z\n", 2, &b->cur);
    }
    CHECK(b->undo.len == UNDO_LIMIT);
    int steps = 0;
    while (buffer_undo(b) == 0)
        steps++;
    CHECK(steps == UNDO_LIMIT);
    CHECK(b->nlines == 21);               /* the oldest 20 changes were dropped */
    buffer_free(b);
}

/* ---- motions ------------------------------------------------------------------------- */

static void test_motions(void)
{
    Buffer *b = buf_from("int main(void) {\n\n    return 0;\n}");
    motion_word_next(b);
    CHECK(b->cur.col == 4);               /* "main" */
    motion_word_next(b);
    CHECK(b->cur.col == 8);               /* "(" */
    motion_word_next(b);
    CHECK(b->cur.col == 9);               /* "void" */
    motion_word_next(b);
    motion_word_next(b);
    CHECK(b->cur.col == 15);              /* "{" */
    motion_word_next(b);
    CHECK(b->cur.row == 1 && b->cur.col == 0); /* empty line stops w */
    motion_word_next(b);
    CHECK(b->cur.row == 2 && b->cur.col == 4);
    motion_word_prev(b);
    CHECK(b->cur.row == 1);
    motion_word_prev(b);
    CHECK(b->cur.row == 0 && b->cur.col == 15);
    motion_word_prev(b);
    CHECK(b->cur.col == 13);              /* ")" */

    motion_line_end(b, 0);
    CHECK(b->cur.col == 15);
    motion_vertical(b, 2, 0);             /* $ sticks to line ends */
    CHECK(b->cur.row == 2 && b->cur.col == 12);
    motion_line_start(b);
    CHECK(b->cur.col == 0);
    motion_bottom(b);
    CHECK(b->cur.row == 3);
    motion_top(b);
    CHECK(b->cur.row == 0 && b->cur.col == 0);
    motion_left(b);
    CHECK(b->cur.col == 0);
    motion_vertical(b, -5, 0);
    CHECK(b->cur.row == 0);
    motion_vertical(b, 99, 0);
    CHECK(b->cur.row == 3);
    motion_right(b, 0);
    CHECK(b->cur.col == 0);               /* "}" is the only char */
    motion_right(b, 1);
    CHECK(b->cur.col == 1);               /* INSERT may sit past the end */
    buffer_free(b);
}

static void test_sticky_column(void)
{
    Buffer *b = buf_from("abcdef\nab\nabcdef");
    b->cur = (Pos){ 0, 4 };
    motion_vertical(b, 1, 0);
    CHECK(b->cur.row == 1 && b->cur.col == 1);  /* clamped on the short line */
    motion_vertical(b, 1, 0);
    CHECK(b->cur.col == 4);                     /* ...and restored after it */
    b->cur = (Pos){ 2, 2 };                     /* any non-vertical move resets it */
    motion_vertical(b, -2, 0);
    CHECK(b->cur.row == 0 && b->cur.col == 2);
    motion_line_end(b, 0);
    motion_vertical(b, 2, 0);
    CHECK(b->cur.col == 5);                     /* $ sticks to line ends */
    buffer_free(b);
}

/* ---- search & replace ------------------------------------------------------------------ */

static void test_search(void)
{
    Buffer *b = buf_from("foo bar\nbaz foo\nqux");
    Pos at;
    CHECK(search_next(b, "foo", (Pos){ 0, 0 }, 1, &at) == SEARCH_FOUND);
    CHECK(at.row == 1 && at.col == 4);
    CHECK(search_next(b, "foo", at, 1, &at) == SEARCH_WRAPPED);
    CHECK(at.row == 0 && at.col == 0);
    CHECK(search_next(b, "foo", (Pos){ 0, 0 }, 0, &at) == SEARCH_WRAPPED);
    CHECK(at.row == 1 && at.col == 4);
    CHECK(search_next(b, "foo", (Pos){ 1, 4 }, 0, &at) == SEARCH_FOUND);
    CHECK(at.row == 0 && at.col == 0);
    CHECK(search_next(b, "nope", (Pos){ 0, 0 }, 1, &at) == SEARCH_NOT_FOUND);
    CHECK(search_next(b, "", (Pos){ 0, 0 }, 1, &at) == SEARCH_NOT_FOUND);
    CHECK(search_next(b, "qux", (Pos){ 2, 0 }, 1, &at) == SEARCH_WRAPPED); /* only match */
    CHECK(at.row == 2 && at.col == 0);
    CHECK(search_next(b, "a", (Pos){ 0, 4 }, 1, &at) == SEARCH_FOUND);    /* same line */
    CHECK(at.row == 0 && at.col == 5);
    buffer_free(b);
}

static void test_sub_parse(void)
{
    SubSpec s;
    CHECK(search_parse_sub("/old/new/g", &s) == 0);
    CHECK_STR(s.pattern, "old");
    CHECK_STR(s.replacement, "new");
    CHECK(s.global == 1);
    CHECK(search_parse_sub("/old/new", &s) == 0 && !s.global);
    CHECK(search_parse_sub("/old/", &s) == 0 && s.replacement[0] == '\0');
    CHECK(search_parse_sub("/old", &s) == 0);
    CHECK(search_parse_sub("/a\\/b/c\\\\d/", &s) == 0);
    CHECK_STR(s.pattern, "a/b");
    CHECK_STR(s.replacement, "c\\d");
    CHECK(search_parse_sub("#x#y#g", &s) == 0 && s.global);
    CHECK(search_parse_sub("//new/", &s) < 0);      /* empty pattern */
    CHECK(search_parse_sub("", &s) < 0);
    CHECK(search_parse_sub("/a/b/q", &s) < 0);      /* unknown flag */
    CHECK(search_parse_sub("xaxbx", &s) < 0);       /* alnum delimiter */
}

static void test_replace(void)
{
    Buffer *b = buf_from("a a a\nb a\nnone");
    SubSpec s;
    search_parse_sub("/a/X/", &s);
    CHECK(search_replace(b, 0, 0, &s) == 1);        /* :s without g */
    CHECK_STR(text_of(b), "X a a\nb a\nnone");
    search_parse_sub("/a/YY/g", &s);
    CHECK(search_replace(b, 0, b->nlines - 1, &s) == 3); /* :%s with g */
    CHECK_STR(text_of(b), "X YY YY\nb YY\nnone");
    buffer_undo(b);                                  /* one snapshot per :s */
    CHECK_STR(text_of(b), "X a a\nb a\nnone");

    size_t undo_depth = b->undo.len;                 /* no match → no snapshot */
    search_parse_sub("/zzz/q/g", &s);
    CHECK(search_replace(b, 0, 2, &s) == 0);
    CHECK(b->undo.len == undo_depth);

    buffer_free(b);
    b = buf_from("aaa");                             /* non-overlapping matches */
    search_parse_sub("/aa/b/g", &s);
    CHECK(search_replace(b, 0, 0, &s) == 1);
    CHECK_STR(text_of(b), "ba");
    search_parse_sub("/b//g", &s);                   /* delete matches */
    CHECK(search_replace(b, 0, 9, &s) == 1);
    CHECK_STR(text_of(b), "a");
    buffer_free(b);
}

/* ---- tree --------------------------------------------------------------------------------- */

static void make_fixture(void)
{
    mkdir(tmp_path("src"), 0700);
    mkdir(tmp_path(".git"), 0700);
    write_file(tmp_path("src/main.c"), "int main(void)\n{\n    return 0;\n}\n");
    write_file(tmp_path("src/util.c"), "/* util */\n");
    write_file(tmp_path("README.md"), "# readme\n");
    write_file(tmp_path(".hidden"), "secret\n");
    write_file(tmp_path("notes.txt"), "one\ntwo\nthree\n");
}

static void test_tree(void)
{
    Tree t;
    CHECK(tree_open(&t, g_tmp) == 0);
    /* dirs first, then names; dotfiles hidden */
    CHECK(t.nvisible == 3 + 1);           /* src/, README.md, notes.txt, roundtrip.txt */
    CHECK_STR(t.visible[0]->name, "src");
    CHECK(t.visible[0]->is_dir);
    CHECK_STR(t.visible[1]->name, "README.md");

    CHECK(tree_toggle(&t) == 0);          /* expand src/ */
    CHECK(t.nvisible == 6);
    CHECK_STR(t.visible[1]->name, "main.c");
    CHECK(t.visible[1]->depth == 1);
    tree_move(&t, 1);
    CHECK(tree_toggle(&t) < 0);           /* files do not toggle */
    tree_move(&t, -10);
    CHECK(t.sel == 0);
    CHECK(tree_toggle(&t) == 0);          /* collapse */
    CHECK(t.nvisible == 4);

    CHECK(tree_toggle_hidden(&t) == 0);
    CHECK(t.nvisible == 6);               /* .git/ and .hidden appear */
    CHECK_STR(t.visible[0]->name, ".git");
    CHECK_STR(tree_selected(&t)->name, "src"); /* selection follows its node */
    tree_toggle_hidden(&t);
    CHECK(t.nvisible == 4);

    CHECK(tree_select_path(&t, tmp_path("notes.txt")) == 1);
    CHECK_STR(tree_selected(&t)->name, "notes.txt");
    CHECK(tree_select_path(&t, "/nowhere") == 0);
    tree_move(&t, 99);
    CHECK(t.sel == t.nvisible - 1);
    tree_free(&t);

    CHECK(tree_open(&t, tmp_path("missing-dir")) < 0);
}

/* ---- layout ---------------------------------------------------------------------------------- */

static void test_layout_lifecycle(void)
{
    Layout L;
    layout_init(&L);
    CHECK(layout_buf(&L) == NULL && layout_view(&L) == NULL);   /* one empty window */
    CHECK(layout_open(&L, tmp_path("notes.txt")) == 0);
    Buffer *notes = layout_buf(&L);
    notes->cur = (Pos){ 2, 1 };
    CHECK(layout_open(&L, tmp_path("README.md")) == 0);         /* replaces the view */
    CHECK(layout_ws(&L)->npanes == 1 && strstr(layout_buf(&L)->path, "README.md"));
    CHECK(layout_open(&L, tmp_path("notes.txt")) == 0);         /* the same buffer again */
    notes = layout_buf(&L);
    CHECK(notes->refs == 1 && notes->cur.row == 2);             /* as it was left */

    CHECK(layout_split(&L, SPLIT_RIGHT) == 0);                  /* a new, empty window */
    CHECK(layout_ws(&L)->npanes == 2 && layout_ws(&L)->active == 1 && !layout_view(&L));
    notes->cur = (Pos){ 3, 0 };
    layout_focus_pane(&L, 0);                                   /* per-view cursors */
    CHECK(notes->cur.row == 2);
    layout_focus_pane(&L, 1);
    CHECK(layout_show_buffer(&L, notes) == 0 && notes->refs == 2);  /* shares the buffer */
    for (int i = 2; i < LAYOUT_MAX_PANES; i++)
        CHECK(layout_split(&L, SPLIT_AUTO) == 0);
    CHECK(layout_split(&L, SPLIT_AUTO) < 0);                    /* at most 6 */
    for (int i = 2; i < LAYOUT_MAX_PANES; i++)
        CHECK(layout_close_view(&L, 0) == CLOSE_OK);            /* empty windows close */
    CHECK(layout_ws(&L)->npanes == 2 && layout_buf(&L) == notes);
    layout_cycle_pane(&L, 1);
    CHECK(layout_ws(&L)->active == 0);

    notes->dirty = 1;                                 /* shown twice: closing one is fine */
    CHECK(layout_close_view(&L, 0) == CLOSE_OK);
    CHECK(layout_ws(&L)->npanes == 1 && notes->refs == 1);
    CHECK(layout_close_view(&L, 0) == CLOSE_DIRTY);   /* the last view of a dirty buffer */
    notes->dirty = 0;

    CHECK(layout_tabnew(&L) == 0);
    CHECK(L.nws == 2 && L.active == 1 && layout_buf(&L) == NULL);
    layout_cycle_ws(&L, 1);
    CHECK(L.active == 0);
    layout_cycle_ws(&L, -1);
    CHECK(L.active == 1);

    CHECK(layout_close_view(&L, 0) == CLOSE_OK);      /* empty workspace closes */
    CHECK(L.nws == 1);
    CHECK(layout_close_view(&L, 0) == CLOSE_QUIT);    /* notes.txt, the last window */
    CHECK(L.nws == 0 && layout_view(&L) == NULL);
    layout_free(&L);
}

static void test_layout_new_file_and_limits(void)
{
    Layout L;
    layout_init(&L);
    CHECK(layout_open(&L, tmp_path("brand-new.c")) == 0);
    CHECK(layout_buf(&L)->nlines == 1);
    char *norm = layout_normalize_path(tmp_path("brand-new.c"));
    CHECK(norm && strcmp(layout_buf(&L)->path, norm) == 0);
    free(norm);
    CHECK(layout_open(&L, g_tmp) < 0);                /* directories are refused */
    CHECK(layout_buf(&L) && strstr(layout_buf(&L)->path, "brand-new.c"));
    for (int i = 1; i < LAYOUT_MAX_WORKSPACES; i++)
        CHECK(layout_tabnew(&L) == 0);
    CHECK(layout_tabnew(&L) < 0);
    layout_free(&L);
}

/* ---- editor commands --------------------------------------------------------------------------- */

static void test_commands_table(void)
{
    size_t n;
    const Command *t = commands_table(&n);
    CHECK(n >= 8);
    for (size_t i = 0; i < n; i++) {
        CHECK(t[i].fn && t[i].help && t[i].help[0]);
        for (size_t j = i + 1; j < n; j++)
            CHECK(strcmp(t[i].name, t[j].name) != 0);
    }
    CHECK(commands_find("wq") && commands_find("vs") && commands_find("hs") && commands_find("qa"));
    CHECK(commands_find("sp") == NULL && commands_find("vsplit") == NULL);
    CHECK(commands_find("nope") == NULL);

    SoapEditor *ed = editor_in(g_tmp);
    CHECK(commands_execute(ed, "frobnicate") < 0);
    CHECK(ed->msg_error && strstr(ed->msg, "frobnicate"));
    CHECK(commands_execute(ed, "%w") < 0);            /* range not allowed */
    CHECK(commands_execute(ed, "") == 0);
    CHECK(commands_execute(ed, "e") < 0);             /* missing path */
    CHECK(commands_execute(ed, "s/a/b/") < 0);        /* no file open */
    editor_free(ed);
}

static void test_command_edit_write_quit(void)
{
    SoapEditor *ed = editor_in(g_tmp);
    CHECK(ed->mode == MODE_TREE);
    char line[1100];
    snprintf(line, sizeof line, "e %s", tmp_path("notes.txt"));
    command(ed, line);
    CHECK(ed->mode == MODE_NORMAL);
    CHECK(editor_buf(ed) && editor_buf(ed)->nlines == 3);

    type(ed, "x");                                    /* make it dirty */
    command(ed, "q");
    CHECK(!ed->quit && ed->msg_error);                /* warned */
    CHECK(strstr(ed->msg, "No write"));
    command(ed, "w");
    CHECK(!ed->msg_error && !editor_buf(ed)->dirty);
    CHECK_STR(read_file(tmp_path("notes.txt")), "ne\ntwo\nthree\n");

    type(ed, "x");                                    /* dirty again: :e refuses */
    snprintf(line, sizeof line, "e %s", tmp_path("README.md"));
    command(ed, line);
    CHECK(ed->msg_error && strstr(ed->msg, "No write") && strstr(editor_buf(ed)->path, "notes"));
    snprintf(line, sizeof line, "e! %s", tmp_path("README.md"));
    command(ed, line);                                /* :e! drops the changes */
    CHECK(!ed->msg_error && strstr(editor_buf(ed)->path, "README.md"));
    CHECK_STR(read_file(tmp_path("notes.txt")), "ne\ntwo\nthree\n");
    snprintf(line, sizeof line, "hs %s", tmp_path("notes.txt"));
    command(ed, line);                                /* notes.txt in a window below */
    CHECK(layout_ws(&ed->layout)->npanes == 2 && tile_ncols(layout_ws(&ed->layout)) == 1);
    CHECK(strstr(editor_buf(ed)->path, "notes.txt"));
    command(ed, "tabnew");
    CHECK(ed->layout.nws == 2);
    command(ed, "q");                                 /* closes empty workspace */
    CHECK(ed->layout.nws == 1 && !ed->quit);
    type(ed, "x");
    command(ed, "qa");                                /* unsaved: refused */
    CHECK(!ed->quit && ed->msg_error && strstr(ed->msg, "notes.txt"));
    command(ed, "wq");                                /* notes.txt's window */
    CHECK(!ed->quit && layout_ws(&ed->layout)->npanes == 1);
    type(ed, "x");                                    /* README.md */
    command(ed, "qa!");                               /* quit all, discarding */
    CHECK(ed->quit);
    CHECK_STR(read_file(tmp_path("notes.txt")), "e\ntwo\nthree\n");
    editor_free(ed);

    write_file(tmp_path("notes.txt"), "one\ntwo\nthree\n");
}

static void test_command_substitute(void)
{
    SoapEditor *ed = editor_in(tmp_path("notes.txt"));
    CHECK(ed->mode == MODE_NORMAL && editor_buf(ed));
    CHECK_STR(tree_selected(&ed->tree)->name, "notes.txt"); /* parent dir in sidebar */
    command(ed, "%s/o/0/g");
    CHECK_STR(text_of(editor_buf(ed)), "0ne\ntw0\nthree");
    CHECK(strstr(ed->msg, "2 replacements"));
    type(ed, "j");
    command(ed, "s/t/T/");
    CHECK_STR(text_of(editor_buf(ed)), "0ne\nTw0\nthree");
    command(ed, "s/zzz/y/");
    CHECK(ed->msg_error && strstr(ed->msg, "Pattern not found"));
    command(ed, "s/T");                                /* no replacement: delete */
    CHECK(!ed->msg_error);
    CHECK_STR(text_of(editor_buf(ed)), "0ne\nw0\nthree");
    command(ed, "s");
    CHECK(ed->msg_error);
    type(ed, "u");
    CHECK_STR(text_of(editor_buf(ed)), "0ne\nTw0\nthree");
    type(ed, "u");
    CHECK_STR(text_of(editor_buf(ed)), "0ne\ntw0\nthree");
    command(ed, "q!");
    CHECK(ed->quit);
    editor_free(ed);
}

/* ---- keymap & keystroke behaviour ------------------------------------------------------------------- */

static KeyAction lookup(const SoapEditor *ed, Mode m, const char *keys)
{
    int k[SOAP_KEYSEQ_MAX] = { 0 };
    size_t n = 0;
    for (; keys[n] && n < SOAP_KEYSEQ_MAX; n++)
        k[n] = (unsigned char)keys[n];
    return keymap_lookup(ed, m, k, n);
}

static void test_keymap_tables(void)
{
    SoapEditor *ed = editor_in(g_tmp);
    CHECK(lookup(ed, MODE_NORMAL, "gg") == act_top);
    CHECK(lookup(ed, MODE_NORMAL, "gT") == act_ws_prev);
    CHECK(lookup(ed, MODE_NORMAL, "dd") == act_delete_line);
    CHECK(lookup(ed, MODE_NORMAL, "g") == NULL);       /* "g" alone is a prefix */
    CHECK(lookup(ed, MODE_VISUAL, "dd") == NULL);      /* "d" acts at once */
    CHECK(lookup(ed, MODE_VLINE, "d") == act_visual_delete);
    CHECK(lookup(ed, MODE_VISUAL, "j") == act_down);
    CHECK(lookup(ed, MODE_TREE, "j") == act_tree_down);
    CHECK(lookup(ed, MODE_INSERT, "j") == NULL);       /* typed as text */
    int ctrl_r[] = { CTRL_KEY('r') }, stab[] = { KEY_SHIFT_TAB }, esc[] = { KEY_ESC };
    CHECK(keymap_lookup(ed, MODE_NORMAL, ctrl_r, 1) == act_redo);
    CHECK(keymap_lookup(ed, MODE_TREE, stab, 1) == act_ws_prev);
    CHECK(keymap_lookup(ed, MODE_INSERT, esc, 1) == act_insert_escape);
    CHECK(keymap_lookup(ed, MODE_COMMAND, esc, 1) == act_prompt_cancel);

    const KeySchema *sc = keymap_schema();             /* table hygiene */
    for (size_t i = 0; i < sc->nactions; i++) {
        CHECK(sc->actions[i].fn && sc->actions[i].modes && sc->actions[i].help[0]);
        for (size_t j = i + 1; j < sc->nactions; j++)
            CHECK(strcmp(sc->actions[i].name, sc->actions[j].name) != 0);
    }
    editor_free(ed);
}

/* ---- keys.conf ------------------------------------------------------------------------ */

/* Action name bound to `keys` in `mode`, or NULL. */
static const char *bound_to(const KeyConf *kc, int mode, const char *keys)
{
    int k[KEYCONF_SEQ_MAX];
    if (keyconf_parse_key(keys, k) < 0)
        return "(bad key)";
    for (size_t i = 0; i < kc->nbinds[mode]; i++)
        if (memcmp(kc->binds[mode][i].keys, k, sizeof k) == 0)
            return keymap_schema()->actions[kc->binds[mode][i].action].name;
    return NULL;
}

static void test_key_names(void)
{
    static const char *const ok[] = {
        "j", "$", "0", "/", ":", "dd", "gT", "gg", "abc", "Tab", "S-Tab", "Enter", "Esc",
        "Space", "BS", "Del", "Up", "Down", "Left", "Right", "Home", "End", "PgUp", "PgDn",
        "C-h", "C-r", "C-d", "C-u", "C-b", "C-l",
    };
    for (size_t i = 0; i < sizeof ok / sizeof ok[0]; i++) {
        int k[KEYCONF_SEQ_MAX];
        char out[32];
        CHECK(keyconf_parse_key(ok[i], k) == 0);
        CHECK(keyconf_format_key(k, out, sizeof out) == 0);
        CHECK_STR(out, ok[i]);
    }
    int k[KEYCONF_SEQ_MAX];
    char out[32];
    CHECK(keyconf_parse_key("C-i", k) == 0 && k[0] == KEY_TAB);   /* aliases normalise */
    CHECK(keyconf_parse_key("C-H", k) == 0 && k[0] == CTRL_KEY('h'));
    keyconf_format_key(k, out, sizeof out);
    CHECK_STR(out, "C-h");
    CHECK(keyconf_parse_key("gT", k) == 0 && k[0] == 'g' && k[1] == 'T' && k[2] == 0);
    CHECK(keyconf_format_key(k, out, 2) < 0);                     /* too small */
    static const char *const bad[] = { "", "C-", "C-1", "C-ab", "S-x", "abcd", "\xc3\xa9", "Ctrl-x" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        CHECK(keyconf_parse_key(bad[i], k) < 0);
}

static void test_keyconf_defaults_roundtrip(void)
{
    static const KeyConfNote notes[] = { { "wq", "Save and close" }, { "keys", "Edit keys" } };
    KeyConf *a = malloc(sizeof *a), *b = malloc(sizeof *b);
    KeyConfError err;
    CHECK(keyconf_load(keymap_schema(), NULL, a, &err) == 0);
    char *text = keyconf_serialize(keymap_schema(), a, notes, 2);
    CHECK(text != NULL);
    CHECK(strstr(text, "[normal]") && strstr(text, "[visual]") && strstr(text, "[tree]"));
    CHECK(strstr(text, "workspace_next   = Tab gt         # Next workspace"));
    CHECK(strstr(text, "[commands]") && strstr(text, "#   :wq"));
    CHECK(keyconf_load(keymap_schema(), text, b, &err) == 0);     /* reads back identically */
    for (int m = 0; m < KM_COUNT; m++) {
        CHECK(a->nbinds[m] == b->nbinds[m]);
        for (size_t i = 0; i < a->nbinds[m] && i < b->nbinds[m]; i++) {
            CHECK(a->binds[m][i].action == b->binds[m][i].action);
            CHECK(memcmp(a->binds[m][i].keys, b->binds[m][i].keys, sizeof a->binds[m][i].keys) == 0);
        }
    }
    free(text);
    free(a);
    free(b);
}

static void test_keyconf_overrides(void)
{
    KeyConf *kc = malloc(sizeof *kc);
    KeyConfError err;
    const char *text = "# my keys\n[normal]   # comment\nleft = H   # moved\nsearch_next =\n"
                       "\n[tree]\r\ntree_open = Enter l\r\n";
    CHECK(keyconf_load(keymap_schema(), text, kc, &err) == 0);
    CHECK_STR(bound_to(kc, KM_NORMAL, "H"), "left");
    CHECK(bound_to(kc, KM_NORMAL, "h") == NULL);               /* replaced, not added */
    CHECK(bound_to(kc, KM_NORMAL, "Left") == NULL);
    CHECK(bound_to(kc, KM_NORMAL, "n") == NULL);               /* empty value unbinds */
    CHECK_STR(bound_to(kc, KM_NORMAL, "j"), "down");           /* untouched defaults stay */
    CHECK_STR(bound_to(kc, KM_VISUAL, "h"), "left");           /* other modes unaffected */
    CHECK_STR(bound_to(kc, KM_TREE, "l"), "tree_open");
    CHECK_STR(bound_to(kc, KM_TREE, "Enter"), "tree_open");
    free(kc);
}

static void test_keyconf_errors(void)
{
    static const struct {
        const char *text;
        int line;
        const char *msg;
    } cases[] = {
        { "[normal]\nfrobnicate = z\n", 2, "unknown action 'frobnicate' in [normal]" },
        { "[normal]\ntree_open = z\n", 2, "unknown action 'tree_open'" },
        { "[normal]\nleft = C-\n", 2, "bad key 'C-'" },
        { "[normal]\nleft = h abcd\n", 2, "bad key 'abcd'" },
        { "[normal]\n\nundo = x\n", 3, "x is bound to both" },
        { "[normal]\nbottom = g\n", 2, "g (bottom) blocks gg (top)" },
        { "[normal]\nleft = h\n\nleft = H\n", 4, "already set on line 2" },
        { "[normal]\nleft h\n", 2, "expected 'action = keys'" },
        { "left = h\n", 1, "outside a section" },
        { "[inserts]\n", 1, "unknown section [inserts]" },
        { "[normal\n", 1, "bad section header" },
        { "[commands]\nw = x\n", 2, "read-only" },
        { "[visual]\nyank = d\n", 2, "d is bound to both" },
    };
    KeyConf *kc = malloc(sizeof *kc);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        KeyConfError err;
        CHECK(keyconf_load(keymap_schema(), cases[i].text, kc, &err) < 0);
        CHECK(err.line == cases[i].line);
        if (!strstr(err.msg, cases[i].msg))
            fprintf(stderr, "    case %zu: \"%s\"\n", i, err.msg);
        CHECK(strstr(err.msg, cases[i].msg) != NULL);
    }
    free(kc);
}

static void test_keyconf_lockout(void)
{
    KeyConf *kc = malloc(sizeof *kc);
    KeyConfError err;
    CHECK(keyconf_load(keymap_schema(), "[normal]\n\ncommand =\n", kc, &err) < 0);
    CHECK(err.line == 3 && strstr(err.msg, "lockout protection: [normal] must keep command"));
    CHECK(keyconf_load(keymap_schema(), "[normal]\ncommand = Q\n", kc, &err) == 0);
    CHECK_STR(bound_to(kc, KM_NORMAL, "Q"), "command");     /* moving ':' is fine */
    CHECK(bound_to(kc, KM_NORMAL, ":") == NULL);
    CHECK(keyconf_load(keymap_schema(), "[tree]\ncommand =\nleave_tree =\n", kc, &err) == 0);
    CHECK(keyconf_load(keymap_schema(), "[tree]\ncommand =\nfocus_right =\nleave_tree =\n",
                       kc, &err) < 0);
    CHECK(err.line == 4 && strstr(err.msg, "[tree]"));
    CHECK(keyconf_load(keymap_schema(), "[visual]\ncancel =\nyank =\ndelete =\n", kc, &err) < 0);
    CHECK(strstr(err.msg, "cancel or yank or delete"));
    CHECK(keyconf_load(keymap_schema(), "[term]\nterm_leave =\n", kc, &err) < 0); /* lockout */
    CHECK(strstr(err.msg, "term_leave") && strstr(err.msg, "[term]"));
    CHECK(keyconf_load(keymap_schema(), "[term]\nterm_leave = jj\n", kc, &err) == 0);
    CHECK(keyconf_load(keymap_schema(), "[term]\nterm_leave = C-] C-_\n", kc, &err) == 0);
    free(kc);
}

static void test_keyconf_ctrl_punct(void)
{
    int k[KEYCONF_SEQ_MAX];
    char out[16];
    const char *names[] = { "C-\\", "C-]", "C-^", "C-_" };
    for (int i = 0; i < 4; i++) {
        CHECK(keyconf_parse_key(names[i], k) == 0 && k[0] == 28 + i && k[1] == 0);
        CHECK(keyconf_format_key(k, out, sizeof out) == 0);
        CHECK_STR(out, names[i]);
    }
    CHECK(keyconf_parse_key("C-[", k) < 0);                       /* that's Esc */
    CHECK(keyconf_parse_key("C-\\x", k) < 0);
    KeyConf *kc = calloc(1, sizeof *kc);
    KeyConfError err;
    CHECK(keyconf_load(keymap_schema(), NULL, kc, &err) == 0);
    char *text = keyconf_serialize(keymap_schema(), kc, NULL, 0);
    CHECK(text && strstr(text, "[term]") && strstr(text, "term_leave"));
    CHECK(strstr(text, "= C-\\ ") != NULL);
    free(text);
    free(kc);
}

static void test_keys_command(void)
{
    char conf[1100];
    snprintf(conf, sizeof conf, "%s/.config/soap/keys.conf", getenv("HOME"));
    SoapEditor *ed = editor_in(tmp_path("notes.txt"));
    command(ed, "keys");                               /* creates + opens the default file */
    CHECK(strstr(editor_buf(ed)->path, "/.config/soap/keys.conf") != NULL);
    CHECK(ed->mode == MODE_NORMAL && !ed->msg_error);
    const char *disk = read_file(conf);
    CHECK(disk && strstr(disk, "[normal]") && strstr(disk, "#   :keys"));

    command(ed, "%s/= h Left/= Q Left/");             /* edit + :w = hot reload */
    command(ed, "w");
    CHECK_STR(ed->msg, "Keybindings reloaded");
    CHECK(lookup(ed, MODE_NORMAL, "Q") == act_left);
    CHECK(lookup(ed, MODE_NORMAL, "h") == NULL);

    command(ed, "%s/= u /= x /");                     /* duplicate: rejected */
    command(ed, "w");
    CHECK(ed->msg_error && strstr(ed->msg, "keys.conf line") && strstr(ed->msg, "bound to both"));
    CHECK(lookup(ed, MODE_NORMAL, "u") == act_undo);  /* previous keymap still live */
    CHECK(lookup(ed, MODE_NORMAL, "Q") == act_left);
    command(ed, "wq");                                 /* broken config stays open */
    CHECK(!ed->quit && strstr(editor_buf(ed)->path, "keys.conf"));

    command(ed, "keys reset");                         /* file, buffer and keys reset */
    CHECK(strstr(ed->msg, "reset to defaults"));
    CHECK(lookup(ed, MODE_NORMAL, "h") == act_left && lookup(ed, MODE_NORMAL, "u") == act_undo);
    CHECK(!editor_buf(ed)->dirty && strstr(text_of(editor_buf(ed)), "= h Left"));
    CHECK(strstr(read_file(conf), "= h Left") != NULL);
    command(ed, "keys nonsense");
    CHECK(ed->msg_error && strstr(ed->msg, "Usage"));
    editor_free(ed);

    write_file(conf, "[normal]\nleft = H\n");         /* applied at startup */
    ed = editor_in(tmp_path("notes.txt"));
    CHECK(keymap_load_user_config(ed) == 0);
    CHECK(lookup(ed, MODE_NORMAL, "H") == act_left);
    editor_free(ed);

    write_file(conf, "[normal]\nleft = C-\n");        /* bad file: defaults + message */
    ed = editor_in(tmp_path("notes.txt"));
    CHECK(keymap_load_user_config(ed) < 0);
    CHECK(ed->msg_error && strstr(ed->msg, "line 2"));
    CHECK(lookup(ed, MODE_NORMAL, "h") == act_left);
    editor_free(ed);

    unlink(conf);                                      /* no file: nothing to do */
    ed = editor_in(tmp_path("notes.txt"));
    CHECK(keymap_load_user_config(ed) == 0 && !ed->msg_error);
    editor_free(ed);
}

static void test_keys_normal_editing(void)
{
    SoapEditor *ed = editor_in(tmp_path("notes.txt"));
    Buffer *b = editor_buf(ed);
    type(ed, "yyp");
    CHECK_STR(text_of(b), "one\none\ntwo\nthree");
    CHECK(b->cur.row == 1);
    type(ed, "ddGgp");
    CHECK_STR(text_of(b), "one\ntwo\nthree\none");
    type(ed, "u");
    CHECK_STR(text_of(b), "one\ntwo\nthree");
    keymap_handle(ed, CTRL_KEY('r'));
    CHECK_STR(text_of(b), "one\ntwo\nthree\none");
    type(ed, "ggx");
    CHECK_STR(ed->del.text, "o");
    type(ed, "gp");
    CHECK_STR(text_of(b), "noe\ntwo\nthree\none");

    type(ed, "ggiab");                               /* insert, one undo step */
    CHECK(ed->mode == MODE_INSERT);
    keymap_handle(ed, KEY_ESC);
    CHECK(ed->mode == MODE_NORMAL && b->cur.col == 1);
    CHECK_STR(b->lines[0].s, "abnoe");
    type(ed, "u");
    CHECK_STR(b->lines[0].s, "noe");

    type(ed, "$aZ");
    keymap_handle(ed, KEY_ESC);
    CHECK_STR(b->lines[0].s, "noeZ");
    type(ed, "o  x");                                /* o, then Enter keeps indent */
    keymap_handle(ed, KEY_ENTER);
    type(ed, "y");
    keymap_handle(ed, KEY_ESC);
    CHECK_STR(text_of(b), "noeZ\n  x\n  y\ntwo\nthree\none");
    type(ed, "Ow");
    keymap_handle(ed, KEY_ESC);
    CHECK_STR(b->lines[2].s, "  w");
    type(ed, "i");
    keymap_handle(ed, KEY_BACKSPACE);
    keymap_handle(ed, KEY_BACKSPACE);
    keymap_handle(ed, KEY_BACKSPACE);                /* joins with previous line */
    keymap_handle(ed, KEY_TAB);
    keymap_handle(ed, KEY_ESC);
    CHECK_STR(b->lines[1].s, "  x w");          /* Tab pads to the next stop */
    CHECK(b->dirty);
    command(ed, "q!");
    editor_free(ed);
}

static void test_keys_visual(void)
{
    SoapEditor *ed = editor_in(tmp_path("notes.txt"));
    Buffer *b = editor_buf(ed);
    type(ed, "lvly");                                /* single-line yank */
    CHECK(ed->mode == MODE_NORMAL);
    CHECK_STR(ed->reg.text, "ne");
    CHECK(!ed->reg.linewise && b->cur.col == 1);

    type(ed, "vjd");                                 /* multi-line delete */
    CHECK_STR(text_of(b), "oo\nthree");
    CHECK_STR(ed->del.text, "ne\ntw");
    CHECK_STR(ed->reg.text, "ne");                   /* the yank is still there */
    type(ed, "u");
    CHECK_STR(text_of(b), "one\ntwo\nthree");

    type(ed, "ggjVjy");                                /* line-wise yank */
    CHECK(ed->reg.linewise);
    CHECK_STR(ed->reg.text, "two\nthree");
    type(ed, "ggp");
    CHECK_STR(text_of(b), "one\ntwo\nthree\ntwo\nthree");
    type(ed, "GVkkx");                               /* line-wise delete, upward */
    CHECK_STR(text_of(b), "one\ntwo");
    CHECK(ed->mode == MODE_NORMAL);

    type(ed, "v");
    keymap_handle(ed, KEY_ESC);                      /* cancel leaves text alone */
    CHECK(ed->mode == MODE_NORMAL);
    CHECK_STR(text_of(b), "one\ntwo");

    type(ed, "gg$vjd");                              /* selection spanning a newline */
    CHECK_STR(text_of(b), "on");
    command(ed, "q!");
    editor_free(ed);
}

static void test_keys_search(void)
{
    SoapEditor *ed = editor_in(tmp_path("notes.txt"));
    Buffer *b = editor_buf(ed);
    type(ed, "/t");
    CHECK(ed->mode == MODE_SEARCH);
    keymap_handle(ed, KEY_ENTER);
    CHECK(ed->mode == MODE_NORMAL);
    CHECK(b->cur.row == 1 && b->cur.col == 0);
    type(ed, "n");
    CHECK(b->cur.row == 2 && b->cur.col == 0);
    type(ed, "n");
    CHECK(b->cur.row == 1 && strstr(ed->msg, "BOTTOM"));
    type(ed, "N");
    CHECK(b->cur.row == 2);
    type(ed, "/zzz");
    keymap_handle(ed, KEY_ENTER);
    CHECK(ed->msg_error && b->cur.row == 2);
    type(ed, "/q");
    keymap_handle(ed, KEY_BACKSPACE);
    keymap_handle(ed, KEY_BACKSPACE);               /* empty prompt: cancel */
    CHECK(ed->mode == MODE_NORMAL);
    command(ed, "q");
    editor_free(ed);
}

static void test_keys_tree_and_focus(void)
{
    SoapEditor *ed = editor_in(g_tmp);
    CHECK(ed->mode == MODE_TREE);
    keymap_handle(ed, KEY_ENTER);                    /* expand src/ */
    type(ed, "j");
    keymap_handle(ed, KEY_ENTER);                    /* open src/main.c */
    CHECK(ed->mode == MODE_NORMAL);
    CHECK(editor_buf(ed) && strstr(editor_buf(ed)->path, "main.c"));
    keymap_handle(ed, CTRL_KEY('h'));
    CHECK(ed->mode == MODE_TREE);
    type(ed, "jj");
    keymap_handle(ed, KEY_ENTER);                    /* README.md replaces main.c */
    CHECK(layout_ws(&ed->layout)->npanes == 1 && strstr(editor_buf(ed)->path, "README.md"));

    char vs[600];
    snprintf(vs, sizeof vs, "vs %s", tmp_path("src/main.c"));
    command(ed, vs);                                 /* main.c in a window to the right */
    CHECK(layout_ws(&ed->layout)->active == 1 && strstr(editor_buf(ed)->path, "main.c"));
    keymap_handle(ed, CTRL_KEY('h'));                /* right pane → left pane */
    CHECK(layout_ws(&ed->layout)->active == 0 && ed->mode == MODE_NORMAL);
    keymap_handle(ed, CTRL_KEY('l'));
    CHECK(layout_ws(&ed->layout)->active == 1);
    keymap_handle(ed, CTRL_KEY('b'));                /* hide sidebar */
    CHECK(!ed->sidebar_visible);
    keymap_handle(ed, CTRL_KEY('h'));
    keymap_handle(ed, CTRL_KEY('h'));
    CHECK(ed->mode == MODE_NORMAL);                  /* no sidebar to focus */
    keymap_handle(ed, CTRL_KEY('b'));
    keymap_handle(ed, CTRL_KEY('h'));
    CHECK(ed->mode == MODE_TREE);
    type(ed, ".");
    CHECK(ed->tree.show_hidden);

    command(ed, "tabnew");
    type(ed, "gT");
    CHECK(ed->layout.active == 0);
    type(ed, "gt");
    CHECK(ed->layout.active == 1);
    keymap_handle(ed, KEY_TAB);                      /* Tab / S-Tab: workspaces too */
    CHECK(ed->layout.active == 0);
    keymap_handle(ed, KEY_SHIFT_TAB);
    CHECK(ed->layout.active == 1);
    for (int i = 0; i < 6 && !ed->quit; i++)
        command(ed, "q");
    CHECK(ed->quit);
    editor_free(ed);
}

static void test_half_page_and_scroll(void)
{
    char big[4096];
    size_t n = 0;
    for (int i = 0; i < 100; i++)
        n += (size_t)snprintf(big + n, sizeof big - n, "line\n");
    write_file(tmp_path("big.txt"), big);
    SoapEditor *ed = editor_in(tmp_path("big.txt"));
    Buffer *b = editor_buf(ed);
    keymap_handle(ed, CTRL_KEY('d'));
    CHECK(b->cur.row == 10);                          /* 24 rows → 20 text rows */
    editor_scroll(ed);
    keymap_handle(ed, CTRL_KEY('u'));
    CHECK(b->cur.row == 0);
    type(ed, "G");
    editor_scroll(ed);
    CHECK(layout_view(&ed->layout)->rowoff == 100 - 20 + 0);
    type(ed, "gg");
    editor_scroll(ed);
    CHECK(layout_view(&ed->layout)->rowoff == 0);
    command(ed, "q");
    CHECK(ed->quit);
    editor_free(ed);
}

/* ---- slice A: syntax highlighting & C lookup ------------------------------------------- */

/* Token string for a line: one letter per byte (n k t s # c p). */
static const char *toks_of(const SyntaxDef *d, const char *line, int in, int *out_state)
{
    static char out[512];
    unsigned char t[512];
    size_t len = strlen(line);
    int st = syntax_tokenize_line(d, line, len, in, t);
    for (size_t i = 0; i < len; i++)
        out[i] = "nkts#cp"[t[i]];
    out[len] = '\0';
    if (out_state)
        *out_state = st;
    return out;
}

static void test_syntax_c(void)
{
    const SyntaxDef *c = syntax_for_path("/x/main.c");
    int st;
    CHECK(c && syntax_for_path("a.h") == c);
    CHECK(syntax_for_path("notes.txt") == NULL);
    CHECK(syntax_for_path("/p/Makefile") && syntax_for_path("run.sh"));
    CHECK_STR(toks_of(c, "int x = 42;", 0, &st), "tttnnnnn##n");
    CHECK(st == 0);
    CHECK_STR(toks_of(c, "return size_t;", 0, NULL), "kkkkkknttttttn");
    CHECK_STR(toks_of(c, "s = \"a\\\"b\";", 0, NULL), "nnnnssssssn");
    CHECK_STR(toks_of(c, "c='x'; 0x1F", 0, NULL), "nnsssnn####");
    CHECK_STR(toks_of(c, "a // hi", 0, NULL), "nnccccc");
    CHECK_STR(toks_of(c, "x2 = 3", 0, NULL), "nnnnn#");             /* digits in names */
    CHECK_STR(toks_of(c, "#include <stdio.h>", 0, NULL), "pppppppppppppppppp");
    CHECK_STR(toks_of(c, "#include \"x.h\"", 0, NULL), "pppppppppsssss");
    CHECK_STR(toks_of(c, "a /* b", 0, &st), "nncccc");            /* opens */
    CHECK(st == 1);
    CHECK_STR(toks_of(c, "still", 1, &st), "ccccc");
    CHECK(st == 1);
    CHECK_STR(toks_of(c, "end */ int", 1, &st), "ccccccnttt");
    CHECK(st == 0);
    CHECK_STR(toks_of(c, "/*/ x", 0, &st), "ccccc");              /* slash-star-slash stays open */
    CHECK(st == 1);
    CHECK_STR(toks_of(c, "# x", 1, NULL), "ccc");                 /* no preproc in comment */
    const SyntaxDef *sh = syntax_for_path("a.sh");
    CHECK_STR(toks_of(sh, "if x; then # c", 0, NULL), "kknnnnkkkknccc");
    CHECK_STR(toks_of(sh, "echo $#", 0, NULL), "nnnnnnn");        /* '#' mid-word */
    const SyntaxDef *mk = syntax_for_path("Makefile");
    CHECK_STR(toks_of(mk, ".PHONY: all", 0, NULL), "kkkkkknnnnn");
}

static void test_syntax_buffer_state(void)
{
    Buffer *b = buf_from("int a;\n/* start\nmiddle\nend */\nint b;");
    b->syntax = syntax_for_path("x.c");
    syntax_update(b, 99);
    CHECK(b->hl_valid == 5);
    CHECK(b->lines[1].in_comment == 0 && b->lines[2].in_comment == 1);
    CHECK(b->lines[3].in_comment == 1 && b->lines[4].in_comment == 0);
    buffer_set_line(b, 1, "// no block", 11);                  /* edit invalidates below */
    CHECK(b->hl_valid == 2);
    syntax_update(b, 4);
    CHECK(b->lines[2].in_comment == 0 && b->lines[4].in_comment == 0);
    buffer_snapshot(b);
    buffer_insert_text(b, (Pos){ 0, 0 }, "/*\n", 3, NULL);
    CHECK(b->hl_valid == 1);
    syntax_update(b, 2);
    CHECK(b->hl_valid == 3 && b->lines[1].in_comment == 1);
    buffer_undo(b);
    CHECK(b->hl_valid == 0);
    buffer_free(b);
}

static void test_man_strip(void)
{
    char s[] = "N\bNA\bAM\bME\bE  _\bp_\br_\bi\xc3\xa9\b\xc3\xa9 \x1b[1mbold\x1b[0m";
    size_t n = lookup_strip_overstrike(s, strlen(s));
    s[n] = '\0';
    CHECK_STR(s, "NAME  pri\xc3\xa9 bold");
    char empty[] = "\b\bx";
    CHECK(lookup_strip_overstrike(empty, 3) == 1 && empty[0] == 'x');
}

static void test_lookup_matchers(void)
{
    char name[64];
    size_t col;
    const Line l = { "  foo_bar(1)", 12, 0 };
    CHECK(lookup_word_at(&l, 4, name, sizeof name) && strcmp(name, "foo_bar") == 0);
    CHECK(!lookup_word_at(&l, 0, name, sizeof name));            /* on a space */
    const Line num = { "x = 123", 7, 0 };
    CHECK(!lookup_word_at(&num, 5, name, sizeof name));          /* numbers aren't names */

#define FN(line) lookup_func_name(line, strlen(line), name, sizeof name)
    CHECK(FN("int main(int argc, char **argv)") && !strcmp(name, "main"));
    CHECK(FN("static SoapEditor *editor_new(void) {") && !strcmp(name, "editor_new"));
    CHECK(!FN("int main(void);"));                                /* prototype */
    CHECK(!FN("    foo(1);"));                                    /* indented call */
    CHECK(!FN("x = foo(1)"));
    CHECK(!FN("FOO(bar)"));                                       /* no return type */
    CHECK(!FN("#define MAX(a, b) ((a) > (b))"));
    CHECK(!FN("if (x)"));
#undef FN
#define DEF(line, nm) lookup_def_col(line, strlen(line), nm, &col)
    CHECK(DEF("int run(void)", "run") && col == 4);
    CHECK(DEF("typedef struct Buffer {", "Buffer") && col == 15);
    CHECK(DEF("struct node", "node"));
    CHECK(!DEF("struct node *next;", "node"));                    /* a use, not a definition */
    CHECK(DEF("enum { A } Kind;", "Kind") == 0);
    CHECK(DEF("} Kind;", "Kind") && col == 2);
    CHECK(DEF("typedef int (*CmdFn)(void);", "CmdFn"));
    CHECK(DEF("#  define LIMIT 10", "LIMIT") && col == 10);
    CHECK(!DEF("#define LIMITS 10", "LIMIT"));
    CHECK(!DEF("x = run();", "run"));
#undef DEF
}

static void test_lookup_find_def(void)
{
    mkdir(tmp_path("defs"), 0700);
    mkdir(tmp_path("defs/sub"), 0700);
    write_file(tmp_path("defs/a.c"), "#include \"b.h\"\nint main(void)\n{\n    return helper(1);\n}\n");
    write_file(tmp_path("defs/sub/b.h"), "int helper(int x);\ntypedef struct {\n    int n;\n} Thing;\n#define SIZE 3\n");
    write_file(tmp_path("defs/sub/b.c"), "/* helper */\nint helper(int x)\n{\n    return x;\n}\n");
    char *path;
    size_t row, col;
    CHECK(lookup_find_def(tmp_path("defs"), tmp_path("defs/a.c"), "helper", &path, &row, &col) == 0);
    CHECK(strstr(path, "defs/sub/b.c") && row == 1 && col == 4);  /* not the prototype */
    free(path);
    CHECK(lookup_find_def(tmp_path("defs"), NULL, "Thing", &path, &row, &col) == 0);
    CHECK(strstr(path, "b.h") && row == 3);
    free(path);
    CHECK(lookup_find_def(tmp_path("defs"), NULL, "SIZE", &path, &row, &col) == 0 && row == 4);
    free(path);
    CHECK(lookup_find_def(tmp_path("defs"), tmp_path("defs/a.c"), "main", &path, &row, &col) == 0);
    CHECK(strstr(path, "a.c") && row == 1);
    free(path);
    CHECK(lookup_find_def(tmp_path("defs"), NULL, "nothere", &path, &row, &col) < 0);
}

static void test_funcs_and_tools(void)
{
    SoapEditor *ed = editor_in(tmp_path("defs/sub/b.c"));
    Buffer *src = editor_buf(ed);
    CHECK(src->syntax != NULL);                                   /* picked from ".c" */
    command(ed, "funcs");
    Buffer *f = editor_buf(ed);
    CHECK(f && f->kind == BUF_FUNCS && f->readonly);
    CHECK_STR(f->path, "*funcs:b.c*");
    CHECK(strstr(text_of(f), "     2  int helper(int x)") != NULL);
    CHECK(strstr(ed->msg, "1 function"));
    type(ed, "x");                                                /* read-only */
    CHECK(ed->msg_error && strstr(ed->msg, "read-only"));
    type(ed, "i");
    CHECK(ed->mode == MODE_NORMAL);
    command(ed, "w");
    CHECK(ed->msg_error && strstr(ed->msg, "not a file"));
    keymap_handle(ed, KEY_ENTER);                                 /* jump */
    CHECK(editor_buf(ed) == src && src->cur.row == 1);
    keymap_handle(ed, CTRL_KEY('l'));                             /* back to *funcs* */
    CHECK(editor_buf(ed) == f);
    type(ed, "q");
    CHECK(editor_buf(ed) == src && layout_ws(&ed->layout)->npanes == 1);
    type(ed, "q");                                                /* q never closes files */
    CHECK(!ed->quit && editor_buf(ed) == src);

    /* gd across files */
    char line[1100];
    snprintf(line, sizeof line, "e %s", tmp_path("defs/a.c"));
    command(ed, line);
    type(ed, "jjj");
    type(ed, "wwgd");                                             /* on "helper" */
    CHECK(strstr(editor_buf(ed)->path, "sub/b.c") && editor_buf(ed)->cur.row == 1);
    editor_free(ed);
}

static void test_man_lookup_live(void)
{
    char *text;
    size_t len;
    if (lookup_man("printf", 80, &text, &len) < 0) {
        printf("(man not available, skipped) ");
        return;
    }
    CHECK(strstr(text, "printf") != NULL && strchr(text, '\b') == NULL);
    free(text);
    CHECK(lookup_man("no_such_function_xyz", 80, &text, &len) < 0);

    write_file(tmp_path("defs/m.c"), "printf(\"x\");\n");
    SoapEditor *ed = editor_in(tmp_path("defs/m.c"));
    type(ed, "K");
    CHECK(editor_buf(ed)->kind == BUF_MAN);
    CHECK_STR(editor_buf(ed)->path, "*man:printf*");
    type(ed, "q");
    CHECK(editor_buf(ed)->kind == BUF_FILE);
    editor_free(ed);
}

/* ---- slice B: runner, diagnostics, :make / :run ------------------------------------------ */

int no_children(void)
{
    return waitpid(-1, NULL, WNOHANG) < 0 && errno == ECHILD;
}

static void test_split_args(void)
{
    char **v;
    size_t n;
    CHECK(runner_split_args("  gcc -o 'my prog' \"a b.c\" x\\ y  ", &v, &n) == 0);
    CHECK(n == 5 && v[5] == NULL);
    CHECK_STR(v[0], "gcc");
    CHECK_STR(v[2], "my prog");
    CHECK_STR(v[3], "a b.c");
    CHECK_STR(v[4], "x y");
    runner_free_args(v);
    CHECK(runner_split_args("echo \"say \\\"hi\\\"\" '$HOME;rm'", &v, &n) == 0);
    CHECK(n == 3);
    CHECK_STR(v[1], "say \"hi\"");
    CHECK_STR(v[2], "$HOME;rm");                                  /* no shell expansion */
    runner_free_args(v);
    CHECK(runner_split_args("", &v, &n) == 0 && n == 0 && v[0] == NULL);
    runner_free_args(v);
    CHECK(runner_split_args("echo 'open", &v, &n) < 0);
}

static void test_parse_diagnostic(void)
{
    Diagnostic d;
#define DIAG(s) parse_diagnostic_line(s, strlen(s), &d)
    CHECK(DIAG("src/main.c:12:5: error: expected ';' before '}' token"));
    CHECK(!strcmp(d.path, "src/main.c") && d.line == 12 && d.col == 5);
    CHECK(DIAG("main.c:7:1: warning: unused variable 'x' [-Wunused-variable]"));
    CHECK(d.line == 7 && d.col == 1);
    CHECK(DIAG("/abs/path/t.c:40: undefined reference to `foo'"));  /* ld: no column */
    CHECK(!strcmp(d.path, "/abs/path/t.c") && d.line == 40 && d.col == 0);
    CHECK(DIAG("  x.h:3:10: note: in expansion of macro"));       /* indented note */
    CHECK(!strcmp(d.path, "x.h") && d.col == 10);
    CHECK(!DIAG("make: *** [Makefile:37: build/test_soap] Error 1"));
    CHECK(!DIAG("In file included from src/a.c:3:"));
    CHECK(!DIAG("cc1: all warnings being treated as errors"));
    CHECK(!DIAG("   12 |     return 0"));
    CHECK(!DIAG("$ make"));
    CHECK(!DIAG("file.c:"));
    CHECK(!DIAG("file.c:0: zero"));
#undef DIAG
}

static void test_runner_capture(void)
{
    char *out;
    size_t len;
    int code;
    char sh[] = "sh", c[] = "-c";
    char script[] = "echo out; echo err 1>&2; printf \"$X\"; pwd; exit 3";
    char *argv[] = { sh, c, script, NULL };
    char envx[] = "X=from-env";
    char *env[] = { envx, NULL };
    CHECK(runner_capture(argv, g_tmp, env, NULL, NULL, &out, &len, &code) == 0);
    CHECK(code == 3 && strlen(out) == len);
    CHECK(strstr(out, "out\n") && strstr(out, "err\n") && strstr(out, "from-env"));
    CHECK(strstr(out, g_tmp) != NULL);                            /* ran in cwd */
    free(out);

    char nope[] = "soap-no-such-program";
    char *bad[] = { nope, NULL };
    CHECK(runner_capture(bad, NULL, NULL, NULL, NULL, &out, &len, &code) == 0);
    CHECK(code == 127 && strstr(out, "cannot run"));
    free(out);
    CHECK(no_children());
}

static int cancel_after_two(void *ctx)
{
    return ++*(int *)ctx >= 2;
}

static void test_runner_cancel(void)
{
    char *out;
    size_t len;
    int code, calls = 0;
    char sh[] = "sh", c[] = "-c", script[] = "echo started; sleep 5 & wait";
    char *argv[] = { sh, c, script, NULL };
    time_t t0 = time(NULL);
    CHECK(runner_capture(argv, NULL, NULL, cancel_after_two, &calls, &out, &len, &code) == 0);
    CHECK(time(NULL) - t0 < 3);                                   /* grandchild killed too */
    CHECK(code == 128 + SIGTERM);
    CHECK(strstr(out, "started") != NULL);
    free(out);
    CHECK(no_children());
}

static void test_run_command(void)
{
    mkdir(tmp_path("proj"), 0700);
    write_file(tmp_path("proj/b.c"), "int a;\nint b = ;\n");
    write_file(tmp_path("proj/Makefile"),
               "all:\n\t@echo 'b.c:2:9: error: expected expression'\n\t@exit 2\n");
    SoapEditor *ed = editor_in(tmp_path("proj/b.c"));
    Buffer *code = editor_buf(ed);
    command(ed, "run sh -c 'echo hello; echo oops >&2'");
    Workspace *w = layout_ws(&ed->layout);
    Buffer *out = editor_buf(ed);
    CHECK(w->npanes == 2 && w->active == 1);                      /* split opened */
    CHECK(out->kind == BUF_OUTPUT && out->readonly);
    CHECK_STR(out->path, "*output* [ok]");
    CHECK_STR(text_of(out), "$ sh -c echo hello; echo oops >&2\nhello\noops\n[ok]");

    command(ed, "make");                                          /* reuses the pane */
    CHECK(w->npanes == 2 && editor_buf(ed) == out);
    CHECK(layout_view(&ed->layout)->buf == out);
    CHECK_STR(out->path, "*output* [exit 2]");
    CHECK(ed->msg_error && strstr(ed->msg, "exit 2"));
    CHECK(strncmp(out->lines[out->cur.row].s, "b.c:2:9:", 8) == 0); /* first diagnostic */
    keymap_handle(ed, KEY_ENTER);
    CHECK(w->active == 0 && editor_buf(ed) == code);
    CHECK(code->cur.row == 1 && code->cur.col == 8);

    layout_focus_pane(&ed->layout, 1);
    type(ed, "gg");
    keymap_handle(ed, KEY_ENTER);                                 /* "$ make": not a location */
    CHECK(ed->msg_error && editor_buf(ed) == out);
    command(ed, "run");
    CHECK(ed->msg_error && strstr(ed->msg, "Usage"));
    command(ed, "run echo 'x");
    CHECK(ed->msg_error && strstr(ed->msg, "quote"));
    type(ed, "q");                                                /* closes *output* */
    CHECK(w->npanes == 1 && editor_buf(ed) == code);
    editor_free(ed);
    CHECK(no_children());
}

/* ---- slice C: VT emulator, PTY, terminal tabs ------------------------------------------------ */

/* Text of screen row r (blanks as spaces, trailing spaces trimmed). */
static const char *vt_row(const VTerm *vt, int r)
{
    static char out[1024];
    size_t o = 0;
    for (int c = 0; c < vt->cols && o + 4 < sizeof out; c++) {
        const VtCell *cell = vterm_cell(vt, r, c);
        size_t n = cell->ch[0] ? strnlen(cell->ch, 4) : 1;
        memcpy(out + o, cell->ch[0] ? cell->ch : " ", n);
        o += n;
    }
    while (o && out[o - 1] == ' ')
        o--;
    out[o] = '\0';
    return out;
}

static void vt_puts(VTerm *vt, const char *s) { vterm_feed(vt, s, strlen(s)); }

static void test_vterm_cursor_and_erase(void)
{
    VTerm vt;
    CHECK(vterm_init(&vt, 5, 10) == 0);
    vt_puts(&vt, "hello\r\nworld");
    CHECK_STR(vt_row(&vt, 0), "hello");
    CHECK_STR(vt_row(&vt, 1), "world");
    CHECK(vt.cy == 1 && vt.cx == 5);
    vt_puts(&vt, "\x1b[1;3HX");                                   /* CUP */
    CHECK_STR(vt_row(&vt, 0), "heXlo");
    vt_puts(&vt, "\x1b[2B\x1b[2CY\x1b[AZ\x1b[3DW");             /* down, right, up, left */
    CHECK(vt.cy == 1 && vt.cx == 5);
    CHECK_STR(vt_row(&vt, 2), "     Y");
    CHECK_STR(vt_row(&vt, 1), "worlW Z");
    vt_puts(&vt, "\x1b[99;99H");                                  /* clamped */
    CHECK(vt.cy == 4 && vt.cx == 9);
    vt_puts(&vt, "\x1b[1;4H\x1b[K");                              /* EL 0 */
    CHECK_STR(vt_row(&vt, 0), "heX");
    vt_puts(&vt, "\x1b[2;3H\x1b[1K");                             /* EL 1 */
    CHECK_STR(vt_row(&vt, 1), "   lW Z");
    vt_puts(&vt, "\x1b[2;1H\x1b[J");                              /* ED 0 */
    CHECK_STR(vt_row(&vt, 0), "heX");
    CHECK_STR(vt_row(&vt, 1), "");
    CHECK_STR(vt_row(&vt, 2), "");
    vt_puts(&vt, "\x1b[2J");
    CHECK_STR(vt_row(&vt, 0), "");
    vt_puts(&vt, "\x1b[Habcdef\x1b[1;2H\x1b[2P\x1b[1;2H\x1b[1@");  /* DCH, ICH */
    CHECK_STR(vt_row(&vt, 0), "a def");
    vt_puts(&vt, "\x1b[5;1Hq\x1b[6n");                            /* cursor report */
    CHECK(vt.reply_len == 6 && memcmp(vt.reply, "\x1b[5;2R", 6) == 0);
    vt_puts(&vt, "\x1b]0;my title\x07z");
    CHECK_STR(vt.title, "my title");
    CHECK_STR(vt_row(&vt, 4), "qz");
    vterm_free(&vt);
}

static void test_vterm_colors(void)
{
    VTerm vt;
    vterm_init(&vt, 3, 20);
    vt_puts(&vt, "a\x1b[1;31mb\x1b[0mc\x1b[38;5;208;48;5;17md\x1b[7;94me\x1b[39;49;27mf");
    vt_puts(&vt, "\x1b[38;2;255;0;0mg\x1b[m");
    const VtCell *c = vterm_cell(&vt, 0, 0);
    CHECK(c[0].attr == 0);
    CHECK((c[1].attr & VT_BOLD) && (c[1].attr & VT_FG) && c[1].fg == 1);
    CHECK(c[2].attr == 0);
    CHECK(c[3].fg == 208 && c[3].bg == 17 && (c[3].attr & VT_BG));
    CHECK((c[4].attr & VT_REVERSE) && c[4].fg == 12);
    CHECK(!(c[5].attr & (VT_FG | VT_BG | VT_REVERSE)));
    CHECK(c[6].fg == (VT_RGB | 0xff0000));                        /* RGB kept exactly */
    CHECK(vt.pen.attr == 0);
    vt_puts(&vt, "\x1b[44m\x1b[2K");                              /* erase keeps the bg */
    CHECK((vterm_cell(&vt, 0, 3)->attr & VT_BG) && vterm_cell(&vt, 0, 3)->bg == 4);
    vt_puts(&vt, "\xc3\xa9t\xe2\x82\xac");                        /* UTF-8 */
    CHECK(strcmp(vterm_cell(&vt, 0, 7)->ch, "\xc3\xa9") == 0);    /* one cell each */
    CHECK(strcmp(vterm_cell(&vt, 0, 9)->ch, "\xe2\x82\xac") == 0);
    vterm_free(&vt);
}

static void test_vterm_wrap_scroll(void)
{
    VTerm vt;
    vterm_init(&vt, 3, 4);
    vt_puts(&vt, "abcd");
    CHECK(vt.cy == 0 && vt.cx == 3 && vt.wrap_pending);           /* no wrap yet */
    vt_puts(&vt, "e");
    CHECK_STR(vt_row(&vt, 1), "e");
    vt_puts(&vt, "\r\n1\r\n2\r\n3");                              /* scrolls twice */
    CHECK_STR(vt_row(&vt, 0), "1");
    CHECK_STR(vt_row(&vt, 2), "3");
    CHECK(vt.sb_count == 2);
    int len;
    const VtCell *l = vterm_view_row(&vt, 2, 0, &len);            /* scrolled back */
    CHECK(len == 4 && l[0].ch[0] == 'a');
    l = vterm_view_row(&vt, 2, 2, &len);
    CHECK(len == 4 && l[0].ch[0] == '1');
    vt_puts(&vt, "\x1b[2;3r\x1b[3;1H\nX");                        /* scroll region */
    CHECK(vt.sb_count == 2);                                      /* region != top: kept */
    CHECK_STR(vt_row(&vt, 0), "1");
    CHECK_STR(vt_row(&vt, 1), "3");
    CHECK_STR(vt_row(&vt, 2), "X");
    vt_puts(&vt, "\x1b[r\x1b[?1049h");                            /* alternate screen */
    CHECK_STR(vt_row(&vt, 0), "");
    vt_puts(&vt, "alt\x1b[?1049l");
    CHECK_STR(vt_row(&vt, 0), "1");
    for (int i = 0; i < VT_SCROLLBACK + 10; i++)                  /* ring wraps */
        vt_puts(&vt, "\r\nline");
    CHECK(vt.sb_count == VT_SCROLLBACK);
    vt_puts(&vt, "\x1b" "c");                                     /* full reset */
    CHECK(vt.cx == 0 && vt.cy == 0 && vt_row(&vt, 0)[0] == '\0');
    vterm_free(&vt);
}

static void test_vterm_resize(void)
{
    VTerm vt;
    vterm_init(&vt, 4, 6);
    vt_puts(&vt, "one\r\ntwo\r\nthree\r\nfour");
    CHECK(vterm_resize(&vt, 2, 3) == 0);                          /* cursor row stays */
    CHECK(vt.rows == 2 && vt.cols == 3 && vt.cy == 1 && vt.cx == 2);
    CHECK_STR(vt_row(&vt, 0), "thr");
    CHECK_STR(vt_row(&vt, 1), "fou");
    CHECK(vt.sb_count == 2);
    CHECK(vterm_resize(&vt, 5, 8) == 0);
    CHECK_STR(vt_row(&vt, 0), "thr");                             /* cut, not reflowed */
    CHECK(vt.bot == 4);
    vt_puts(&vt, "\x1b[?1049h");
    CHECK(vterm_resize(&vt, 3, 3) == 0);                          /* both screens */
    vt_puts(&vt, "\x1b[?1049l");
    CHECK_STR(vt_row(&vt, 0), "thr");
    vterm_free(&vt);
}

/* Pump until the child exits or ~3 s pass. */
static void pump_until_exit(TermPane *tp)
{
    for (int i = 0; i < 300 && !tp->exited; i++) {
        struct pollfd p = { .fd = tp->fd, .events = POLLIN };
        poll(&p, 1, 10);
        termpane_pump(tp);
    }
}

static int pump_until_text(TermPane *tp, int row, const char *want)
{
    for (int i = 0; i < 300; i++) {
        if (strstr(vt_row(&tp->vt, row), want))
            return 1;
        struct pollfd p = { .fd = tp->fd, .events = POLLIN };
        poll(&p, 1, 10);
        if (termpane_pump(tp) < 0)
            break;
    }
    return strstr(vt_row(&tp->vt, row), want) != NULL;
}

/* A terminal's programs see SOAP_LEVEL, one more than soap's own. */
static void test_pty_soap_level(void)
{
    char sh[] = "sh", c[] = "-c", script[] = "printf 'L%s.' \"$SOAP_LEVEL\"";
    char *argv[] = { sh, c, script, NULL };
    TermPane *tp = termpane_spawn(argv, g_tmp, 5, 30);
    CHECK(tp != NULL);
    if (!tp)
        return;
    const char *lv = getenv("SOAP_LEVEL");
    char want[32];
    snprintf(want, sizeof want, "L%d.", (lv ? atoi(lv) : 0) + 1);
    CHECK(pump_until_text(tp, 0, want));
    termpane_free(tp);
    CHECK(no_children());
}

static void test_pty_spawn_exit(void)
{
    char sh[] = "sh", c[] = "-c", script[] = "printf 'hi \\033[32mgreen\\033[0m'; exit 3";
    char *argv[] = { sh, c, script, NULL };
    TermPane *tp = termpane_spawn(argv, g_tmp, 5, 30);
    CHECK(tp != NULL);
    pump_until_exit(tp);
    CHECK(tp->exited && tp->pid == 0 && tp->status == 3);
    CHECK_STR(vt_row(&tp->vt, 0), "hi green");
    CHECK(vterm_cell(&tp->vt, 0, 3)->fg == 2);
    char title[64];
    termpane_title(tp, title, sizeof title);
    CHECK_STR(title, "sh [exit 3]");
    CHECK(termpane_send_key(tp, 'x') < 0);                        /* pty closed */
    termpane_free(tp);
    CHECK(no_children());
}

static void test_pty_keys_resize_hangup(void)
{
    char sh[] = "sh";
    char *argv[] = { sh, NULL };
    setenv("PS1", "$ ", 1);
    TermPane *tp = termpane_spawn(argv, g_tmp, 6, 40);
    CHECK(tp != NULL);
    CHECK(termpane_resize(tp, 7, 33) == 0);
    const char *cmd = "stty size; echo \"$TERM\"\r";
    for (const char *k = cmd; *k; k++)
        termpane_send_key(tp, (unsigned char)*k);
    int found = 0;
    for (int r = 0; r < 7 && !found; r++)
        found = pump_until_text(tp, r, "7 33");
    CHECK(found);
    found = 0;
    for (int r = 0; r < 7 && !found; r++)
        found = strstr(vt_row(&tp->vt, r), "xterm-256color") != NULL;
    CHECK(found);
    termpane_free(tp);                                            /* SIGHUP + reap */
    CHECK(no_children());
    unsetenv("PS1");
}

static void test_term_tabs(void)
{
    setenv("SHELL", "/bin/sh", 1);
    SoapEditor *ed = editor_in(tmp_path("defs/a.c"));
    ed->screen_rows = 24;
    ed->screen_cols = 100;
    command(ed, "term");
    Workspace *w = layout_ws(&ed->layout);
    TermPane *tp = editor_term(ed);
    CHECK(tp && w->npanes == 2 && w->active == 1 && ed->mode == MODE_TERM);
    CHECK(strstr(ed->msg, "Alt+e") != NULL);                       /* how to leave */
    editor_scroll(ed);                                            /* size follows the pane */
    Geometry g;
    editor_geometry(ed, &g);
    CHECK(tp->vt.rows == g.text_rows && tp->vt.cols == g.pane_w[1]);

    keymap_handle(ed, ':');                                       /* forwarded, not a prompt */
    CHECK(ed->mode == MODE_TERM);
    keymap_handle(ed, KEY_BACKSPACE);
    keymap_handle(ed, CTRL_KEY('\\'));                            /* term_leave */
    CHECK(ed->mode == MODE_NORMAL);
    type(ed, "i");
    CHECK(ed->mode == MODE_TERM);
    keymap_handle(ed, CTRL_KEY('\\'));
    keymap_handle(ed, CTRL_KEY('h'));                             /* focus the code pane */
    CHECK(w->active == 0 && ed->mode == MODE_NORMAL);
    keymap_handle(ed, CTRL_KEY('l'));                             /* back: still NORMAL */
    CHECK(w->active == 1 && ed->mode == MODE_NORMAL);
    type(ed, "i");                                                /* i types into it */
    CHECK(ed->mode == MODE_TERM);

    ABuf ab = { 0 };                                              /* renders */
    editor_scroll(ed);
    render_frame(ed, &ab);
    ab_append(&ab, "", 1);
    CHECK(!ab.oom && strstr(ab.data, " TERM ") && strstr(ab.data, "Alt+e → NORMAL"));
    ab_free(&ab);

    keymap_handle(ed, CTRL_KEY('\\'));
    command(ed, "w");                                             /* not a file */
    CHECK(ed->msg_error);
    command(ed, "tabterm");
    CHECK(ed->layout.nws == 2 && editor_term(ed) && ed->mode == MODE_TERM);
    TermPane *all[8];
    CHECK(editor_terms(ed, all, 8) == 2);
    keymap_handle(ed, CTRL_KEY('\\'));
    command(ed, "q");                                             /* closes + reaps */
    CHECK(ed->layout.nws == 1);
    editor_free(ed);                                              /* frees the other one */
    CHECK(no_children());
}

/* ---- counts, INSERT sequences, reindent ------------------------------------------------------- */

static void test_counts(void)
{
    write_file(tmp_path("count.txt"), "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12");
    SoapEditor *ed = editor_in(tmp_path("count.txt"));
    Buffer *b = editor_buf(ed);
    type(ed, "3dd");
    CHECK(b->nlines == 9 && strcmp(b->lines[0].s, "4") == 0);
    CHECK(ed->del.linewise && strcmp(ed->del.text, "1\n2\n3") == 0);
    CHECK(strstr(ed->msg, "3 fewer lines") && ed->count == 0);
    type(ed, "u");                                                /* one undo step */
    CHECK(b->nlines == 12);
    type(ed, "4j");
    CHECK(b->cur.row == 4);
    type(ed, "10G");
    CHECK(b->cur.row == 9);
    type(ed, "2gg");
    CHECK(b->cur.row == 1);
    type(ed, "G2k");
    CHECK(b->cur.row == 9);
    type(ed, "2yy");
    CHECK(strcmp(ed->reg.text, "10\n11") == 0 && strstr(ed->msg, "2 lines yanked"));
    type(ed, "50dd");                                             /* clipped to the end */
    CHECK(b->nlines == 9 && b->cur.row == 8);
    type(ed, "gg$a345");
    keymap_handle(ed, KEY_ESC);
    type(ed, "03x");                                              /* 0 = line start */
    CHECK_STR(b->lines[0].s, "5");
    CHECK_STR(ed->del.text, "134");
    type(ed, "u");
    type(ed, "I>");
    keymap_handle(ed, KEY_ESC);
    type(ed, "A<");
    keymap_handle(ed, KEY_ESC);
    CHECK_STR(b->lines[0].s, ">1345<");
    type(ed, "010x");                                             /* clipped to the line */
    CHECK_STR(b->lines[0].s, "");
    type(ed, "u");
    command(ed, "q!");
    editor_free(ed);
}

static void test_insert_sequence(void)
{
    write_file(tmp_path("jj.txt"), "abc");
    SoapEditor *ed = editor_in(tmp_path("jj.txt"));
    KeyConfError err;
    CHECK(keymap_apply_text(ed, "[insert]\nescape = Esc jj\n", &err) == 0);
    Buffer *b = editor_buf(ed);
    type(ed, "ijj");                                              /* no edit: no trace */
    CHECK(ed->mode == MODE_NORMAL && !b->dirty && b->undo.len == 0);
    CHECK_STR(b->lines[0].s, "abc");
    type(ed, "Ahijk");                                            /* j then k: both typed */
    CHECK_STR(b->lines[0].s, "abchijk");
    CHECK(ed->mode == MODE_INSERT);
    CHECK_STR(b->lines[0].s, "abchijk");
    type(ed, "jj");
    CHECK(ed->mode == MODE_NORMAL && b->cur.col == 6);
    CHECK_STR(b->lines[0].s, "abchijk");
    CHECK(b->dirty && b->undo.len == 1);                          /* one undo step */
    type(ed, "u");
    CHECK_STR(b->lines[0].s, "abc");
    CHECK(keymap_apply_text(ed, "[insert]\nescape = jj\n", &err) == 0);
    type(ed, "ijj");
    CHECK(ed->mode == MODE_NORMAL);
    keymap_handle(ed, 'i');
    keymap_handle(ed, KEY_ESC);                                   /* Esc unbound: ignored */
    CHECK(ed->mode == MODE_INSERT);
    CHECK(keymap_apply_text(ed, "[insert]\nescape =\n", &err) < 0); /* lockout */
    CHECK(strstr(err.msg, "escape"));
    command(ed, "q!");
    editor_free(ed);
}

/* Reindent `src` as a whole file (no anchor); returns the joined result. */
static const char *reindented(const char *src)
{
    static char out[2048];
    IndentState st;
    size_t o = 0;
    indent_begin(&st, NULL, 0, 0, 4);
    for (const char *p = src; *p;) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        int cols = indent_next(&st, p, len);
        size_t body = 0;
        while (body < len && (p[body] == ' ' || p[body] == '\t'))
            body++;
        if (cols > 0)
            o += (size_t)snprintf(out + o, sizeof out - o, "%*s", cols, "");
        if (cols >= 0)
            o += (size_t)snprintf(out + o, sizeof out - o, "%.*s", (int)(len - body), p + body);
        o += (size_t)snprintf(out + o, sizeof out - o, "\n");
        p = nl ? nl + 1 : p + len;
    }
    return out;
}

static void test_indent_logic(void)
{
    CHECK_STR(reindented("int f(void)\n{\nif (x) {\nreturn 1;\n} else {\nreturn 2;\n}\n}\n"),
              "int f(void)\n{\n    if (x) {\n        return 1;\n    } else {\n        return 2;\n"
              "    }\n}\n");
    CHECK_STR(reindented("void g(void) {\n  if (a)\n  b();\n  c();\n  }\n"),
              "void g(void) {\n    if (a)\n        b();\n    c();\n}\n");
    CHECK_STR(reindented("x = {\n\"}{\", '{',  // {\n/* { */ 1,\n};\n"),
              "x = {\n    \"}{\", '{',  // {\n    /* { */ 1,\n};\n");
    CHECK_STR(reindented("{\n      #define X 1\n/* a\n* b\n*/\n   \t\ny;\n}\n"),
              "{\n#define X 1\n    /* a\n     * b\n     */\n\n    y;\n}\n");
    CHECK_STR(reindented("call(a,\nb);\nz;\n"), "call(a,\n    b);\nz;\n");
    IndentState st;                                               /* anchored mid-file */
    indent_begin(&st, "        while (1) {", 19, 0, 4);
    CHECK(indent_next(&st, "x;", 2) == 12);
    indent_begin(&st, "    } else", 10, 0, 4);
    CHECK(indent_next(&st, "y;", 2) == 8 && indent_next(&st, "z;", 2) == 4);
    CHECK(indent_supported("a/b.c") && indent_supported("x.js") && !indent_supported("x.py"));
    CHECK(!indent_supported("Makefile"));
}

static void test_reindent_actions(void)
{
    write_file(tmp_path("ind.c"), "int f(void)\n{\nint a;\n        if (a)\nreturn 1;\nreturn 0;\n}\n");
    SoapEditor *ed = editor_in(tmp_path("ind.c"));
    Buffer *b = editor_buf(ed);
    type(ed, "jjVjjj=");                                          /* rows 2..5 */
    CHECK(ed->mode == MODE_NORMAL && strstr(ed->msg, "4 lines reindented"));
    CHECK_STR(b->lines[2].s, "    int a;");
    CHECK_STR(b->lines[3].s, "    if (a)");
    CHECK_STR(b->lines[4].s, "        return 1;");
    CHECK_STR(b->lines[5].s, "    return 0;");
    CHECK(b->cur.row == 2 && b->cur.col == 4 && b->undo.len == 1);
    type(ed, "u");
    CHECK_STR(b->lines[3].s, "        if (a)");
    type(ed, "gg");
    type(ed, "j3==");                                             /* NORMAL with a count */
    CHECK_STR(b->lines[3].s, "    if (a)");
    CHECK_STR(b->lines[4].s, "return 1;");                        /* outside the count */
    size_t depth = b->undo.len;
    type(ed, "==");                                               /* no change: no undo step */
    CHECK(b->undo.len == depth);
    write_file(tmp_path("ind.py"), "def f():\n  pass\n");
    char eline[1100];
    snprintf(eline, sizeof eline, "e! %s", tmp_path("ind.py"));
    command(ed, eline);
    type(ed, "==");
    CHECK(ed->msg_error && strstr(ed->msg, "brace"));
    editor_free(ed);
}

static void test_terminal_key(void)
{
    setenv("SHELL", "/bin/sh", 1);
    SoapEditor *ed = editor_in(tmp_path("ind.c"));
    keymap_handle(ed, CTRL_KEY('t'));
    CHECK(editor_term(ed) != NULL && ed->mode == MODE_TERM);
    editor_free(ed);
    CHECK(no_children());
}

/* Text of the active tab (static storage). */
static const char *tab_text(SoapEditor *ed)
{
    static char out[65536];
    size_t o = 0;
    const Buffer *b = editor_buf(ed);
    for (size_t r = 0; b && r < b->nlines && o + 1 < sizeof out; r++) {
        int n = snprintf(out + o, sizeof out - o, "%.*s\n", (int)b->lines[r].len, b->lines[r].s);
        o += n > 0 ? (size_t)n : 0;
    }
    out[o < sizeof out ? o : sizeof out - 1] = '\0';
    return out;
}

/* :wiki: index, pages, live keys, search, Enter links, one reusable tab. */
static void test_wiki(void)
{
    SoapEditor *ed = editor_in(tmp_path("ind.c"));
    KeyConfError err;
    CHECK(wiki_npages >= 5 && wiki_find("keybindings") && !wiki_find("nope"));
    for (size_t i = 0; i < wiki_npages; i++)       /* every page has a title */
        CHECK(strncmp(wiki_pages[i].lines[0], "# ", 2) == 0);
    CHECK(keymap_apply_text(ed, "[insert]\nescape = Esc jj\n[normal]\ndelete_line = Q\n", &err) == 0);

    CHECK(commands_execute(ed, "wiki") == 0);
    Buffer *b = editor_buf(ed);
    CHECK(b && b->kind == BUF_WIKI && b->readonly && ed->mode == MODE_NORMAL);
    CHECK(strstr(tab_text(ed), "  keybindings ") != NULL);
    for (b->cur.row = 0; b->cur.row < b->nlines; b->cur.row++)   /* Enter on a page name */
        if (strncmp(b->lines[b->cur.row].s, "  keys ", 7) == 0)
            break;
    keymap_handle(ed, KEY_ENTER);
    CHECK(strcmp(editor_buf(ed)->path, "*wiki:keys*") == 0);
    CHECK(strstr(tab_text(ed), "escape           = Esc jj") != NULL);   /* live keys */
    CHECK(strstr(tab_text(ed), "delete_line      = Q ") != NULL);
    CHECK(strstr(tab_text(ed), "{{") == NULL);

    CHECK(commands_execute(ed, "wiki commands") == 0);           /* page by name */
    CHECK(strstr(tab_text(ed), ":tabterm") && strstr(tab_text(ed), ":wiki"));

    CHECK(commands_execute(ed, "wiki Escape JJ") == 0);          /* search, any case */
    b = editor_buf(ed);
    CHECK(strstr(tab_text(ed), "keybindings:") != NULL);
    for (b->cur.row = 0; b->cur.row < b->nlines; b->cur.row++)
        if (strncmp(b->lines[b->cur.row].s, "  keybindings:", 14) == 0)
            break;
    size_t want = strtoul(b->lines[b->cur.row].s + 14, NULL, 10);
    keymap_handle(ed, KEY_ENTER);                                /* opens at that line */
    b = editor_buf(ed);
    CHECK(strcmp(b->path, "*wiki:keybindings*") == 0 && b->cur.row + 1 == want);
    CHECK(commands_execute(ed, "wiki zzqqxx") < 0);              /* no match */

    size_t row;                                                  /* links inside pages */
    const char *l = "see `:wiki terminal` and";
    CHECK(wiki_link(l, strlen(l), 0, &row) == wiki_find("terminal") && row == 0);
    CHECK(wiki_link(l, strlen(l), 1, &row) == wiki_find("terminal"));  /* lists too */
    CHECK(wiki_link("  nosuch:3 x", 12, 1, &row) == NULL);
    CHECK(wiki_link("  start:7  x", 11, 1, &row) == wiki_find("start") && row == 6);

    size_t wiki_tabs = 0;                                        /* one reusable tab */
    const Pane *p = layout_ws(&ed->layout)->panes;
    for (size_t i = 0; i < layout_ws(&ed->layout)->npanes; i++)
        wiki_tabs += p[i].view.buf && p[i].view.buf->kind == BUF_WIKI;
    CHECK(wiki_tabs == 1);
    CHECK(ed->wiki_nback == 4);              /* index, keys, commands, search */
    keymap_handle(ed, 'q');                                      /* q goes back... */
    CHECK(strcmp(editor_buf(ed)->path, "*wiki search: Escape JJ*") == 0);
    CHECK(strncmp(editor_buf(ed)->lines[editor_buf(ed)->cur.row].s, "  keybindings:", 14) == 0);
    keymap_handle(ed, 'q');
    CHECK(strcmp(editor_buf(ed)->path, "*wiki:commands*") == 0);
    keymap_handle(ed, 'q');
    keymap_handle(ed, 'q');
    CHECK(strcmp(editor_buf(ed)->path, "*wiki*") == 0 && ed->wiki_nback == 0);
    keymap_handle(ed, 'q');                                      /* ...then closes */
    CHECK(!editor_buf(ed) || editor_buf(ed)->kind != BUF_WIKI);
    editor_free(ed);
}

/* Columns of stacked panes: placement, moves, resizing, rectangles. */
static void test_tiling(void)
{
    Workspace w;
    memset(&w, 0, sizeof w);
    tile_init(&w);
    CHECK(tile_ncols(&w) == 1);
    CHECK(tile_insert(&w, SPLIT_AUTO) == 1 && tile_ncols(&w) == 2);   /* 2nd: beside */
    CHECK(tile_insert(&w, SPLIT_AUTO) == 2 && tile_ncols(&w) == 2);   /* 3rd: below */
    CHECK(w.panes[1].col == 1 && w.panes[2].col == 1 && w.active == 2);
    w.panes[0].view.cur.row = 10; /* tag panes to follow them: 10, 11, 12 */
    w.panes[1].view.cur.row = 11;
    w.panes[2].view.cur.row = 12;

    Rect r[LAYOUT_MAX_PANES];
    tile_rects(&w, (Rect){ 1, 2, 81, 40 }, r);
    CHECK(r[0].x == 1 && r[0].w == 40 && r[0].h == 40);                 /* left: full height */
    CHECK(r[1].x == 42 && r[1].w == 40 && r[1].y == 2 && r[1].h == 20);
    CHECK(r[2].y == 22 && r[2].h == 20);

    CHECK(tile_move(&w, 0, -1) == 0 && w.active == 1);                  /* swap up */
    CHECK(w.panes[1].view.cur.row == 12 && w.panes[2].view.cur.row == 11);
    CHECK(tile_move(&w, 0, -1) < 0);                                    /* top already */
    CHECK(tile_move(&w, -1, 0) == 0 && tile_ncols(&w) == 2);            /* into the left stack */
    CHECK(w.active == 0 && w.panes[0].view.cur.row == 12 && w.panes[0].col == 0);
    CHECK(w.panes[1].view.cur.row == 10 && w.panes[2].col == 1);
    CHECK(tile_move(&w, -1, 0) == 0 && tile_ncols(&w) == 3);            /* a new left column */
    CHECK(w.panes[0].view.cur.row == 12 && w.panes[1].col == 1 && w.panes[2].col == 2);
    CHECK(tile_move(&w, -1, 0) < 0);                                    /* alone at the edge */
    CHECK(tile_move(&w, 1, 0) == 0 && tile_ncols(&w) == 2);             /* its column closes */
    CHECK(w.panes[w.active].col == 0 && w.panes[w.active].view.cur.row == 12);

    size_t a = w.active;                                                /* resize */
    int before = w.width[0];
    CHECK(tile_resize(&w, 1, 0) == 0 && w.width[0] > before && w.width[1] < LAYOUT_WEIGHT);
    CHECK(tile_resize(&w, 0, 1) == 0 && w.panes[a].weight > LAYOUT_WEIGHT);
    for (int i = 0; i < 30; i++)
        tile_resize(&w, 1, 0);
    CHECK(tile_resize(&w, 1, 0) < 0 && w.width[1] >= (w.width[0] + w.width[1]) / 8);
    tile_equalize(&w);
    CHECK(w.width[0] == LAYOUT_WEIGHT && w.panes[a].weight == LAYOUT_WEIGHT);

    while (w.npanes < LAYOUT_MAX_PANES)
        CHECK(tile_insert(&w, SPLIT_RIGHT) != SIZE_MAX);
    CHECK(tile_ncols(&w) == 3 && tile_insert(&w, SPLIT_AUTO) == SIZE_MAX);   /* 6 max */
    tile_rects(&w, (Rect){ 1, 1, 100, 30 }, r);
    for (size_t i = 0; i < w.npanes; i++)                               /* all on screen */
        CHECK(r[i].w > 0 && r[i].h > 0 && r[i].x + r[i].w <= 101 && r[i].y + r[i].h <= 31);
    while (w.npanes > 1)
        tile_remove(&w, w.active);
    CHECK(tile_ncols(&w) == 1 && w.active == 0 && w.panes[0].col == 0);
}

/* Alt keys: names in keys.conf, and the window bindings. */
static void test_alt_keys(void)
{
    int k[KEYCONF_SEQ_MAX];
    char name[16];
    CHECK(keyconf_parse_key("M-h", k) == 0 && k[0] == KEY_ALT('h') && k[1] == 0);
    CHECK(keyconf_parse_key("M-<", k) == 0 && k[0] == KEY_ALT('<'));
    CHECK(keyconf_format_key(k, name, sizeof name) == 0 && strcmp(name, "M-<") == 0);
    CHECK(keyconf_parse_key("M-ab", k) < 0);

    SoapEditor *ed = editor_in(tmp_path("ind.c"));
    char vs[600];
    snprintf(vs, sizeof vs, "vs %s", tmp_path("ind.c"));
    command(ed, vs);
    CHECK(layout_ws(&ed->layout)->active == 1);
    keymap_handle(ed, KEY_ALT('H'));                     /* move the window left */
    CHECK(layout_ws(&ed->layout)->active == 0 && tile_ncols(layout_ws(&ed->layout)) == 1);
    CHECK(layout_ws(&ed->layout)->npanes == 2);          /* now stacked */
    type(ed, "i");                                       /* unbound Alt = Esc + key */
    keymap_handle(ed, KEY_ALT('x'));
    CHECK(ed->mode == MODE_NORMAL);
    editor_free(ed);
}

/* Markdown colours: headings, code, links (wiki and [text](url)), fences. */
static const char *strip_ansi(const char *s);

static void test_markdown_syntax(void)
{
    const SyntaxDef *md = syntax_for_path("/x/README.md");
    const SyntaxDef *list = syntax_named("wiki-list");
    unsigned char t[128];
    CHECK(md && md == syntax_named("markdown") && list && list != md);
    const char *h = "## Title";
    CHECK(syntax_md_line(md, h, strlen(h), 0, t) == 0 && t[0] == TOK_HEADING && t[7] == TOK_HEADING);
    const char *l = "see `:wiki keys` or [x](y) and `a`";
    syntax_md_line(md, l, strlen(l), 0, t);
    CHECK(t[0] == TOK_NORMAL && t[4] == TOK_CODE && t[5] == TOK_LINK && t[14] == TOK_LINK);
    CHECK(t[15] == TOK_CODE && t[20] == TOK_LINK && t[25] == TOK_LINK && t[31] == TOK_CODE);
    const char *k = "    C-h C-l    focus";                      /* key tables */
    syntax_md_line(syntax_named("wiki"), k, strlen(k), 0, t);
    CHECK(t[4] == TOK_CODE && t[10] == TOK_CODE && t[16] == TOK_NORMAL);
    CHECK(syntax_md_line(md, "```", 3, 0, t) == 1 && t[0] == TOK_COMMENT); /* fences */
    CHECK(syntax_md_line(md, "# not a heading", 15, 1, t) == 1 && t[0] == TOK_CODE);
    CHECK(syntax_md_line(md, "```", 3, 1, t) == 0);
    const char *e = "  keys:12  escape = Esc";                  /* wiki list rows */
    syntax_md_line(list, e, strlen(e), 0, t);
    CHECK(t[2] == TOK_LINK && t[8] == TOK_LINK && t[12] == TOK_NORMAL);
    syntax_md_line(md, e, strlen(e), 0, t);                    /* not in plain .md */
    CHECK(t[2] == TOK_NORMAL);
}

/* :ws: rename shows in the bar, new, go to N, close (guarded). */
static void test_workspaces(void)
{
    SoapEditor *ed = editor_in(tmp_path("ind.c"));
    CHECK(commands_execute(ed, "ws rename  api server ") == 0);
    CHECK(strcmp(layout_ws(&ed->layout)->name, "api server") == 0);
    ABuf ab = { 0 };
    ed->screen_rows = 30;
    ed->screen_cols = 120;
    editor_scroll(ed);
    render_frame(ed, &ab);
    ab_append(&ab, "", 1);
    CHECK(!ab.oom && strstr(strip_ansi(ab.data), "[1: api server]") != NULL);
    free(ab.data);
    CHECK(commands_execute(ed, "workspace new logs") == 0 && ed->layout.nws == 2);
    CHECK(ed->layout.active == 1 && strcmp(layout_ws(&ed->layout)->name, "logs") == 0);
    CHECK(commands_execute(ed, "ws 1") == 0 && ed->layout.active == 0);
    CHECK(commands_execute(ed, "ws 7") < 0 && commands_execute(ed, "ws bogus") < 0);
    CHECK(commands_execute(ed, "ws rn") == 0 && layout_ws(&ed->layout)->name[0] == '\0');
    editor_edit_buf(ed)->dirty = 1;                            /* unsaved: refuse */
    CHECK(commands_execute(ed, "ws close") < 0 && ed->layout.nws == 2);
    editor_edit_buf(ed)->dirty = 0;
    CHECK(commands_execute(ed, "ws close") == 0 && ed->layout.nws == 1);
    CHECK(strcmp(layout_ws(&ed->layout)->name, "logs") == 0);
    CHECK(commands_execute(ed, "ws close") < 0);               /* the only one */
    editor_free(ed);
}

/* Tab in the ':' prompt: commands, files (listed, filled in as far as they
 * agree, then stepped through), wiki pages, and "No match". */
static void test_complete(void)
{
    mkdir(tmp_path("comp"), 0700);
    mkdir(tmp_path("comp/beta"), 0700);
    write_file(tmp_path("comp/alpha.c"), "a\n");
    write_file(tmp_path("comp/alpine.c"), "b\n");
    write_file(tmp_path("comp/.hidden"), "h\n");
    char **items;
    size_t n;
    CHECK(complete_files(NULL, tmp_path("comp/al"), &items, &n) == 0 && n == 2);
    CHECK(strstr(items[0], "comp/alpha.c") && strstr(items[1], "comp/alpine.c"));
    CHECK(complete_common_prefix(items, n) == strlen(tmp_path("comp/alp")));
    for (size_t i = 0; i < n; i++)
        free(items[i]);
    free(items);
    CHECK(complete_files(NULL, tmp_path("comp/"), &items, &n) == 0 && n == 3); /* no dotfiles */
    CHECK(strstr(items[2], "comp/beta/") != NULL);                       /* dirs end in / */
    for (size_t i = 0; i < n; i++)
        free(items[i]);
    free(items);
    CHECK(complete_files(NULL, tmp_path("comp/."), &items, &n) == 0 && n == 1);
    free(items[0]);
    free(items);
    char here[4096];
    CHECK(getcwd(here, sizeof here) && chdir(tmp_path("comp")) == 0);
    CHECK(complete_files(NULL, "alp", &items, &n) == 0 && n == 2);     /* relative: this folder */
    CHECK_STR(items[0], "alpha.c");
    for (size_t i = 0; i < n; i++)
        free(items[i]);
    free(items);
    CHECK(chdir(here) == 0);
    CHECK_STR(complete_label("src/a.c"), "a.c");
    CHECK_STR(complete_label("src/sub/"), "sub/");
    CHECK(complete_takes_path("e", 1) && complete_takes_path("hs", 2) && !complete_takes_path("w", 1));

    SoapEditor *ed = editor_in(tmp_path("ind.c"));
    char line[700];
    keymap_handle(ed, ':');
    snprintf(line, sizeof line, "e %s", tmp_path("comp/al"));
    type(ed, line);
    keymap_handle(ed, KEY_TAB);                                   /* fills in "alp", lists 2 */
    CHECK(strstr(ed->prompt, "comp/alp") && !strstr(ed->prompt, "alph"));
    CHECK(ed->comp.n == 2 && !ed->comp.cycling);
    keymap_handle(ed, KEY_TAB);                                   /* now steps through */
    CHECK(strstr(ed->prompt, "comp/alpha.c"));
    keymap_handle(ed, KEY_TAB);
    CHECK(strstr(ed->prompt, "comp/alpine.c"));
    keymap_handle(ed, KEY_SHIFT_TAB);
    CHECK(strstr(ed->prompt, "comp/alpha.c"));
    keymap_handle(ed, KEY_ENTER);
    CHECK(ed->comp.n == 0 && editor_buf(ed) && strstr(editor_buf(ed)->path, "alpha.c"));

    keymap_handle(ed, ':');
    type(ed, "wi");
    keymap_handle(ed, KEY_TAB);                                   /* one command */
    CHECK_STR(ed->prompt, "wiki ");
    type(ed, "ke");
    keymap_handle(ed, KEY_TAB);                                   /* keybindings, keys */
    CHECK_STR(ed->prompt, "wiki key");
    type(ed, "zz");
    CHECK(ed->comp.n == 0);                                       /* typing forgets them */
    keymap_handle(ed, KEY_TAB);
    CHECK(ed->comp.noted && strstr(ed->msg, "No match"));
    keymap_handle(ed, KEY_ESC);
    CHECK(ed->mode == MODE_NORMAL && ed->comp.n == 0);
    editor_free(ed);
}

/* Some line of the terminal (scrollback or screen) contains `want`. */
static int term_shows(TermPane *tp, const char *want)
{
    for (int i = 0; i < 300; i++) {
        for (int h = 0; h < tp->vt.sb_count + tp->vt.rows; h++) {
            int back = h < tp->vt.sb_count ? tp->vt.sb_count - h : 0, len = 0;
            const VtCell *row = vterm_view_row(&tp->vt, back, h - (tp->vt.sb_count - back), &len);
            char text[512];
            size_t o = 0;
            for (int c = 0; row && c < len && o + 5 < sizeof text; c++) {
                size_t k = row[c].ch[0] ? strnlen(row[c].ch, 4) : 1;
                memcpy(text + o, row[c].ch[0] ? row[c].ch : " ", k);
                o += k;
            }
            text[o] = '\0';
            if (strstr(text, want))
                return 1;
        }
        struct pollfd p = { .fd = tp->fd, .events = POLLIN };
        poll(&p, 1, 10);
        termpane_pump(tp);
    }
    return 0;
}

/* NORMAL on a terminal: its text is a read-only buffer: search it, yank
 * from it into a file, paste into the shell; q and x never hurt it. */
static void test_term_copy(void)
{
    setenv("SHELL", "/bin/sh", 1);
    SoapEditor *ed = editor_in(tmp_path("ind.c"));
    keymap_handle(ed, CTRL_KEY('t'));
    TermPane *tp = editor_term(ed);
    CHECK(tp && ed->mode == MODE_TERM && editor_buf(ed) == NULL);
    CHECK(term_shows(tp, "$"));                                   /* the prompt first */
    type(ed, "echo A$((1+1))B");
    keymap_handle(ed, KEY_ENTER);
    CHECK(term_shows(tp, "A2B"));
    keymap_handle(ed, CTRL_KEY('\\'));                            /* NORMAL */
    Buffer *b = editor_buf(ed);
    CHECK(b && b->kind == BUF_TERM && b->readonly);
    CHECK(strstr(text_of(b), "echo A$((1+1))B\nA2B"));
    keymap_handle(ed, '/');
    type(ed, "A2B");
    keymap_handle(ed, KEY_ENTER);
    CHECK_STR(b->lines[b->cur.row].s, "A2B");                     /* found the output */
    type(ed, "yy");
    CHECK(ed->reg.linewise && ed->reg.len == 3 && memcmp(ed->reg.text, "A2B", 3) == 0);
    type(ed, "0vly");                                             /* charwise: "A2" */
    CHECK(!ed->reg.linewise && ed->reg.len == 2 && memcmp(ed->reg.text, "A2", 2) == 0);
    CHECK(ed->mode == MODE_NORMAL);
    type(ed, "x");                                                /* read-only */
    CHECK(ed->msg_error && strstr(ed->msg, "read-only"));
    type(ed, "q");                                                /* never closes a shell */
    CHECK(editor_term(ed) == tp && layout_ws(&ed->layout)->npanes == 2);

    char line[600];
    snprintf(line, sizeof line, "vs %s", tmp_path("paste.txt"));
    command(ed, line);                                            /* a file window */
    Buffer *f = editor_buf(ed);
    CHECK(f && f->kind == BUF_FILE);
    type(ed, "p");
    CHECK_STR(f->lines[0].s, "A2");                               /* across windows */

    char *cmd = strdup("echo P$((3*3))");
    editor_set_register(ed, cmd, strlen(cmd), 0);
    keymap_handle(ed, CTRL_KEY('h'));                             /* onto the terminal */
    CHECK(editor_term(ed) == tp && ed->mode == MODE_NORMAL);
    type(ed, "p");                                                /* types it into the shell */
    CHECK(ed->mode == MODE_TERM);
    keymap_handle(ed, KEY_ENTER);
    CHECK(term_shows(tp, "P9"));
    keymap_handle(ed, CTRL_KEY('\\'));
    command(ed, "qa!");
    CHECK(ed->quit);
    editor_free(ed);
    CHECK(no_children());
}

/* [term] sequences: "jj" leaves the terminal and erases the first j that
 * already reached the shell; "jk" is typed as is. */
static void test_term_jj(void)
{
    setenv("SHELL", "/bin/sh", 1);
    SoapEditor *ed = editor_in(tmp_path("ind.c"));
    KeyConfError err;
    CHECK(keymap_apply_text(ed, "[term]\nterm_leave = C-\\ jj\n", &err) == 0);
    keymap_handle(ed, CTRL_KEY('t'));
    TermPane *tp = editor_term(ed);
    CHECK(tp && ed->mode == MODE_TERM);
    type(ed, "echo X$((1+1))jk");
    type(ed, "jj");
    CHECK(ed->mode == MODE_NORMAL && editor_term(ed) == tp);   /* left the terminal */
    type(ed, "i");                                             /* back in, run the line */
    CHECK(ed->mode == MODE_TERM);
    keymap_handle(ed, KEY_ENTER);
    int found = 0;
    for (int i = 0; i < 300 && !found; i++) {
        struct pollfd p = { .fd = tp->fd, .events = POLLIN };
        poll(&p, 1, 10);
        termpane_pump(tp);
        for (int r = 0; r < tp->vt.rows && !found; r++)
        {                                                     /* output, no stray j */
            const char *row = vt_row(&tp->vt, r), *x = strstr(row, "X2jk");
            found = x && !strstr(row, "echo") && strcmp(x, "X2jk") == 0;
        }
    }
    CHECK(found);
    keymap_handle(ed, CTRL_KEY('\\'));
    command(ed, "qa!");
    editor_free(ed);
    CHECK(no_children());
}

/* One view per window: :vs / :hs open terminals without a file, Ctrl+t
 * moves to a new workspace when the workspace is full, files never replace
 * a running terminal, and tab_next (an old name) still loads. */
static void test_window_views(void)
{
    setenv("SHELL", "/bin/sh", 1);
    SoapEditor *ed = editor_in(tmp_path("ind.c"));
    Workspace *w = layout_ws(&ed->layout);
    command(ed, "vs");                                   /* no file: a terminal, right */
    CHECK(w->npanes == 2 && tile_ncols(w) == 2 && editor_term(ed) && ed->mode == MODE_TERM);
    keymap_handle(ed, CTRL_KEY('\\'));
    command(ed, "hs");                                   /* and one below it */
    CHECK(w->npanes == 3 && tile_ncols(w) == 2 && editor_term(ed));
    keymap_handle(ed, CTRL_KEY('\\'));
    TermPane *tp = editor_term(ed);
    char line[600];
    snprintf(line, sizeof line, "e %s", tmp_path("notes.txt"));
    command(ed, line);                                   /* not over the terminal */
    CHECK(w->npanes == 4 && strstr(editor_buf(ed)->path, "notes.txt"));
    CHECK(w->panes[2].view.term == tp || w->panes[1].view.term == tp);
    for (int i = 0; i < 5 && w->npanes < LAYOUT_MAX_PANES; i++) {
        command(ed, "hs");                               /* TERM after each: leave it */
        keymap_handle(ed, CTRL_KEY('\\'));
    }
    CHECK(w->npanes == LAYOUT_MAX_PANES);
    keymap_handle(ed, CTRL_KEY('t'));                    /* full: a new workspace */
    CHECK(ed->layout.nws == 2 && ed->layout.active == 1 && editor_term(ed));
    keymap_handle(ed, CTRL_KEY('\\'));
    command(ed, "tabterm");                              /* always a new workspace */
    CHECK(ed->layout.nws == 3 && editor_term(ed));
    keymap_handle(ed, CTRL_KEY('\\'));
    command(ed, "qa!");
    CHECK(ed->quit);
    editor_free(ed);
    CHECK(no_children());

    ed = editor_in(tmp_path("ind.c"));
    KeyConfError err;
    CHECK(keymap_apply_text(ed, "[normal]\ntab_next = C-n\n", &err) == 0);
    int cn[] = { CTRL_KEY('n') };
    CHECK(keymap_lookup(ed, MODE_NORMAL, cn, 1) == act_window_next);
    editor_free(ed);
}

/* Ctrl+h/j/k/l move focus between windows, the sidebar included, and
 * work from a terminal tab. */
static void test_focus_dirs(void)
{
    setenv("SHELL", "/bin/sh", 1);
    SoapEditor *ed = editor_in(tmp_path("ind.c"));
    CHECK(ed->mode == MODE_NORMAL && ed->sidebar_visible);
    keymap_handle(ed, CTRL_KEY('h'));
    CHECK(ed->mode == MODE_TREE);
    keymap_handle(ed, CTRL_KEY('h'));                            /* nothing further left */
    CHECK(ed->mode == MODE_TREE);
    keymap_handle(ed, CTRL_KEY('l'));
    CHECK(ed->mode == MODE_NORMAL && layout_ws(&ed->layout)->active == 0);
    keymap_handle(ed, CTRL_KEY('j'));                            /* no window below */
    keymap_handle(ed, CTRL_KEY('k'));
    CHECK(ed->mode == MODE_NORMAL && layout_ws(&ed->layout)->active == 0);

    keymap_handle(ed, CTRL_KEY('t'));                            /* terminal on the right */
    CHECK(ed->mode == MODE_TERM && layout_ws(&ed->layout)->active == 1);
    keymap_handle(ed, CTRL_KEY('h'));                            /* out of the terminal */
    CHECK(ed->mode == MODE_NORMAL && layout_ws(&ed->layout)->active == 0);
    keymap_handle(ed, CTRL_KEY('l'));                            /* back in: NORMAL */
    CHECK(ed->mode == MODE_NORMAL && layout_ws(&ed->layout)->active == 1);
    keymap_handle(ed, CTRL_KEY('\\'));
    CHECK(ed->mode == MODE_NORMAL);
    type(ed, "a");                                               /* a types into it */
    CHECK(ed->mode == MODE_TERM);
    editor_free(ed);
    CHECK(no_children());
}

/* An old keys.conf (no [insert]/[term]) gains them on :keys, keeping edits. */
static void test_keys_upgrade(void)
{
    char path[1024];
    SoapEditor *ed = editor_in(tmp_path("ind.c"));
    CHECK(keymap_config_path(path, sizeof path) == 0);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (!f)
        return;
    fputs("# old header\n# INSERT-mode keys are fixed.\n\n[normal]\ndelete_line = Q\n"
          "\n[commands]\n#   :w   Save\n", f);
    fclose(f);
    CHECK(commands_execute(ed, "keys") == 0);
    CHECK(strstr(ed->msg, "Added new sections") != NULL);
    const char *t = tab_text(ed);
    CHECK(strstr(t, "delete_line = Q") && strstr(t, "[insert]") && strstr(t, "[term]"));
    CHECK(strstr(t, "INSERT-mode keys are fixed") == NULL && strstr(t, "[normal]") != NULL);
    KeyConfError err;
    CHECK(keymap_apply_text(ed, t, &err) == 0);
    int changed = 1;
    CHECK(keymap_upgrade_file(path, &changed) == 0 && changed == 0);   /* idempotent */
    CHECK(commands_execute(ed, "keys reset") == 0);
    editor_free(ed);
}

/* ---- renderer (smoke) -------------------------------------------------------------------------------- */

/* Text of a frame without escape sequences (static storage). */
static const char *strip_ansi(const char *s)
{
    static char out[65536];
    size_t o = 0;
    while (*s && o + 1 < sizeof out) {
        if (*s == '\x1b') {
            s++;
            if (*s == '[')
                while (*++s && !(*s >= '@' && *s <= '~'))
                    ;
            if (*s)
                s++;
            continue;
        }
        out[o++] = *s++;
    }
    out[o] = '\0';
    return out;
}

static void test_render_smoke(void)
{
    SoapEditor *ed = editor_in(tmp_path("src/main.c"));
    ABuf ab = { 0 };
    editor_scroll(ed);
    render_frame(ed, &ab);
    CHECK(!ab.oom && ab.len > 0);
    ab_append(&ab, "", 1);                           /* NUL-terminate for strstr */
    CHECK(strstr(ab.data, "main.c") != NULL);
    CHECK(strstr(ab.data, "NORMAL") != NULL);
    CHECK(strstr(ab.data, ed->theme->syn_keyword) != NULL); /* "return" is coloured */
    CHECK(strstr(strip_ansi(ab.data), "return 0;") != NULL);

    type(ed, "Vj");                                  /* line-wise selection */
    editor_scroll(ed);
    render_frame(ed, &ab);
    CHECK(!ab.oom && ab.len > 0);
    keymap_handle(ed, KEY_ESC);
    command(ed, "vsplit");                           /* two panes + char selection */
    type(ed, "vj");
    editor_scroll(ed);
    render_frame(ed, &ab);
    CHECK(!ab.oom && ab.len > 0);
    ed->screen_rows = 3;
    render_frame(ed, &ab);
    ab_append(&ab, "", 1);
    CHECK(strstr(ab.data, "too small") != NULL);
    ed->screen_rows = 24;
    keymap_handle(ed, KEY_ESC);
    type(ed, ":wq");
    render_frame(ed, &ab);
    ab_append(&ab, "", 1);
    CHECK(strstr(ab.data, ":wq") != NULL);
    keymap_handle(ed, KEY_ESC);
    ab_free(&ab);
    editor_free(ed);
}

/* How often `s` occurs in the next frame. */
static int drawn(SoapEditor *ed, const char *s)
{
    ABuf ab = { 0 };
    int n = 0;
    editor_scroll(ed);
    render_frame(ed, &ab);
    ab_append(&ab, "", 1);
    for (const char *p = ab.data; p && (p = strstr(p, s)) != NULL; p += strlen(s))
        n++;
    ab_free(&ab);
    return n;
}

static void test_render_focus(void)
{
    SoapEditor *ed = editor_in(tmp_path("src/main.c"));
    const Theme *th = ed->theme;
    char cmd[1100];
    snprintf(cmd, sizeof cmd, "vs %s", tmp_path("notes.txt"));
    command(ed, cmd);
    int rows = ed->screen_rows - 3;
    CHECK(drawn(ed, th->tab_active) == 1);           /* one title bar is lit */
    CHECK(drawn(ed, th->line_nr_cur) == 1);          /* and one line number */
    CHECK(drawn(ed, th->border_active) == rows);     /* right window: its left side */
    keymap_handle(ed, CTRL_KEY('h'));
    CHECK(drawn(ed, th->tab_active) == 1);
    CHECK(drawn(ed, th->border_active) == 2 * rows); /* left window: both sides */
    keymap_handle(ed, CTRL_KEY('h'));                /* the sidebar, no window */
    CHECK(ed->mode == MODE_TREE);
    CHECK(drawn(ed, th->tab_active) == 1 && drawn(ed, th->line_nr_cur) == 0);
    CHECK(drawn(ed, th->border_active) == rows);
    type(ed, ":");                                   /* stays lit while typing a command */
    CHECK(drawn(ed, th->line_nr_cur) == 0 && drawn(ed, th->tree_sel) > 0);
    keymap_handle(ed, KEY_ESC);
    command(ed, "qa!");
    editor_free(ed);
}

int main(void)
{
    make_tmpdir();
    snprintf(g_home, sizeof g_home, "%s-home", g_tmp);
    unsetenv("XDG_STATE_HOME"); /* rescued text too */
    unsetenv("XDG_CACHE_HOME"); /* the AI's worktrees go below HOME */
    if (mkdir(g_home, 0700) < 0 || setenv("HOME", g_home, 1) < 0) {
        perror(g_home);
        return 1;
    }
    printf("soap tests (tmp: %s)\n", g_tmp);
    RUN(test_buffer_insert_delete);
    RUN(test_buffer_lines_and_ranges);
    RUN(test_buffer_utf8);
    RUN(test_buffer_save_reload);
    RUN(test_undo_redo);
    RUN(test_undo_branching);
    RUN(test_undo_limit_and_multiline);
    RUN(test_motions);
    RUN(test_sticky_column);
    RUN(test_search);
    RUN(test_sub_parse);
    RUN(test_replace);
    make_fixture();
    RUN(test_tree);
    RUN(test_layout_lifecycle);
    RUN(test_layout_new_file_and_limits);
    RUN(test_commands_table);
    RUN(test_command_edit_write_quit);
    RUN(test_command_substitute);
    RUN(test_keymap_tables);
    RUN(test_key_names);
    RUN(test_keyconf_defaults_roundtrip);
    RUN(test_keyconf_overrides);
    RUN(test_keyconf_errors);
    RUN(test_keyconf_lockout);
    RUN(test_keys_command);
    RUN(test_keys_normal_editing);
    RUN(test_keys_visual);
    RUN(test_keys_search);
    RUN(test_keys_tree_and_focus);
    RUN(test_half_page_and_scroll);
    RUN(test_render_smoke);
    RUN(test_render_focus);
    RUN(test_syntax_c);
    RUN(test_syntax_buffer_state);
    RUN(test_man_strip);
    RUN(test_lookup_matchers);
    RUN(test_lookup_find_def);
    RUN(test_funcs_and_tools);
    RUN(test_man_lookup_live);
    RUN(test_split_args);
    RUN(test_parse_diagnostic);
    RUN(test_runner_capture);
    RUN(test_runner_cancel);
    RUN(test_run_command);
    RUN(test_keyconf_ctrl_punct);
    RUN(test_counts);
    RUN(test_insert_sequence);
    RUN(test_indent_logic);
    RUN(test_reindent_actions);
    RUN(test_terminal_key);
    RUN(test_wiki);
    RUN(test_focus_dirs);
    RUN(test_tiling);
    RUN(test_alt_keys);
    RUN(test_markdown_syntax);
    RUN(test_workspaces);
    RUN(test_window_views);
    RUN(test_term_jj);
    RUN(test_complete);
    RUN(test_term_copy);
    RUN(test_keys_upgrade);
    RUN(test_vterm_cursor_and_erase);
    RUN(test_vterm_colors);
    RUN(test_vterm_wrap_scroll);
    RUN(test_vterm_resize);
    RUN(test_pty_spawn_exit);
    RUN(test_pty_soap_level);
    RUN(test_pty_keys_resize_hangup);
    RUN(test_term_tabs);
    run_editing_tests();
    run_mouse_tests();
    run_grep_tests();
    run_focus_tests();
    run_trust_tests();
    run_review_tests();
    run_vibe_tests();
    run_tips_tests();
    run_git_tests();
    run_feature_tests();
    run_ai_tests();
    run_ai_tools_tests();
    run_ai_ui_tests();
    run_ai_diff_tests();
    run_ai_agent_tests();
    run_ai_review_tests();
    run_ai_exec_tests();
    run_ai_run_tests();
    run_ai_orch_tests();
    run_ai_worktree_tests();
    run_ai_brief_tests();
    rm_rf(g_tmp);
    rm_rf(g_home);
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
