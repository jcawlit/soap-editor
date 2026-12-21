/* test_vibe.c — :vibe's windows and docs, the Alt keys that work while typing
 * in a terminal, and the fading of windows without focus. */
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "editor.h"
#include "editor_term.h"
#include "keymap.h"
#include "render.h"
#include "term.h"
#include "test.h"
#include "vibe.h"

static char g_dir[600];

static const char *at(const char *name)
{
    static char path[2][800];
    static int i;
    i = !i;
    snprintf(path[i], sizeof path[i], "%s/%s", g_dir, name);
    return path[i];
}

/* Write a doc as if `age` seconds ago. */
static void doc(const char *name, const char *text, long age)
{
    struct timespec t[2];
    write_file(at(name), text);
    clock_gettime(CLOCK_REALTIME, &t[0]);
    t[0].tv_sec -= age;
    t[1] = t[0];
    CHECK(utimensat(AT_FDCWD, at(name), t, 0) == 0);
}

static SoapEditor *project(const char *name)
{
    snprintf(g_dir, sizeof g_dir, "%s", tmp_path(name));
    CHECK(mkdir(g_dir, 0755) == 0 && mkdir(at("docs"), 0755) == 0);
    doc("README.md", "# readme\n", 300);
    doc("docs/plan.md", "# plan\n", 200);
    doc("prog.c", "int x;\n", 100);
    SoapEditor *ed = editor_in(g_dir);
    ed->screen_rows = 40;
    ed->screen_cols = 160;
    return ed;
}

static void alt(SoapEditor *ed, int c) { keymap_handle(ed, KEY_ALT_BASE + c); }
static Workspace *ws(const SoapEditor *ed) { return layout_ws(&ed->layout); }
static const char *shown(const SoapEditor *ed, size_t pane)
{
    const Buffer *b = ws(ed)->panes[pane].view.buf;
    const char *slash = b ? strrchr(b->path, '/') : NULL;
    return slash ? slash + 1 : "";
}

static int says(const SoapEditor *ed, TermPane *tp, const char *text)
{
    (void)ed;
    for (int i = 0; i < 300; i++) {
        size_t len;
        termpane_pump(tp);
        char *all = editor_term_text(tp, &len);
        int found = all && strstr(all, text) != NULL;
        free(all);
        if (found)
            return 1;
        poll(NULL, 0, 10);
    }
    return 0;
}

static void test_vibe_windows(void)
{
    SoapEditor *ed = project("vibe1");
    command(ed, "vibe echo agent_$((40+2))");
    CHECK(ed->layout.nws == 1 && ws(ed)->npanes == 2);  /* clean 2-pane cockpit */
    CHECK_STR(ws(ed)->name, "vibe");
    CHECK(ws(ed)->active == 0 && ed->mode == MODE_TERM && !ed->sidebar_visible);
    CHECK(says(ed, editor_term(ed), "agent_42"));
    CHECK_STR(shown(ed, 1), "plan.md");                 /* the doc changed last */
    alt(ed, 'g');                                       /* Alt+g toggles agent <-> spotlight */
    CHECK(ws(ed)->active == 1 && ed->mode == MODE_NORMAL);
    alt(ed, 'g');
    CHECK(ws(ed)->active == 0 && ed->mode == MODE_TERM);
    alt(ed, 'l');
    CHECK(ws(ed)->active == 1 && ed->mode == MODE_NORMAL);
    alt(ed, 'h');
    CHECK(ws(ed)->active == 0 && ed->mode == MODE_NORMAL);
    command(ed, "qa!");
    editor_free(ed);

    ed = project("vibe2");
    ed->screen_cols = 80;
    command(ed, "e prog.c");
    command(ed, "vibe true");
    CHECK(ed->layout.nws == 2 && ws(ed)->zoom);         /* too narrow for two side-by-side */
    editor_free(ed);
    CHECK(no_children());
}

