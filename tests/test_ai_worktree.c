/* test_ai_worktree.c — the AI's own copy of a project: opening, landing,
 * dropping and finding it again. With real git repositories. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"
#include "editor_refresh.h"
#include "term.h"
#include "test.h"
#include "test_ai_help.h"

static const char *str(const AiStrBuf *b) { return ai_strbuf_str(b); }

static const char *repo_git(const char *a, const char *b, const char *c)
{
    return git_says(tmp_path("repo"), a, b, c);
}

/* A worktree of the project in tmp_path(where). */
static AiWorktree open_at(const char *where)
{
    AiWorktree w;
    AiStrBuf why = { 0 };
    char *root = realpath(tmp_path(where), NULL);
    char links[2][64] = { "node_modules", "nothing" };
    CHECK(ai_worktree_open(&w, root, "fix\nit", links, 2, &why) == 0);
    CHECK_STR(str(&why), "");
    ai_strbuf_free(&why);
    free(root);
    return w;
}

static const char *in(const AiWorktree *w, const char *name) /* a path in it */
{
    static char p[3][1200];
    static int i;
    i = (i + 1) % 3;
    snprintf(p[i], sizeof p[i], "%s/%s", w->path, name);
    return p[i];
}

static AiChanges changes(AiWorktree *w)
{
    AiChanges cs;
    AiStrBuf why = { 0 };
    CHECK(ai_changes_read(w, &cs, &why) == 0);
    CHECK_STR(str(&why), "");
    ai_strbuf_free(&why);
    return cs;
}

static size_t count_changes(AiWorktree *w)
{
    AiChanges cs = changes(w);
    size_t n = cs.n;
    ai_changes_free(&cs);
    return n;
}

static int there(const char *path)
{
    struct stat st;
    return lstat(path, &st) == 0;
}

static void drop(AiWorktree *w)
{
    char path[1024], ini[1024];
    AiStrBuf why = { 0 };
    snprintf(path, sizeof path, "%s", w->path);
    snprintf(ini, sizeof ini, "%s", w->manifest);
    CHECK(ai_worktree_drop(w, &why) == 0 && !there(path) && !there(ini) && w->kind == AI_WT_NONE);
    CHECK(!has(repo_git("worktree", "list", NULL), path));
    ai_strbuf_free(&why);
}

/* ---- opening ------------------------------------------------------------------------------ */

static void test_worktree_clean(void)
{
    make_repo();
    mkdir(IN_REPO("node_modules"), 0700);
    write_file(IN_REPO("node_modules/m.js"), "m\n");
    write_file(IN_REPO("notes.txt"), "untracked\n");
    AiWorktree w = open_at("repo");
    struct stat st;
    CHECK(w.kind == AI_WT_GIT && !w.dirty && strcmp(str(&w.base), repo_git("rev-parse", "HEAD", NULL)) == 0);
    CHECK(has(w.path, "/.cache/soap/wt/") && has(w.path, "-builder") && strcmp(w.path, w.root) == 0);
    CHECK(stat(w.path, &st) == 0 && stat(w.manifest, &st) == 0 && (st.st_mode & 0777) == 0600);
    CHECK(has(read_file(w.manifest), "agent    = builder\n") && has(read_file(w.manifest), "title    = fix it\n"));
    CHECK_STR(read_file(in(&w, "code.c")), TEN);
    CHECK(!there(in(&w, "notes.txt")) && strcmp(str(&w.missing), "notes.txt") == 0);
    CHECK_STR(read_file(in(&w, "node_modules/m.js")), "m\n");       /* a link, and no change */
    CHECK(lstat(in(&w, "node_modules"), &st) == 0 && S_ISLNK(st.st_mode) && !there(in(&w, "nothing")));
    CHECK(count_changes(&w) == 0);
    CHECK_STR(repo_git("status", "--porcelain", NULL), "?? notes.txt");
    drop(&w);
    CHECK_STR(read_file(IN_REPO("node_modules/m.js")), "m\n");      /* not through the link */
}

