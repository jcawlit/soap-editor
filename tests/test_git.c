/* test_git.c — git in the sidebar and files changing on disk: the status
 * parser, marks, diff lines, background jobs, reload / :w protection, and a
 * live run against a real repository (skipped without git). */
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "actions.h"
#include "commands.h"
#include "editor.h"
#include "editor_git.h"
#include "editor_refresh.h"
#include "git.h"
#include "keymap.h"
#include "render.h"
#include "runner.h"
#include "syntax.h"
#include "term.h"
#include "test.h"

static void done(SoapEditor *ed)
{
    command(ed, "qa!");
    editor_free(ed);
}

/* ---- parsing (pure) ---------------------------------------------------------------- */

/* A status from records separated by '\n' (git uses NUL). */
static GitStatus status_of(const char *records)
{
    GitStatus s = { 0 };
    size_t n = strlen(records);
    char *t = strdup(records);
    for (size_t i = 0; t && i < n; i++)
        if (t[i] == '\n')
            t[i] = '\0';
    CHECK(t && git_parse_status(&s, t, n) == 0);
    return s;
}

#define H " N... 100644 100644 100644 aaaa bbbb "

static void test_git_parse(void)
{
    GitStatus s = status_of("# branch.oid fea3bb54bb96\n# branch.head main\n"
                            "# branch.upstream origin/main\n# branch.ab +2 -1\n"
                            "2 R." H "R100 src/new name.c\nsrc/old.c\n"
                            "1 .M" H "src/a.c\n1 M." H "src/deep/b.c\n1 MM" H "both.c\n"
                            "u UU N... 1 2 3 4 a b c clash.c\n"
                            "? fresh/\n? note.txt\n! build/\n! src/a.o\n"
                            "1 .M" H "cut-sho"); /* no terminator: dropped */
    CHECK_STR(s.branch, "main");
    CHECK(s.ahead == 2 && s.behind == 1 && !s.unborn);
    CHECK(s.changes.n == 7 && s.ignored.n == 2);
    CHECK_STR(s.changes.items[0].path, "both.c"); /* sorted */
    CHECK_STR(s.changes.items[6].path, "src/new name.c");
    CHECK_STR(s.changes.items[6].orig, "src/old.c");

    CHECK(git_mark(&s, "both.c", 0) == GIT_MODIFIED);
    CHECK(git_mark(&s, "src/new name.c", 0) == GIT_STAGED);
    CHECK(git_mark(&s, "src/a.c", 0) == GIT_MODIFIED);
    CHECK(git_mark(&s, "src/a", 0) == GIT_CLEAN);          /* not a prefix match */
    CHECK(git_mark(&s, "clash.c", 0) == GIT_CONFLICT);
    CHECK(git_mark(&s, "note.txt", 0) == GIT_UNTRACKED);
    CHECK(git_mark(&s, "fresh/in/side.c", 0) == GIT_UNTRACKED);
    CHECK(git_mark(&s, "fresh", 1) == GIT_UNTRACKED);
    CHECK(git_mark(&s, "build", 1) == GIT_IGNORED);
    CHECK(git_mark(&s, "build/x.o", 0) == GIT_IGNORED);
    CHECK(git_mark(&s, "src/a.o", 0) == GIT_IGNORED);
    CHECK(git_mark(&s, "src", 1) == GIT_MODIFIED);         /* the strongest inside */
    CHECK(git_mark(&s, "src/deep", 1) == GIT_STAGED);
    CHECK(git_mark(&s, "sr", 1) == GIT_CLEAN);
    CHECK(git_mark(&s, "clean.c", 0) == GIT_CLEAN);
    git_status_free(&s);

    s = status_of("# branch.oid a1b2c3d4e5f6\n# branch.head (detached)\n");
    CHECK_STR(s.branch, "(a1b2c3d)");
    CHECK(s.changes.n == 0);
    git_status_free(&s);
    s = status_of("# branch.oid (initial)\n# branch.head main\n9 odd\n1 \n2 R." H "R1 x\n");
    CHECK(s.unborn && s.changes.n == 1);                   /* odd records are skipped */
    git_status_free(&s);
}

