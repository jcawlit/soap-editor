/* test_grep.c — :grep, gr and going through results: the matcher, the list,
 * the job in slices, n p Alt+n Alt+p, Enter. */
#include "test.h"

#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "commands.h"
#include "editor.h"
#include "editor_grep.h"
#include "keymap.h"
#include "render.h"
#include "results.h"
#include "term.h"

static size_t where(const char *args, const char *text)
{
    GrepQuery q;
    return grep_parse(&q, args) < 0 ? 999 : grep_find(&q, text, strlen(text), 0);
}

static size_t word(const char *w, const char *text)
{
    GrepQuery q;
    return grep_word(&q, w) < 0 ? 999 : grep_find(&q, text, strlen(text), 0);
}

static void test_grep_find(void)
{
    CHECK(where("needle", "hay Needle") == 4);          /* small letters: any case */
    CHECK(where("Needle", "needle Needle") == 7);
    CHECK(where("a", "bca") == 2 && where("a", "") == GREP_NONE);
    CHECK(where("abab", "abaabab") == 3 && where("aab", "aaaab") == 2);
    CHECK(where("two words", "x two words") == 2);
    CHECK(where("", "x") == 999 && where("  ", "x") == 999 && where(" -- *.c", "x") == 999);
    CHECK(word("run", "rerun run_x run") == 12);
    CHECK(word("run", "Run") == GREP_NONE);
    CHECK(word("gr", "gr\xC3\xB6\xC3\x9F" "e") == GREP_NONE);
    /* the same answer as a plain search, for many small texts */
    unsigned seed = 7;
    for (int k = 0; k < 20000; k++) {
        char text[24], pat[4];
        size_t n = 0, p = 0, want = GREP_NONE;
        for (; n < 20; n++)
            text[n] = (char)('a' + (seed = seed * 1103515245u + 12345u) / 65536 % 3);
        for (; p < 1 + (size_t)k % 3; p++)
            pat[p] = (char)('a' + (seed = seed * 1103515245u + 12345u) / 65536 % 3);
        text[n] = pat[p] = '\0';
        const char *hit = strstr(text, pat);
        if (hit)
            want = (size_t)(hit - text);
        if (where(pat, text) != want) {
            CHECK(!"grep_find differs from strstr");
            break;
        }
    }
}

static void test_grep_files_and_rows(void)
{
    GrepQuery q;
    CHECK(grep_parse(&q, "x -- *.c src/ ") == 0);
    CHECK_STR(q.pat, "x");
    CHECK(grep_wants_file(&q, "lib/a.c") && grep_wants_file(&q, "src/a.h"));
    CHECK(!grep_wants_file(&q, "lib/a.h") && !grep_wants_file(&q, "srcs/a.h"));
    CHECK(grep_parse(&q, "i -- j --") == 0);
    CHECK_STR(q.pat, "i -- j");
    CHECK(grep_wants_file(&q, "any"));
    CHECK(grep_parse(&q, "i--") == 0 && grep_parse(&q, "--i") == 0);
    CHECK_STR(q.pat, "--i");

    AiStrBuf out = { 0 };
    const char *text = "int x;\r\n\nx x\nno\nX";
    grep_parse(&q, "x");
    CHECK(grep_text(&q, "a.c", text, strlen(text), 100, &out) == 3);
    CHECK_STR(ai_strbuf_str(&out), "a.c  (3)\n     1  int x;\n     3  x x\n     5  X\n");
    ai_strbuf_clear(&out);
    char wide[2100]; /* 2-byte characters: cut between them, around the match */
    for (size_t i = 0; i < 1000; i++)
        memcpy(wide + 2 * i, "\xC3\xA4", 2);
    memcpy(wide + 1001 * 2 - 2, "x", 2);
    CHECK(grep_text(&q, "w", wide, strlen(wide), 1, &out) == 1 && out.len < 400);
    CHECK(strstr(ai_strbuf_str(&out), "     1  …\xC3\xA4") && strstr(ai_strbuf_str(&out), "x\n"));
    ai_strbuf_free(&out);
    size_t line;
    CHECK(grep_row("     7  x", 9, &line) == 8 && line == 7);
    CHECK(grep_row("1234567  x", 10, &line) == 9 && line == 1234567);
    CHECK(grep_row("a.c  (3)", 8, &line) == GREP_NONE && grep_row("", 0, &line) == GREP_NONE);
}