static void test_worktree_dirty(void)
{
    make_repo();
    write_file(IN_REPO("code.c"), "mine\n" TEN);
    write_file(IN_REPO("other.c"), "x\nstaged\n");
    repo_git("add", "other.c", NULL);
    char before[500];
    snprintf(before, sizeof before, "%s", repo_git("status", "--porcelain", NULL));
    AiWorktree w = open_at("repo");
    CHECK(w.dirty && strcmp(str(&w.base), repo_git("rev-parse", "HEAD", NULL)) != 0);
    CHECK_STR(read_file(in(&w, "code.c")), "mine\n" TEN);           /* it starts from there */
    CHECK_STR(read_file(in(&w, "other.c")), "x\nstaged\n");
    CHECK(count_changes(&w) == 0 && !has(repo_git("stash", "list", NULL), "stash"));
    CHECK_STR(repo_git("status", "--porcelain", NULL), before);
    drop(&w);
    CHECK_STR(read_file(IN_REPO("code.c")), "mine\n" TEN);
}

/* soap was started in a folder of the repository: that is the project. */
static void test_worktree_subfolder(void)
{
    make_repo();
    AiWorktree w = open_at("repo/sub");
    CHECK(has(w.root, "-builder/sub") && has(w.top, "/repo"));
    write_file(in(&w, "sub/in.c"), "changed\n");
    AiChanges cs = changes(&w);
    CHECK(cs.n == 1 && strcmp(cs.c[0].path, "sub/in.c") == 0 && strcmp(str(&cs.c[0].base), "in\n") == 0);
    AiStrBuf names = { 0 }, why = { 0 };
    CHECK(ai_land_all(&w, &names, &why) == 0);
    CHECK_STR(read_file(IN_REPO("sub/in.c")), "changed\n");
    ai_changes_free(&cs);
    ai_strbuf_free(&names);
    ai_strbuf_free(&why);
    drop(&w);
}

static void test_worktree_none(void)
{
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", tmp_path("repo"));
    rm_rf(dir);
    mkdir(dir, 0700);
    AiWorktree w = open_at("repo");                                  /* no repository */
    CHECK(w.kind == AI_WT_SNAPSHOT && strcmp(w.path, w.top) == 0);
    ai_worktree_free(&w);
    repo_git("init", "-q", NULL);
    w = open_at("repo");                                             /* one without a commit */
    CHECK(w.kind == AI_WT_SNAPSHOT);
    ai_worktree_free(&w);

    make_repo();                                                     /* it cannot be made: say so */
    char bad[1024], *root = realpath(tmp_path("repo"), NULL);
    AiStrBuf why = { 0 };
    snprintf(bad, sizeof bad, "%s", tmp_path("a-file"));
    write_file(bad, "");
    setenv("XDG_CACHE_HOME", bad, 1);
    CHECK(ai_worktree_open(&w, root, "", NULL, 0, &why) < 0 && has(str(&why), "cannot make"));
    CHECK(w.kind == AI_WT_NONE);
    unsetenv("XDG_CACHE_HOME");
    ai_strbuf_free(&why);
    free(root);
}

/* ---- changes ------------------------------------------------------------------------------------ */

static void test_worktree_changes(void)
{
    make_repo();
    CHECK(symlink("code.c", IN_REPO("link")) == 0);
    repo_git("add", "-A", NULL);
    repo_git("commit", "-q", "-mlink");
    AiWorktree w = open_at("repo");
    write_file(in(&w, "new \"odd\" näme.c"), "n\n");
    write_file(in(&w, "two\nlines"), "n\n");
    write_file(in(&w, "bin"), "a");
    FILE *f = fopen(in(&w, "bin"), "wb");
    CHECK(f && fwrite("a\0b", 1, 3, f) == 3 && fclose(f) == 0);
    unlink(in(&w, "other.c"));
    unlink(in(&w, "link"));
    CHECK(symlink("other.c", in(&w, "link")) == 0);
    chmod(in(&w, "code.c"), 0755);
    mkdir(in(&w, "node_modules"), 0700);
    write_file(in(&w, "node_modules/x"), "ignored\n");
    AiChanges cs = changes(&w);
    CHECK(cs.n == 6);
    for (size_t i = 0; i < cs.n; i++) {
        const AiChange *c = &cs.c[i];
        if (strcmp(c->path, "new \"odd\" näme.c") == 0)
            CHECK(c->is_new && !c->opaque && strcmp(str(&c->now), "n\n") == 0);
        else if (strcmp(c->path, "two\nlines") == 0)
            CHECK(c->is_new && c->opaque);
        else if (strcmp(c->path, "bin") == 0)
            CHECK(c->is_new && c->opaque);
        else if (strcmp(c->path, "other.c") == 0)
            CHECK(c->gone && !c->is_new && strcmp(str(&c->base), "x\ny\n") == 0);
        else if (strcmp(c->path, "link") == 0)
            CHECK(c->opaque && !c->is_new);
        else
            CHECK(strcmp(c->path, "code.c") == 0 && strcmp(str(&c->base), str(&c->now)) == 0);
    }
    ai_changes_free(&cs);
    AiStrBuf names = { 0 }, why = { 0 };
    CHECK(ai_land_all(&w, &names, &why) == 0 && !why.len);
    CHECK(access(IN_REPO("code.c"), X_OK) == 0 && !there(IN_REPO("other.c")));
    CHECK_STR(read_file(IN_REPO("two\nlines")), "n\n");
    CHECK_STR(read_file(IN_REPO("new \"odd\" näme.c")), "n\n");
    ai_strbuf_free(&names);
    ai_strbuf_free(&why);
    drop(&w);
}