static void test_git_diff_lines(void)
{
    Buffer *b = buf_from("diff --git a/x.c b/x.c\nindex 1..2 100644\n--- a/x.c\n+++ b/x.c\n"
                         "@@ -1,3 +1,4 @@\n one\n-two\n+TWO\n+++ b/fake\n three\n"
                         "@@ -20,2 +21,2 @@ int f(void)\n a\n+b\n"
                         "diff --git a/gone b/gone\n--- a/gone\n+++ /dev/null\n@@ -1 +0,0 @@\n-x");
    char path[64];
    size_t line;
    CHECK(git_diff_target(b, 0, path, sizeof path, &line) && line == 1);
    CHECK_STR(path, "x.c");
    CHECK(git_diff_target(b, 5, path, sizeof path, &line) && line == 1);
    CHECK(git_diff_target(b, 6, path, sizeof path, &line) && line == 2);  /* removed */
    CHECK(git_diff_target(b, 7, path, sizeof path, &line) && line == 2);
    CHECK(git_diff_target(b, 9, path, sizeof path, &line) && line == 4);
    CHECK_STR(path, "x.c");                                /* "+++ b/fake" is text here */
    CHECK(git_diff_target(b, 10, path, sizeof path, &line) && line == 21);
    CHECK(git_diff_target(b, 12, path, sizeof path, &line) && line == 22);
    CHECK(!git_diff_target(b, 17, path, sizeof path, &line));
    buffer_free(b);

    const SyntaxDef *d = syntax_named("diff");
    unsigned char t[8];
    CHECK(d && d == syntax_for_path("fix.patch"));
    syntax_tokenize_line(d, "+int x", 6, 0, t);
    CHECK(t[0] == TOK_ADD && t[5] == TOK_ADD);
    syntax_tokenize_line(d, "-int x", 6, 0, t);
    CHECK(t[0] == TOK_DEL);
    syntax_tokenize_line(d, "+++ b/x", 7, 0, t);
    CHECK(t[0] == TOK_COMMENT);
    syntax_tokenize_line(d, " int x", 6, 0, t);
    CHECK(t[3] == TOK_NORMAL);
}

/* ---- background jobs ------------------------------------------------------------------ */

static void test_runner_job(void)
{
    RunnerJob j = { 0 };
    char *argv[] = { "sh", "-c", "echo hi; echo noise >&2; exit 3", NULL };
    CHECK(runner_start(&j, argv, NULL, NULL) == 0);
    for (int i = 0; i < 100 && j.pid; i++) {
        struct pollfd p = { .fd = j.fd, .events = POLLIN };
        poll(&p, 1, 100);
        runner_job_pump(&j);
    }
    CHECK(j.pid == 0 && j.exit_code == 3);
    CHECK_STR(j.out, "hi\n");
    runner_job_stop(&j);
    char *slow[] = { "sleep", "30", NULL };
    CHECK(runner_start(&j, slow, NULL, NULL) == 0);
    CHECK(runner_job_pump(&j) == 0);                       /* does not block */
    runner_job_stop(&j);                                   /* kills and reaps it */
    CHECK(j.pid == 0 && j.out == NULL);
}

/* ---- files changing on disk -------------------------------------------------------------- */