static void test_vibe_folder(void)
{
    SoapEditor *ed = project("vibe9");
    char want[4096], cmd[1000];
    CHECK(mkdir(at("my app"), 0755) == 0 && mkdir(at("claude"), 0755) == 0 &&
          mkdir(at("my app/doc"), 0755) == 0);
    doc("my app/PLAN.md", "# its plan\n", 10);
    doc("myth.c", "int x;\n", 10);

    command(ed, "vibe nowhere/ true");                  /* nothing is opened */
    CHECK(ed->msg_error && strstr(ed->msg, "nowhere/") && ws(ed)->npanes == 1);
    command(ed, "vibe ./prog.x");
    CHECK(ed->msg_error && ws(ed)->npanes == 1);

    snprintf(cmd, sizeof cmd, "e %s", at("prog.c"));    /* paths are relative to its folder */
    command(ed, cmd);
    keymap_handle(ed, ':');
    type(ed, "vibe my");
    keymap_handle(ed, KEY_TAB);                         /* only folders: not myth.c */
    CHECK_STR(ed->prompt, "vibe my app/");
    keymap_handle(ed, KEY_TAB);                         /* and into it */
    CHECK_STR(ed->prompt, "vibe my app/doc/");
    for (int i = 0; i < 4; i++)
        keymap_handle(ed, KEY_BACKSPACE);
    type(ed, " echo in_$(basename \"$PWD\")_$((40+2))");
    keymap_handle(ed, KEY_ENTER);
    CHECK(ed->layout.nws == 2 && ws(ed)->npanes == 2 && ed->mode == MODE_TERM);
    CHECK_STR(ws(ed)->name, "my app");
    CHECK(realpath(at("my app"), want) != NULL);
    CHECK_STR(ws(ed)->root, want);
    CHECK(says(ed, editor_term(ed), "in_my app_42"));   /* the agent runs there... */
    CHECK_STR(shown(ed, 1), "PLAN.md");                 /* ...with its docs */
    alt(ed, '1');
    CHECK(ws(ed)->root == NULL);                        /* this one stays where it was */

    setenv("SOAP_AGENT", "true", 1);
    command(ed, "vibe claude/");                        /* the folder, with your agent */
    CHECK_STR(ws(ed)->name, "claude");
    CHECK(strcmp(editor_term(ed)->name, "true") == 0);
    unsetenv("SOAP_AGENT");
    alt(ed, '1');
    command(ed, "vibe claude --version");               /* the agent, not the folder */
    CHECK(ed->layout.nws == 4 && ws(ed)->root == NULL);
    CHECK_STR(ws(ed)->name, "vibe");
    CHECK_STR(editor_term(ed)->name, "claude");
    alt(ed, '1');
    snprintf(cmd, sizeof cmd, "vibe %s true", at("docs")); /* a full path */
    command(ed, cmd);
    CHECK_STR(ws(ed)->name, "docs");
    editor_free(ed);
    CHECK(no_children());
}

static void test_vibe_docs_follow(void)
{
    SoapEditor *ed = project("vibe3");
    command(ed, "vibe true");
    CHECK(vibe_tick(ed) == 0);                          /* nothing new */
    doc("ARCH.md", "# arch\n", 90);
    ed->msg[0] = '\0';
    CHECK(vibe_tick(ed) == 1);
    CHECK_STR(shown(ed, 1), "ARCH.md");
    CHECK(ws(ed)->active == 0 && ed->mode == MODE_TERM && strstr(ed->msg, "ARCH.md was written"));
    doc("prog.c", "int y;\n", 80);
    CHECK(vibe_tick(ed) == 0);
    doc("ARCH.md", "# arch, longer\n", 70);             /* both: stay with the one you see */
    doc("README.md", "# readme, longer\n", 60);
    CHECK(vibe_tick(ed) == 0);
    CHECK_STR(shown(ed, 1), "ARCH.md");
    alt(ed, 'l');                                       /* reading: it is not taken away */
    doc("docs/plan.md", "# plan, longer\n", 50);
    CHECK(vibe_tick(ed) == 1);
    CHECK_STR(shown(ed, 1), "ARCH.md");
    type(ed, "ix");                                     /* nor are your edits */
    keymap_handle(ed, KEY_ESC);
    alt(ed, 'h');
    doc("README.md", "# readme, again\n", 40);
    vibe_tick(ed);
    CHECK_STR(shown(ed, 1), "ARCH.md");
    editor_free(ed);
}