/* ---- landing ---------------------------------------------------------------------------------------- */

/* The user's index, staged changes and all, is the same bytes afterwards. */
static void test_worktree_land(void)
{
    make_repo();
    write_file(IN_REPO("other.c"), "x\nstaged\n");
    repo_git("add", "other.c", NULL);
    AiWorktree w = open_at("repo");
    char index[1000];
    snprintf(index, sizeof index, "%s", repo_git("ls-files", "-s", NULL));
    write_file(IN_REPO("code.c"), TEN "mine\n");                     /* the user goes on meanwhile */
    write_file(in(&w, "code.c"), "AI\n" TEN);
    write_file(in(&w, "new.c"), "new\n");
    count_changes(&w);
    AiStrBuf names = { 0 }, why = { 0 };
    CHECK(ai_land_all(&w, &names, &why) == 0 && !names.len && !why.len);
    CHECK_STR(read_file(IN_REPO("code.c")), "AI\n" TEN "mine\n");
    CHECK_STR(repo_git("status", "--porcelain", NULL), " M code.c\nM  other.c\n?? new.c");
    CHECK_STR(repo_git("ls-files", "-s", NULL), index);
    CHECK(!there(in(&w, ".index")) && !has(repo_git("stash", "list", NULL), "stash"));
    ai_strbuf_free(&names);
    ai_strbuf_free(&why);
    drop(&w);
}

static void test_worktree_land_conflict(void)
{
    make_repo();
    AiWorktree w = open_at("repo");
    write_file(in(&w, "code.c"), "AI\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n");
    write_file(in(&w, "other.c"), "AI\ny\n");
    write_file(IN_REPO("code.c"), "me\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n");
    count_changes(&w);
    AiStrBuf names = { 0 }, why = { 0 };
    CHECK(ai_land_all(&w, &names, &why) == 1 && strcmp(str(&names), "code.c") == 0);
    CHECK(has(read_file(IN_REPO("code.c")), "me\n=======\nAI\n"));
    CHECK_STR(read_file(IN_REPO("other.c")), "AI\ny\n");
    CHECK(w.kind == AI_WT_GIT && there(w.path));                     /* kept */

    make_repo();                                                     /* a new file is in the way */
    AiWorktree v = open_at("repo");
    write_file(in(&v, "new.c"), "AI\n");
    write_file(IN_REPO("new.c"), "mine\n");
    count_changes(&v);
    ai_strbuf_clear(&names);
    CHECK(ai_land_all(&v, &names, &why) == -1 && has(str(&why), "new.c") && !names.len);
    CHECK_STR(read_file(IN_REPO("new.c")), "mine\n");
    ai_strbuf_free(&names);
    ai_strbuf_free(&why);
    drop(&v);
    unlink(w.manifest);
    ai_worktree_free(&w); /* its repository is gone already */
}

/* ---- what is left behind ----------------------------------------------------------------------------- */

static size_t saved(const AiWorktree *own)
{
    AiSaved s;
    char *root = realpath(tmp_path("repo"), NULL);
    ai_saved_find(root, own, &s);
    size_t n = s.n;
    ai_saved_free(&s);
    free(root);
    return n;
}