static void test_disk_changes(void)
{
    const char *f = tmp_path("disk.txt");
    char path[1024], cmd[1100];
    snprintf(path, sizeof path, "%s", f);
    write_file(path, "one\ntwo\nthree\n");
    SoapEditor *ed = editor_in(path);
    Buffer *b = editor_buf(ed);
    CHECK(!editor_check_disk(ed));

    type(ed, "jj");                                        /* unmodified: follows the disk */
    write_file(path, "ONE\ntwo, longer\n");
    CHECK(editor_check_disk(ed));
    CHECK_STR(text_of(b), "ONE\ntwo, longer");
    CHECK(!b->dirty && b->cur.row == 1 && strstr(ed->msg, "reloaded"));
    type(ed, "u");                                         /* and undo has the old text */
    CHECK_STR(text_of(b), "one\ntwo\nthree");
    CHECK(b->dirty);

    write_file(path, "theirs, changed again\n");           /* edited: kept, :w refuses */
    CHECK(editor_check_disk(ed) && ed->msg_error);
    CHECK(!editor_check_disk(ed));                         /* said once */
    CHECK(commands_execute(ed, "w") < 0);
    CHECK(strstr(ed->msg, "changed on disk") != NULL);
    CHECK(commands_execute(ed, "wa") < 0);
    CHECK(commands_execute(ed, "wq") < 0 && !ed->quit);
    CHECK_STR(read_file(path), "theirs, changed again\n");
    command(ed, "w!");
    CHECK_STR(read_file(path), "one\ntwo\nthree\n");
    CHECK(!b->dirty && !editor_check_disk(ed));
    type(ed, "ggx");
    command(ed, "w");                                      /* our own save is no change */
    CHECK_STR(read_file(path), "ne\ntwo\nthree\n");

    type(ed, "x");                                         /* :e! drops the edits */
    command(ed, "e!");
    CHECK_STR(text_of(b), "ne\ntwo\nthree");
    CHECK(!b->dirty);
    type(ed, "x");
    snprintf(cmd, sizeof cmd, "e! %s", path);
    command(ed, cmd);
    CHECK_STR(text_of(b), "ne\ntwo\nthree");

    unlink(path);                                          /* gone: :w writes it again */
    CHECK(editor_check_disk(ed) && strstr(ed->msg, "no longer exists"));
    CHECK(!editor_check_disk(ed));
    command(ed, "w");
    CHECK_STR(read_file(path), "ne\ntwo\nthree\n");
    done(ed);

    ed = editor_in(tmp_path("disk-new.txt"));              /* someone else made it first */
    type(ed, "imine");
    keymap_handle(ed, KEY_ESC);
    write_file(tmp_path("disk-new.txt"), "theirs\n");
    CHECK(commands_execute(ed, "w") < 0);
    CHECK_STR(read_file(tmp_path("disk-new.txt")), "theirs\n");
    done(ed);
}

/* What the event loop does, until git has answered. */
static void settle(SoapEditor *ed)
{
    editor_refresh_soon(ed);
    editor_refresh_tick(ed);
    for (int i = 0; i < 100 && editor_refresh_fd(ed) >= 0; i++) {
        struct pollfd p = { .fd = editor_refresh_fd(ed), .events = POLLIN };
        poll(&p, 1, 100);
        editor_refresh_pump(ed);
    }
}

static void test_refresh_timing(void)
{
    SoapEditor *ed = editor_in(tmp_path("src"));
    CHECK(editor_refresh_timeout(ed) == 0);                /* due at start */
    size_t before = ed->tree.nvisible;
    write_file(tmp_path("src/appeared.c"), "x\n");
    CHECK(editor_refresh_tick(ed) && ed->tree.nvisible == before + 1);
    CHECK(editor_refresh_timeout(ed) == -1);               /* idle: sleep for good */
    CHECK(!editor_refresh_tick(ed));
    editor_refresh_later(ed);
    int t = editor_refresh_timeout(ed);
    CHECK(t > 1000 && t <= 2000);                          /* rate-limited */
    editor_refresh_later(ed);
    CHECK(editor_refresh_timeout(ed) <= t);                /* more output: not postponed */
    editor_refresh_soon(ed);
    CHECK(editor_refresh_timeout(ed) == 0);
    unlink(tmp_path("src/appeared.c"));
    editor_refresh_tick(ed);
    CHECK(ed->tree.nvisible == before);
    settle(ed);
    type(ed, "c");                                         /* a .git that is no repository */
    CHECK(!ed->git.show_changes && ed->msg_error);
    done(ed);
}