/* A project folder with these files; returns its path. */
static const char *project(const char *name)
{
    static char dir[1024];
    char p[1200];
    snprintf(dir, sizeof dir, "%s", tmp_path(name));
    mkdir(dir, 0755);
    snprintf(p, sizeof p, "%s/src", dir);
    mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/src/a.c", dir);
    write_file(p, "int run;\nint rerun;\n  run();\n");
    snprintf(p, sizeof p, "%s/src/b.h", dir);
    write_file(p, "void Run(void);\n");
    snprintf(p, sizeof p, "%s/notes.txt", dir);
    write_file(p, "run it\nsecond\n");
    return dir;
}

static int at(SoapEditor *ed, const char *file, size_t row, size_t col)
{
    const Buffer *b = editor_buf(ed);
    const char *s = b ? strrchr(b->path, '/') : NULL;
    return s && strcmp(s + 1, file) == 0 && b->cur.row == row && b->cur.col == col;
}

static int in_list(SoapEditor *ed, size_t row)
{
    const Buffer *b = editor_buf(ed);
    return b && b->kind == BUF_OUTPUT && b->cur.row == row;
}

static const Buffer *code(SoapEditor *ed) /* what the code window shows */
{
    const Workspace *w = layout_ws(&ed->layout);
    for (size_t i = 0; i < w->npanes; i++)
        if (w->panes[i].view.buf && w->panes[i].view.buf->kind == BUF_FILE)
            return w->panes[i].view.buf;
    return NULL;
}

static void test_grep_steps(void)
{
    char notes[1200];
    snprintf(notes, sizeof notes, "%s/notes.txt", project("steps"));
    SoapEditor *ed = editor_in(notes);
    command(ed, "grep run");
    CHECK_STR(text_of(editor_buf(ed)),
              "grep run\nnotes.txt  (1)\n     1  run it\nsrc/a.c  (3)\n     1  int run;\n"
              "     2  int rerun;\n     3    run();\nsrc/b.h  (1)\n     1  void Run(void);\n"
              "[5 matches in 3 files]");
    CHECK(in_list(ed, 2) && editor_buf(ed)->readonly && !editor_buf(ed)->dirty);
    type(ed, "n");                                      /* the first one, then on */
    CHECK(in_list(ed, 2) && strstr(code(ed)->path, "notes.txt"));
    type(ed, "n");
    CHECK(in_list(ed, 4) && strstr(code(ed)->path, "a.c") && strstr(ed->msg, "2 of 5"));
    type(ed, "2n");
    CHECK(in_list(ed, 6) && code(ed)->cur.row <= 2);
    type(ed, "p");
    CHECK(in_list(ed, 5));
    keymap_handle(ed, KEY_ENTER);
    CHECK(at(ed, "a.c", 1, 6));
    keymap_handle(ed, KEY_ALT('n'));                    /* from the code */
    CHECK(at(ed, "a.c", 2, 2));
    keymap_handle(ed, KEY_ALT('n'));
    CHECK(at(ed, "b.h", 0, 5));
    keymap_handle(ed, KEY_ALT('n'));
    CHECK(at(ed, "b.h", 0, 5) && strstr(ed->msg, "No more"));
    type(ed, "4");
    keymap_handle(ed, KEY_ALT('p'));
    CHECK(at(ed, "notes.txt", 0, 0) && ed->count == 0);
    keymap_handle(ed, KEY_ALT('p'));
    CHECK(strstr(ed->msg, "No earlier") != NULL);
    keymap_handle(ed, CTRL_KEY('o'));
    CHECK(at(ed, "b.h", 0, 5));

    command(ed, "grep run");                            /* Enter on a file's name */
    editor_buf(ed)->cur.row = 3;
    keymap_handle(ed, KEY_ENTER);
    CHECK(at(ed, "a.c", 0, 4));
    command(ed, "grep run -- *.h src/");
    CHECK(strstr(text_of(editor_buf(ed)), "[4 matches in 2 files]") != NULL);
    type(ed, "/rerun");                                 /* / in the list: n belongs to it */
    keymap_handle(ed, KEY_ENTER);
    CHECK(in_list(ed, 3));
    type(ed, "n");
    CHECK(in_list(ed, 3) && editor_buf(ed)->result_row == 0);
    keymap_handle(ed, KEY_ESC);
    type(ed, "n");
    CHECK(editor_buf(ed)->result_row == 4);

    type(ed, "q");
    keymap_handle(ed, KEY_ALT('n'));
    CHECK(ed->msg_error && strstr(ed->msg, "No list"));
    editor_free(ed);
}