static void test_worktree_resume(void)
{
    make_repo();
    AiWorktree none = { .lock = -1 }, w = open_at("repo");
    write_file(in(&w, "code.c"), "AI\n" TEN);
    CHECK(saved(&w) == 0);                                           /* it is in use */
    int pipefd[2];
    char c = 0;
    CHECK(pipe(pipefd) == 0);
    pid_t pid = fork();
    if (pid == 0) {                                                  /* as another soap sees it */
        c = (char)('0' + saved(&none));
        _exit(write(pipefd[1], &c, 1) != 1);
    }
    CHECK(read(pipefd[0], &c, 1) == 1 && c == '0');
    waitpid(pid, NULL, 0);
    close(pipefd[0]);
    close(pipefd[1]);

    ai_worktree_free(&w);                                            /* soap has crashed */
    CHECK(saved(&none) == 1);
    AiSaved s;
    AiStrBuf why = { 0 };
    char *root = realpath(tmp_path("repo"), NULL);
    ai_saved_find(root, &none, &s);
    CHECK(s.n == 1 && ai_saved_resume(&w, root, s.manifests[0], &why) == 0);
    CHECK(w.kind == AI_WT_GIT && strcmp(str(&w.title), "fix it") == 0 && w.created > 0);
    AiChanges cs = changes(&w);
    CHECK(cs.n == 1 && strcmp(str(&cs.c[0].now), "AI\n" TEN) == 0);
    ai_changes_free(&cs);
    ai_saved_free(&s);
    ai_strbuf_free(&why);
    free(root);
    drop(&w);
    CHECK(saved(&none) == 0);
}

/* ---- in the editor -------------------------------------------------------------------------------------- */

static void look(SoapEditor *ed)
{
    ed->refresh.due = 1;
    editor_refresh_tick(ed);
}

#define EDIT_CALL CALL(0, "e", "edit_file", "{\\\"path\\\":\\\"code.c\\\",\\\"edits\\\":[" \
                  "{\\\"old_str\\\":\\\"5\\\",\\\"new_str\\\":\\\"five\\\"}]}")

/* A whole turn: edits and commands see one another, the user's files do not. */
static SoapEditor *turn(void)
{
    unlink(tmp_path("ai/n"));
    SoapEditor *ed = repo_editor("n=$(cat \"$d/n\" 2>/dev/null || echo 0)\nn=$((n+1))\n"
                                 "echo $n > \"$d/n\"\ncat > \"$d/body$n\"\ncat \"$d/sse$n\"" OK_STATUS);
    conf("[exec]\nallow = cat, sed\n");
    write_file(IN_REPO("notes.txt"), "n\n");
    answer(1, EDIT_CALL CALL(1, "r", "run_cmd", "{\\\"cmd\\\":\\\"sed -i s/7/seven/ code.c\\\"}")
              CALL(2, "s", "run_cmd", "{\\\"cmd\\\":\\\"cat code.c\\\"}"));
    answer(2, DELTA("Done."));
    ask(ed, "go");
    CHECK(spin(ed) && !ed->ai->failed);
    return ed;
}

static void test_worktree_turn(void)
{
    SoapEditor *ed = turn();
    CHECK(has(body(2), "[soap: your copy of the project was made just now. Not in it, as git does "
                       "not know them: notes.txt]\\nEdited code.c (+1 -1)"));
    CHECK(has(body(2), "\\n4\\nfive\\n6\\nseven\\n8\\n"));
    CHECK_STR(read_file(IN_REPO("code.c")), TEN);
    CHECK(has(transcript(ed), "The AI works in a copy of your project") && has(transcript(ed), "notes.txt"));
    CHECK(has(transcript(ed), "1 edit to review in 1 file"));
    command(ed, "ai clear");
    CHECK(ed->msg_error && ed->ai->changes.n == 1);
    command(ed, "ai land");
    CHECK(!ed->msg_error && has(ed->msg, "Landed 1 file") && ed->ai->work.kind == AI_WT_NONE);
    look(ed);
    CHECK(has(read_file(IN_REPO("code.c")), "4\nfive\n6\nseven\n"));
    CHECK(!has(repo_git("worktree", "list", NULL), "-builder"));
    command(ed, "ai land");
    CHECK(ed->msg_error && has(ed->msg, "No edits"));
    finish(ed);
}