/* ---- a real repository -------------------------------------------------------------------- */

static int sh(const char *script)
{
    char *argv[] = { "sh", "-c", (char *)script, NULL }, *out;
    size_t len;
    int code;
    if (runner_capture(argv, NULL, NULL, NULL, NULL, &out, &len, &code) < 0)
        return -1;
    free(out);
    return code;
}

static void pick(SoapEditor *ed, const char *name) /* select a row of the sidebar */
{
    for (size_t i = 0; i < ed->git.st.changes.n; i++)
        if (ed->git.show_changes && strcmp(ed->git.st.changes.items[i].path, name) == 0)
            ed->git.sel = i;
    for (size_t i = 0; i < ed->tree.nvisible; i++)
        if (!ed->git.show_changes && strcmp(ed->tree.visible[i]->name, name) == 0)
            ed->tree.sel = i;
}

static const char *screen(SoapEditor *ed) /* static storage, colours included */
{
    static ABuf ab;
    static char text[200000];
    editor_scroll(ed);
    render_frame(ed, &ab);
    snprintf(text, sizeof text, "%.*s", (int)ab.len, ab.data);
    ab_free(&ab);
    ab = (ABuf){ 0 };
    return text;
}

static char xy(const SoapEditor *ed, const char *path, int which)
{
    for (size_t i = 0; i < ed->git.st.changes.n; i++)
        if (strcmp(ed->git.st.changes.items[i].path, path) == 0)
            return which ? ed->git.st.changes.items[i].y : ed->git.st.changes.items[i].x;
    return 0;
}