static void test_grep_alone(void)
{
    SoapEditor *ed = editor_in(project("alone"));       /* the list is the only window */
    command(ed, "grep rerun");
    CHECK(layout_ws(&ed->layout)->npanes == 1);
    type(ed, "n");
    CHECK(in_list(ed, 2) && code(ed) && layout_ws(&ed->layout)->npanes == 2);
    editor_free(ed);
}

static void test_uses(void)
{
    char notes[1200], file[1200];
    const char *dir = project("uses");
    snprintf(notes, sizeof notes, "%s/notes.txt", dir);
    snprintf(file, sizeof file, "%s/new.c", dir);
    SoapEditor *ed = editor_in(notes);
    type(ed, "gr");                                     /* whole word, exact case */
    CHECK_STR(text_of(editor_buf(ed)),
              "uses of run\nnotes.txt  (1)\n     1  run it\nsrc/a.c  (2)\n     1  int run;\n"
              "     3    run();\n[3 matches in 2 files]");
    type(ed, "q");
    type(ed, "irun ");                                  /* edits that are not saved */
    keymap_handle(ed, KEY_ENTER);
    keymap_handle(ed, KEY_ESC);
    command(ed, "grep run it");
    CHECK(strstr(text_of(editor_buf(ed)), "     2  run it") != NULL);
    type(ed, "q");
    char line[1300];
    snprintf(line, sizeof line, "vs %s", file);         /* ...nor on the disk at all */
    command(ed, line);
    type(ed, "ibrandnew");
    keymap_handle(ed, KEY_ESC);
    type(ed, "gr");
    CHECK(strstr(text_of(editor_buf(ed)), "new.c  (1)\n     1  brandnew") != NULL);

    Buffer *list = editor_buf(ed);
    command(ed, "grep no such text");                   /* keeps the list */
    CHECK(ed->msg_error && strstr(ed->msg, "No match") && editor_buf(ed) == list);
    CHECK(list->query != NULL && !ed->grep);
    command(ed, "grep");
    CHECK(strstr(ed->msg, "Usage") != NULL);
    editor_free(ed);
}

static void test_grep_skips(void)
{
    char p[1200], to[1200], ign[1300];
    const char *dir = project("skips");
    snprintf(p, sizeof p, "%s/bin", dir);
    FILE *f = fopen(p, "wb");
    CHECK(f && fwrite("run\0run\n", 1, 8, f) == 8 && fclose(f) == 0);
    snprintf(p, sizeof p, "%s/big", dir);
    f = fopen(p, "wb");
    for (int i = 0; f && i < (4 << 20) / 16 + 1; i++)
        fputs("run run run run\n", f);
    CHECK(f && fclose(f) == 0);
    snprintf(p, sizeof p, "%s/link", dir);
    snprintf(to, sizeof to, "%s/src/a.c", dir);
    CHECK(symlink(to, p) == 0);
    SoapEditor *ed = editor_in(dir);
    command(ed, "grep rerun");
    CHECK(strstr(text_of(editor_buf(ed)), "[1 match in 1 file; 1 over 4 MiB not searched]"));
    editor_free(ed);

    dir = project("ignored");                           /* git: .gitignore counts */
    snprintf(ign, sizeof ign, "%s/.gitignore", dir);
    write_file(ign, "src/a.c\n# run\n");
    ed = editor_in(dir);
    char init[1300];
    snprintf(init, sizeof init, "run git init -q %s", dir);
    command(ed, init);
    command(ed, "grep run");
    const char *t = text_of(editor_buf(ed));
    CHECK(!strstr(t, "a.c  (") && strstr(t, ".gitignore  (1)") && strstr(t, "b.h  (1)"));
    editor_free(ed);
    CHECK(no_children());
}