static void test_docs_key(void)
{
    SoapEditor *ed = project("vibe4");
    command(ed, "vibe true");
    alt(ed, 'm');
    CHECK(ed->mode == MODE_FIND && ed->find.nhits == 2); /* not prog.c */
    CHECK_STR(ed->find.files.path[ed->find.hits[0].file], "docs/plan.md");
    keymap_handle(ed, KEY_ESC);
    CHECK(ed->mode == MODE_TERM && ws(ed)->active == 0);
    alt(ed, 'm');
    type(ed, "read");
    keymap_handle(ed, KEY_ENTER);
    CHECK(ws(ed)->active == 1 && ed->mode == MODE_NORMAL);
    CHECK_STR(shown(ed, 1), "README.md");
    alt(ed, 'h');
    CHECK(ed->mode == MODE_NORMAL);
    editor_free(ed);
}

static void test_keys_in_terminal(void)
{
    SoapEditor *ed = project("vibe5");
    keymap_handle(ed, CTRL_KEY('t'));
    CHECK(ed->mode == MODE_TERM);
    alt(ed, 'e');
    CHECK(ed->mode == MODE_NORMAL);
    alt(ed, 'e');
    CHECK(ed->mode == MODE_TERM);
    alt(ed, ';');
    CHECK(ed->mode == MODE_COMMAND);
    keymap_handle(ed, KEY_ESC);
    CHECK(ed->mode == MODE_TERM);
    alt(ed, ';');
    type(ed, "ws new two");
    keymap_handle(ed, KEY_ENTER);
    CHECK(ed->layout.active == 1 && ed->mode == MODE_NORMAL);
    alt(ed, 'u');
    CHECK(ed->layout.active == 0 && ed->mode == MODE_NORMAL);
    alt(ed, 'i');
    CHECK(ed->layout.active == 1);
    alt(ed, 'i');                                       /* round again */
    CHECK(ed->layout.active == 0 && ed->mode == MODE_NORMAL);
    alt(ed, ';');
    type(ed, "e prog.c");
    keymap_handle(ed, KEY_ENTER);
    CHECK(ed->mode == MODE_NORMAL && editor_buf(ed)->kind == BUF_FILE);
    type(ed, "iab");
    alt(ed, 'e');
    CHECK(ed->mode == MODE_NORMAL && editor_buf(ed)->cur.col == 1);
    type(ed, "i");
    alt(ed, ';');
    keymap_handle(ed, KEY_ESC);
    CHECK(ed->mode == MODE_NORMAL);
    editor_free(ed);
}

static void test_fade(void)
{
    Theme th = *theme_warm();
    ABuf ab = { 0 };
    th.term_bg = 0x000000;
    th.fade = 50;
    ab_puts(&ab, "\x1b[0;38;2;200;100;9m");
    size_t from = ab.len;
    ab_puts(&ab, "\x1b[0;1;38;2;200;100;9;48;2;0;0;0m38;2;200 text\x1b[0;7mx");
    render_fade(&ab, from, &th);
    ab_append(&ab, "", 1);
    CHECK_STR(ab.data, "\x1b[0;38;2;200;100;9m"
                       "\x1b[0;1;38;2;100;50;5;48;2;0;0;0m38;2;200 text\x1b[0;7mx");
    ab_free(&ab);
}

void run_vibe_tests(void)
{
    RUN(test_vibe_windows);
    RUN(test_vibe_folder);
    RUN(test_vibe_docs_follow);
    RUN(test_docs_key);
    RUN(test_keys_in_terminal);
    RUN(test_fade);
}