static void test_git_live(void)
{
    char dir[1024], cwd[1024];
    if (sh("git --version") != 0) {
        printf("(no git: skipped) ");
        return;
    }
    snprintf(dir, sizeof dir, "%s", tmp_path("repo"));
    mkdir(dir, 0755);
    CHECK(getcwd(cwd, sizeof cwd) != NULL && chdir(dir) == 0);
    CHECK(sh("git init -q . && git config user.name t && git config user.email t@t") == 0);
    CHECK(sh("mkdir src sub && echo a > src/a.c && echo b > 'sub/b b.c' && echo r > r.txt &&"
             "echo '*.o' > .gitignore") == 0);

    SoapEditor *ed = editor_in(".");                       /* no commit yet */
    settle(ed);
    CHECK(ed->git.ok && ed->git.st.unborn && ed->git.st.changes.n == 4);
    pick(ed, "r.txt");
    type(ed, "s");
    settle(ed);
    CHECK(xy(ed, "r.txt", 0) == 'A');
    type(ed, "v");                                         /* diff without a HEAD */
    CHECK(editor_buf(ed) && editor_buf(ed)->kind == BUF_DIFF);
    type(ed, "s");
    settle(ed);
    CHECK(xy(ed, "r.txt", 0) == '?');
    done(ed);

    CHECK(sh("git checkout -q -b work && git add . && git commit -qm one") == 0);
    CHECK(sh("printf 'a\\nnew\\n' > src/a.c && echo o > src/x.o && rm 'sub/b b.c' &&"
             "mkdir fresh && echo n > fresh/n.txt && git mv r.txt moved.txt") == 0);
    ed = editor_in(".");
    settle(ed);
    CHECK_STR(ed->git.st.branch, "work");
    CHECK(ed->git.st.changes.n == 4);
    const char *s = screen(ed);
    CHECK(strstr(s, "work") && strstr(s, "●4"));
    CHECK(git_panel_mark(ed, ed->tree.root.path, 1) == GIT_CLEAN); /* the top has no mark */

    type(ed, "c");                                         /* the list of changes */
    CHECK(ed->git.show_changes);
    s = screen(ed);
    CHECK(strstr(s, "moved.txt") && strstr(s, "src/a.c") && strstr(s, "sub/b b.c"));
    pick(ed, "src/a.c");
    type(ed, "s");
    settle(ed);
    CHECK(xy(ed, "src/a.c", 0) == 'M' && xy(ed, "src/a.c", 1) == '.');
    CHECK_STR(git_panel_selected(ed)->path, "src/a.c");    /* the selection stays */
    type(ed, "s");
    settle(ed);
    CHECK(xy(ed, "src/a.c", 0) == '.' && xy(ed, "src/a.c", 1) == 'M');

    type(ed, "v");                                         /* shown, focus stays here */
    Buffer *d = editor_buf(ed);
    CHECK(ed->mode == MODE_TREE && d && d->kind == BUF_DIFF);
    CHECK(strstr(text_of(d), "\n+new") != NULL);
    type(ed, "v");                                         /* again: into it */
    CHECK(ed->mode == MODE_NORMAL);
    d->cur.row = d->nlines - 1;
    while (d->cur.row && d->lines[d->cur.row].s[0] != '+')
        d->cur.row--;
    keymap_handle(ed, KEY_ENTER);                          /* the file, at that line */
    CHECK(strstr(editor_buf(ed)->path, "src/a.c") && editor_buf(ed)->cur.row == 1);

    editor_set_mode(ed, MODE_TREE);
    pick(ed, "sub/b b.c");                                 /* deleted: stage, unstage, diff */
    type(ed, "s");
    settle(ed);
    CHECK(xy(ed, "sub/b b.c", 0) == 'D');
    type(ed, "s");
    settle(ed);
    CHECK(xy(ed, "sub/b b.c", 1) == 'D');
    keymap_handle(ed, KEY_ENTER);
    CHECK(strstr(text_of(editor_buf(ed)), "-b") != NULL);
    pick(ed, "moved.txt");                                 /* a rename is undone whole */
    type(ed, "v");
    CHECK(strstr(text_of(editor_buf(ed)), "rename from r.txt") != NULL);
    type(ed, "s");
    settle(ed);
    CHECK(xy(ed, "moved.txt", 0) == '?' && xy(ed, "r.txt", 1) == 'D');
    pick(ed, "fresh/");                                    /* a new folder: to the tree */
    keymap_handle(ed, KEY_ENTER);
    CHECK(!ed->git.show_changes);
    CHECK_STR(tree_selected(&ed->tree)->name, "fresh");
    keymap_handle(ed, KEY_ENTER);
    pick(ed, "n.txt");
    type(ed, "v");                                         /* a new file: all added */
    CHECK(strstr(text_of(editor_buf(ed)), "\n+n") != NULL);

    CHECK(sh("git checkout -q -f && git clean -qfd && printf 'a\\nother\\n' > src/a.c &&"
             "git commit -qam two && git checkout -q -b side HEAD~1 &&"
             "printf 'a\\nside\\n' > src/a.c && git commit -qam three") == 0);
    settle(ed);                                            /* the open file followed git */
    command(ed, "e src/a.c");
    CHECK_STR(text_of(editor_buf(ed)), "a\nside");
    CHECK_STR(ed->git.st.branch, "side");
    CHECK(sh("git merge -q work") != 0);                   /* a conflict */
    settle(ed);
    editor_set_mode(ed, MODE_TREE);
    type(ed, "c");
    pick(ed, "src/a.c");
    type(ed, "s");
    CHECK(ed->msg_error && strstr(ed->msg, "conflict markers"));
    CHECK(strstr(screen(ed), "src/a.c") != NULL);
    write_file("src/a.c", "a\nmerged\n");
    type(ed, "s");
    settle(ed);
    CHECK(xy(ed, "src/a.c", 0) == 'M');
    done(ed);
    CHECK(chdir(cwd) == 0);
}

void run_git_tests(void)
{
    RUN(test_git_parse);
    RUN(test_git_diff_lines);
    RUN(test_runner_job);
    RUN(test_disk_changes);
    RUN(test_refresh_timing);
    RUN(test_git_live);
}