static void test_worktree_drop_twice(void)
{
    SoapEditor *ed = turn();
    command(ed, "ai drop");
    CHECK(!ed->msg_error && has(ed->msg, "once more") && ed->ai->work.kind == AI_WT_GIT);
    ed->ai->drop_until = now_ms() - 1;                               /* too late: asks again */
    command(ed, "ai drop");
    CHECK(ed->ai->work.kind == AI_WT_GIT);
    command(ed, "ai drop");
    CHECK(has(ed->msg, "Dropped") && ed->ai->work.kind == AI_WT_NONE && ed->ai->hunks == 0);
    CHECK_STR(read_file(IN_REPO("code.c")), TEN);
    command(ed, "ai drop");
    CHECK(has(ed->msg, "no edits"));
    finish(ed);
}

static void test_worktree_saved_sessions(void)
{
    finish(turn());                                                  /* soap closes with edits */
    SoapEditor *ed = editor_in(IN_REPO("code.c"));
    ed->screen_cols = 180;
    command(ed, "ai");
    CHECK(ed->ai->saved == 1 && drawn(ed, "[1 saved worktree · :ai resume / :ai cleanup]"));
    command(ed, "ai cleanup");
    CHECK(ed->msg_error && has(ed->msg, "still has edits") && ed->ai->saved == 1);
    command(ed, "ai resume");
    CHECK(!ed->msg_error && has(ed->msg, "from \"go\"") && ed->ai->hunks == 1 && ed->ai->saved == 0);
    CHECK(editor_buf(ed) == ed->ai->diff && has(text_of(ed->ai->diff), "+five"));
    command(ed, "ai resume");
    CHECK(ed->msg_error && has(ed->msg, "First land"));
    finish(ed);

    ed = editor_in(IN_REPO("code.c"));
    command(ed, "ai");
    command(ed, "ai! cleanup");
    CHECK(!ed->msg_error && has(ed->msg, "Removed 1") && ed->ai->saved == 0);
    CHECK(!has(repo_git("worktree", "list", NULL), "-builder"));
    command(ed, "ai resume");
    CHECK(has(ed->msg, "No earlier session"));
    finish(ed);
}

/* What nobody has looked at yet is not thrown away either. */
static void test_worktree_unseen_edits(void)
{
    SoapEditor *ed = repo_editor("exit 1");
    AiStrBuf why = { 0 };
    AiWorktree none = { .lock = -1 };
    CHECK(ai_work_begin(ed, &why) == 0);
    write_file(in(&ed->ai->work, "new.c"), "a command made this\n");
    CHECK(ed->ai->changes.n == 0);
    ai_work_renew(ed);
    CHECK(ed->ai->work.kind == AI_WT_GIT);
    finish(ed);
    CHECK(saved(&none) == 1);
    ai_strbuf_free(&why);
}

/* The ignore files are the user's, also one that git does not know. */
static void test_worktree_rules(void)
{
    SoapEditor *ed = repo_editor("exit 1");
    write_file(IN_REPO(".aiignore"), "other.c\n");
    AiStrBuf why = { 0 };
    CHECK(ai_work_begin(ed, &why) == 0 && ed->ai->work.kind == AI_WT_GIT);
    AiToolEnv env = ai_tool_env(ed);
    AiToolResult r;
    const char *args = "{\"path\":\"other.c\"}";
    CHECK(there(in(&ed->ai->work, "other.c")) && !there(in(&ed->ai->work, ".aiignore")));
    ai_tool_run(&env, "read_file", args, strlen(args), &r);
    CHECK(r.failed && has(str(&r.text), "blocked by"));
    ai_tool_result_free(&r);
    args = "{}";
    ai_tool_run(&env, "list_files", args, strlen(args), &r);
    CHECK(!r.failed && !has(str(&r.text), "other.c") && has(str(&r.text), "code.c"));
    ai_tool_result_free(&r);
    ai_strbuf_free(&why);
    char path[1024];
    snprintf(path, sizeof path, "%s", ed->ai->work.path);
    finish(ed);
    CHECK(!there(path));                                             /* no edits: nothing is kept */
}

void run_ai_worktree_tests(void)
{
    RUN(test_worktree_clean);
    RUN(test_worktree_dirty);
    RUN(test_worktree_subfolder);
    RUN(test_worktree_none);
    RUN(test_worktree_changes);
    RUN(test_worktree_land);
    RUN(test_worktree_land_conflict);
    RUN(test_worktree_resume);
    RUN(test_worktree_turn);
    RUN(test_worktree_drop_twice);
    RUN(test_worktree_saved_sessions);
    RUN(test_worktree_unseen_edits);
    RUN(test_worktree_rules);
}