/* With 0 ms each slice does one file. */
static void test_grep_slices(void)
{
    GrepQuery q;
    char notes[1200];
    snprintf(notes, sizeof notes, "%s/notes.txt", project("slices"));
    SoapEditor *ed = editor_in(notes);
    grep_parse(&q, "rerun");
    CHECK(grep_start(ed, &q, 0) == 0 && ed->grep && grep_timeout(ed) == 0);
    CHECK(in_list(ed, 0) && strstr(editor_buf(ed)->path, "33%"));
    while (ed->grep)
        grep_tick(ed);
    CHECK(strstr(text_of(editor_buf(ed)), "[1 match in 1 file]") && grep_timeout(ed) < 0);
    CHECK_STR(editor_buf(ed)->path, "*grep rerun*");

    grep_parse(&q, "run");
    CHECK(grep_start(ed, &q, 0) == 0 && ed->grep);
    keymap_handle(ed, CTRL_KEY('c'));
    CHECK(!ed->grep && strstr(text_of(editor_buf(ed)), "stopped after 1 of 3 files"));

    CHECK(grep_start(ed, &q, 0) == 0 && ed->grep);      /* its window is taken by :run */
    command(ed, "run echo x.c:1: hi");
    CHECK(!editor_buf(ed)->query && grep_tick(ed) == 0 && !ed->grep);
    CHECK(strstr(text_of(editor_buf(ed)), "rerun") == NULL);

    CHECK(grep_start(ed, &q, 0) == 0);                  /* ...or closed */
    type(ed, "q");
    CHECK(grep_tick(ed) == 0 && !ed->grep);
    CHECK(grep_start(ed, &q, 0) == 0);                  /* still running at the end */
    editor_free(ed);
}

static void test_make_steps(void)
{
    char p[1200];
    const char *dir = project("makes");
    snprintf(p, sizeof p, "%s/src/a.c", dir);
    SoapEditor *ed = editor_in(p);
    char text[] = "$ make\nsrc/a.c:2:5: error: x\nnoise\nnotes.txt:2: y\n[exit 2]";
    Buffer *list = editor_scratch(ed, BUF_OUTPUT, "*output*", text, strlen(text), dir);
    list->cur.row = 1;
    keymap_handle(ed, KEY_ALT('n'));
    CHECK(at(ed, "a.c", 1, 4));
    keymap_handle(ed, KEY_ALT('n'));
    CHECK(at(ed, "notes.txt", 1, 0) && strstr(ed->msg, "2 of 2"));
    type(ed, "x");                                      /* an unsaved edit is not dropped */
    keymap_handle(ed, KEY_ALT('p'));
    CHECK(ed->msg_error && strstr(ed->msg, "No write") && at(ed, "notes.txt", 1, 0));
    CHECK(list->result_row == 4);
    editor_free(ed);
}

static void test_grep_drawn(void)
{
    SoapEditor *ed = editor_in(project("drawn"));
    ed->screen_rows = 20;
    ed->screen_cols = 100;
    command(ed, "grep rerun");
    ABuf frame = { 0 };
    editor_scroll(ed);
    render_frame(ed, &frame);
    ab_append(&frame, "", 1);
    CHECK(strstr(frame.data, "▸") != NULL);
    char hit[128];
    snprintf(hit, sizeof hit, "%srerun", ed->theme->search);
    CHECK(strstr(frame.data, hit) != NULL);
    ab_free(&frame);
    editor_free(ed);
}

void run_grep_tests(void)
{
    puts("grep:");
    RUN(test_grep_find);
    RUN(test_grep_files_and_rows);
    RUN(test_grep_steps);
    RUN(test_grep_alone);
    RUN(test_uses);
    RUN(test_grep_skips);
    RUN(test_grep_slices);
    RUN(test_make_steps);
    RUN(test_grep_drawn);
}
