/* test_ai_tools.c — what the AI may read, and how: ignore patterns (compared
 * with git itself), the jail, the tools, long results, tool calls that come
 * in pieces, pins and mentions. */
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "ai_chat.h"
#include "ai_context.h"
#include "ai_json.h"
#include "ai_sse.h"
#include "ai_tools.h"
#include "ai_outline.h"
#include "test.h"

static void make_dir(const char *rel) { mkdir(tmp_path(rel), 0700); }

static const char *str(const AiStrBuf *b) { return ai_strbuf_str(b); }

/* ---- patterns ---------------------------------------------------------------------------- */

static int glob(const char *p, const char *s) { return ai_glob(p, strlen(p), s, strlen(s)); }

static void test_ai_glob(void)
{
    CHECK(glob("*.c", "a.c") && glob("*.c", ".c") && !glob("*.c", "a.h") && !glob("*.c", "d/a.c"));
    CHECK(glob("a?c", "abc") && !glob("a?c", "a/c") && !glob("a?c", "ac"));
    CHECK(glob("[a-c]x", "bx") && !glob("[!a-c]x", "bx") && glob("[^a-c]x", "zx"));
    CHECK(glob("[]x]", "]") && glob("[a\\]]", "]") && glob("[[:digit:]_]", "7"));
    CHECK(!glob("[[:digit:]]", "x") && !glob("[ab", "a") && !glob("a\\", "a"));
    CHECK(glob("\\*", "*") && !glob("\\*", "x") && glob("a**c", "abbc") && !glob("a**c", "a/c"));
    CHECK(glob("**/x", "x") && glob("**/x", "a/b/x") && !glob("**/x", "ax"));
    CHECK(glob("a/**/b", "a/b") && glob("a/**/b", "a/x/y/b") && !glob("a/**/b", "a/xb"));
    CHECK(glob("a/**", "a/x/y") && !glob("a/**", "a") && glob("**", "x/y"));
    CHECK(glob("", "") && !glob("", "a") && glob("*", ""));

    CHECK(ai_glob_path("*.c", "src/a.c") && !ai_glob_path("*.c", "src/a.h"));
    CHECK(ai_glob_path("src", "src/d/a.c") && ai_glob_path("src/", "src/a.c"));
    CHECK(ai_glob_path("./src/*.c", "src/a.c") && !ai_glob_path("src/*.c", "src/d/a.c"));
    CHECK(ai_glob_path("src/**/*.c", "src/d/a.c") && ai_glob_path("", "x"));
    CHECK(ai_glob_path(".", "x/y") && !ai_glob_path("src", "srcs/a"));

    char pat[2001], text[3001]; /* exponential for a matcher that backtracks */
    for (size_t i = 0; i < 2000; i++)
        pat[i] = i % 2 ? 'a' : '*';
    pat[1999] = 'b';
    pat[2000] = '\0';
    memset(text, 'a', 3000);
    text[3000] = '\0';
    clock_t from = clock();
    CHECK(!glob(pat, text) && (clock() - from) / CLOCKS_PER_SEC < 2);
}

/* The decision for a file, parents included; made from two files' texts. */
static int blocked(const char *git, const char *ai, const char *path)
{
    AiRules r;
    CHECK(ai_rules_init(&r) == 0);
    CHECK(ai_ignore_add(&r.git, "", ".gitignore", git, strlen(git)) == 0);
    CHECK(ai_ignore_add(&r.ai, "", ".aiignore", ai, strlen(ai)) == 0);
    AiVerdict v = ai_policy_path(&r, path, 0, 0);
    ai_rules_free(&r);
    return v.blocked;
}

static void test_ai_policy_rules(void)
{
    static const char *const secret[] = { ".env", "a/.env.local", "k.pem", "x/y.key", "id_rsa",
                                          ".netrc", ".git/config", "sub/.git/config" };
    for (size_t i = 0; i < sizeof secret / sizeof secret[0]; i++)
        CHECK(blocked("", "", secret[i]));
    CHECK(!blocked("", "", "src/main.c") && !blocked("", "", ".gitignore"));
    CHECK(blocked("*.log", "", "a/b.log") && blocked("", "*.log", "a/b.log"));
    CHECK(!blocked("*.log", "!b.log", "a/b.log"));          /* .aiignore has the last word */
    CHECK(blocked("!secret", "secret", "secret"));
    CHECK(!blocked("", "!.env", ".env") && blocked("", "!.env", ".env.local"));
    CHECK(blocked("!.env", "", ".env") && blocked(".*\n!.env", "", ".env")); /* only .aiignore may */
    CHECK(!blocked("!.env", "!.env", ".env") && blocked("!.env", ".env", ".env"));
    CHECK(blocked("", "!.git\n!.git/**", ".git/config"));   /* that never opens */
    CHECK(blocked("out/", "!out/keep", "out/keep"));        /* as in git: the folder is gone */
    CHECK(!blocked("out/*", "!out/keep", "out/keep"));
    CHECK(blocked("a.txt\r\nb.txt  \r\n", "", "b.txt"));
    CHECK(!blocked("# c\n\\#x\n", "", "c") && blocked("# c\n\\#x\n", "", "#x"));

    CHECK(!ai_policy_spelling("a/..b/c", 7) && ai_policy_spelling("a/../b", 6));
    CHECK(ai_policy_spelling("..", 2) && ai_policy_spelling("/etc/passwd", 11));
    CHECK(ai_policy_spelling("", 0) && ai_policy_spelling("a\nb", 3));
    CHECK(!ai_policy_inside("/a/proj", "/a/proj-evil/x") && !ai_policy_inside("/a/proj", "/a"));
    CHECK_STR(ai_policy_inside("/a/proj", "/a/proj/x/y"), "x/y");
    CHECK_STR(ai_policy_inside("/a/proj", "/a/proj"), "");
    CHECK_STR(ai_policy_inside("/", "/etc/x"), "etc/x");
}

/* ---- against git ----------------------------------------------------------------------------- */

static const char *const tree[] = {
    "a.c", "a.log", "keep.log", "build/x.o", "src/build/y.o", "src/a.c", "src/gen.c",
    "src/deep/gen.c", "src/deep/only.txt", "doc/a.txt", "doc/x/b.txt", "doc/x/y/c.txt",
    "name with space", "trail", "#hash", "!bang", "br[ck]t", "q1", "q2", "qq", "foo/bar/z",
    "x/foo/bar/z", "dir", "sub/dir/f", "sub/a.tmp", "sub/b.tmp", "sub/in/b.tmp", "esc*",
    "escx", "s1/t/end", "s1/end", "UP.TXT",
};
#define NTREE (sizeof tree / sizeof tree[0])

static void make_tree(const char *at)
{
    char p[300];
    for (size_t i = 0; i < NTREE; i++) {
        snprintf(p, sizeof p, "%s/%s", at, tree[i]);
        for (char *c = p + strlen(at) + 1; (c = strchr(c, '/')); c++) {
            *c = '\0';
            make_dir(p);
            *c = '/';
        }
        write_file(tmp_path(p), "x\n");
    }
    snprintf(p, sizeof p, "%s/.gitignore", at);
    write_file(tmp_path(p), "# comment\n*.log\n!keep.log\nbuild/\n/src/*/gen.c\ndoc/**/c.txt\n"
                            "name with space\ntrail   \n\\#hash\n\\!bang\nbr\\[ck\\]t\nq[0-9]\n"
                            "foo/bar\ndir/\nesc\\*\ns1/**/end\n");
    snprintf(p, sizeof p, "%s/sub/.gitignore", at);
    write_file(tmp_path(p), "/*.tmp\n!b.tmp\nin/**\n");
}

/* Run git in `dir`; its exit code, or -1 without a git. */
static int git(const char *dir, const char *a, const char *b, const char *c, const char *d)
{
    pid_t pid = fork();
    if (pid == 0) {
        if (!freopen("/dev/null", "w", stdout) || !freopen("/dev/null", "w", stderr))
            _exit(127);
        setenv("GIT_CONFIG_NOSYSTEM", "1", 1);
        execlp("git", "git", "-C", dir, "-c", "core.excludesFile=/dev/null", "--literal-pathspecs", a, b, c, d,
               (char *)NULL);
        _exit(127);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) && WEXITSTATUS(st) != 127 ? WEXITSTATUS(st) : -1;
}

static int readable(const char *root, const char *path)
{
    AiFs fs;
    AiPath p;
    AiStrBuf why = { 0 };
    int ok = ai_fs_init(&fs, root, &why) == 0 && ai_fs_find(&fs, path, &p, &why) == 0;
    ai_fs_free(&fs);
    ai_strbuf_free(&why);
    return ok;
}

static AiWalk collect(void *ctx, const char *rel, int dir, const char *name)
{
    (void)dir;
    (void)name;
    ai_strbuf_printf(ctx, "\n%s\n", rel);
    return AI_WALK_USED;
}

static void test_ai_ignore_like_git(void)
{
    char with[1100], plain[1100];
    make_dir("ig");
    make_dir("ig/git");
    make_dir("ig/plain");
    make_tree("ig/git");
    make_tree("ig/plain");
    snprintf(with, sizeof with, "%s", tmp_path("ig/git"));
    snprintf(plain, sizeof plain, "%s", tmp_path("ig/plain"));
    if (git(with, "init", "-q", NULL, NULL) != 0) {
        printf("(git not available, skipped) ");
        return;
    }
    AiFs fs;
    AiStrBuf why = { 0 }, seen = { 0 };
    CHECK(ai_fs_init(&fs, plain, &why) == 0 && ai_fs_walk(&fs, collect, &seen) == 0);
    for (size_t i = 0; i < NTREE; i++) {
        char line[200];
        /* (check-ignore of older versions also reports what a ! allows) */
        int ignored = git(with, "add", "-n", "--", tree[i]) != 0;
        snprintf(line, sizeof line, "\n%s\n", tree[i]);
        int a = readable(with, tree[i]), b = readable(plain, tree[i]);
        int c = strstr(str(&seen), line) != NULL;
        if (a == ignored || b == ignored || c == ignored)
            fprintf(stderr, "  %s: git ignores %d, readable %d %d, listed %d\n", tree[i],
                    ignored, a, b, c);
        CHECK(a == !ignored && b == !ignored && c == !ignored);
    }
    ai_fs_free(&fs);
    char sub[1200];                                         /* opened below the repository's top */
    snprintf(sub, sizeof sub, "%s/src", with);
    CHECK(!readable(sub, "deep/gen.c") && readable(sub, "gen.c") && !readable(sub, "build/y.o"));
    ai_strbuf_free(&why);
    ai_strbuf_free(&seen);
}

/* ---- the jail ------------------------------------------------------------------------------------ */

static const char *run(const char *root, const char *name, const char *args, AiToolResult *r)
{
    AiToolEnv env = { .root = root };
    ai_tool_result_free(r);
    ai_tool_run(&env, name, args, strlen(args), r);
    return str(&r->text);
}

static int refused(const char *root, const char *path, const char *why)
{
    AiToolResult r = { 0 };
    char args[300];
    snprintf(args, sizeof args, "{\"path\":\"%s\"}", path);
    const char *got = run(root, "read_file", args, &r);
    int ok = r.failed && strncmp(got, "Error: ", 7) == 0 && strstr(got, why) &&
             !strstr(got, "TOP SECRET");
    if (!ok)
        fprintf(stderr, "  %s: %s\n", path, got);
    ai_tool_result_free(&r);
    return ok;
}

static void test_ai_jail(void)
{
    char root[1100], link[1200];
    make_dir("jail");
    make_dir("jail/proj");
    make_dir("jail/proj/in");
    make_dir("jail/proj-evil");
    make_dir("jail/out");
    write_file(tmp_path("jail/proj/in/ok.txt"), "fine\n");
    write_file(tmp_path("jail/proj-evil/s.txt"), "TOP SECRET\n");
    write_file(tmp_path("jail/out/s.txt"), "TOP SECRET\n");
    write_file(tmp_path("jail/proj/.env"), "TOP SECRET\n");
    write_file(tmp_path("jail/proj/bin"), "");
    snprintf(root, sizeof root, "%s", tmp_path("jail/proj"));
#define LINK(to, name) (snprintf(link, sizeof link, "%s/%s", root, name), symlink(to, link) == 0)
    CHECK(LINK("../out/s.txt", "file") && LINK("../out", "folder") && LINK("in/ok.txt", "good"));
    CHECK(LINK("../out/none", "dangling") && LINK(".env", "innocent") && LINK("loop", "loop"));
    CHECK(LINK("..", "up") && LINK("in", "indir"));
    snprintf(link, sizeof link, "%s/fifo", root);
    CHECK(mkfifo(link, 0600) == 0);

    CHECK(refused(root, "../out/s.txt", "\"..\""));
    CHECK(refused(root, "in/../../out/s.txt", "\"..\"") && refused(root, "in/..", "\"..\""));
    CHECK(refused(root, "/etc/passwd", "absolute") && refused(root, "", "empty"));
    CHECK(refused(root, "file", "outside") && refused(root, "folder/s.txt", "outside"));
    CHECK(refused(root, "up/proj-evil/s.txt", "outside"));
    CHECK(refused(root, "folder/new.txt", "outside"));      /* not there yet, and outside */
    CHECK(refused(root, "folder/a/b/new.txt", "outside"));
    CHECK(refused(root, "dangling", "cannot be resolved"));
    CHECK(refused(root, "dangling/x", "cannot be resolved"));
    CHECK(refused(root, "loop", "cannot open"));
    CHECK(refused(root, "innocent", "blocked by .env*"));   /* a link to a blocked file */
    CHECK(refused(root, "fifo", "regular") && refused(root, "in", "folder"));
    CHECK(refused(root, "in/none.txt", "no such file"));
    CHECK(refused(root, "in/ok.txt/x", "cannot open"));

    AiToolResult r = { 0 };
    CHECK(strstr(run(root, "read_file", "{\"path\":\"good\"}", &r), "fine") && !r.failed);
    CHECK(strstr(run(root, "read_file", "{\"path\":\"./in//ok.txt\"}", &r), "fine") != NULL);
    CHECK(!strstr(run(root, "search_grep", "{\"pattern\":\"SECRET\"}", &r), "TOP"));
    const char *list = run(root, "list_files", "{}", &r);   /* links are not followed */
    CHECK_STR(list, "bin\nin/ok.txt\n[2 files]");

    AiFs fs;                                                /* a file still to be made */
    AiPath p;
    AiStrBuf why = { 0 };
    CHECK(ai_fs_init(&fs, root, &why) == 0);
    CHECK(ai_fs_find(&fs, "in/a/new.c", &p, &why) == 0 && !p.exists);
    CHECK_STR(p.rel, "in/a/new.c");
    CHECK(ai_fs_find(&fs, "indir/new.c", &p, &why) == 0 && !p.exists); /* through a link */
    CHECK_STR(p.rel, "in/new.c");
    CHECK(ai_fs_find(&fs, "in/.env.new", &p, &why) < 0);
    ai_fs_free(&fs);
    ai_strbuf_free(&why);
    ai_tool_result_free(&r);
}

static void test_ai_aiignore(void)
{
    char root[1100], p[1200];
    AiToolResult r = { 0 };
    make_dir("ign");
    make_dir("ign/private");
    make_dir("ign/sub");
    make_dir("ign/bad");
    write_file(tmp_path("ign/private/p.txt"), "needle\n");
    write_file(tmp_path("ign/.env"), "needle\n");
    write_file(tmp_path("ign/a.log"), "needle\n");
    write_file(tmp_path("ign/sub/x.txt"), "needle\n");
    write_file(tmp_path("ign/sub/y.txt"), "needle\n");
    write_file(tmp_path("ign/bad/z.txt"), "needle\n");
    write_file(tmp_path("ign/.gitignore"), "*.log\n");
    write_file(tmp_path("ign/.aiignore"), "private/\n");
    write_file(tmp_path("ign/sub/.aiignore"), "x.txt\n");
    snprintf(root, sizeof root, "%s", tmp_path("ign"));
    snprintf(p, sizeof p, "%s/bad/.aiignore", root);
    CHECK(symlink("../a.log", p) == 0);

    CHECK(refused(root, "private/p.txt", "blocked by private/ in "));
    CHECK(refused(root, "private/new.txt", "blocked by private/"));
    CHECK(refused(root, "private", "blocked by private/"));
    CHECK(refused(root, ".env", "blocked by .env* (built in)"));
    CHECK(refused(root, "a.log", "/.gitignore"));
    CHECK(refused(root, "sub/x.txt", "sub/.aiignore"));
    CHECK(refused(root, "bad/z.txt", "bad/.aiignore (it is a link)")); /* unsure: show nothing */
    const char *g = run(root, "search_grep", "{\"pattern\":\"needle\"}", &r);
    CHECK_STR(g, "sub/y.txt:1: needle\n[1 match in 1 file]");
    CHECK(!strstr(run(root, "search_grep", "{\"pattern\":\"needle\",\"glob\":\".env\"}", &r), ":1:"));
    g = run(root, "list_files", "{}", &r);
    CHECK(strstr(g, "sub/y.txt") && !strstr(g, ".env") && !strstr(g, "private") &&
          !strstr(g, "a.log") && !strstr(g, "x.txt") && !strstr(g, "z.txt"));
    CHECK(r.secrets.len == 0);

    write_file(tmp_path("ign/.aiignore"), "!.env\n!*.log\n"); /* edits count at once */
    CHECK(strstr(run(root, "read_file", "{\"path\":\".env\"}", &r), "needle") && !r.failed);
    CHECK_STR(str(&r.secrets), ".env\n");
    CHECK(strstr(run(root, "read_file", "{\"path\":\"a.log\"}", &r), "needle") != NULL);
    CHECK(r.secrets.len == 0);                              /* ordinary, only ignored */
    CHECK(strstr(run(root, "search_grep", "{\"pattern\":\"needle\"}", &r), ".env:1:") != NULL);
    CHECK_STR(str(&r.secrets), ".env\n");
    ai_tool_result_free(&r);
}

/* ---- the tools -------------------------------------------------------------------------------------- */

static char *edited(void *ctx, const char *full, size_t *len)
{
    const char *s = strstr(full, "/t/a.txt") ? ctx : NULL;
    *len = s ? strlen(s) : 0;
    return s ? strdup(s) : NULL;
}

static void test_ai_tools(void)
{
    char root[1100];
    AiToolResult r = { 0 };
    AiStrBuf big = { 0 }, json = { 0 };
    make_dir("t");
    write_file(tmp_path("t/a.txt"), "one\ntwo\nthree\n");
    write_file(tmp_path("t/empty"), "");
    for (int i = 1; i <= 1000; i++)
        ai_strbuf_printf(&big, "line %d\n", i);
    write_file(tmp_path("t/big"), str(&big));
    snprintf(root, sizeof root, "%s", tmp_path("t"));

    CHECK_STR(run(root, "read_file", "{\"path\":\"a.txt\"}", &r),
              "[a.txt:1-3 of 3]\n   1 | one\n   2 | two\n   3 | three\n");
    CHECK_STR(str(&r.title), "a.txt:1-3");
    CHECK_STR(str(&r.brief), "3 lines");
    CHECK_STR(run(root, "read_file", "{\"path\":\"a.txt\",\"start_line\":2,\"end_line\":2}", &r),
              "[a.txt:2-2 of 3]\n   2 | two\n");
    CHECK_STR(run(root, "read_file", "{\"path\":\"a.txt\",\"start_line\":9}", &r),
              "[a.txt has 3 lines: nothing at line 9]");
    CHECK_STR(run(root, "read_file", "{\"path\":\"empty\"}", &r),
              "[empty has 0 lines: nothing at line 1]");
    const char *t = run(root, "read_file", "{\"path\":\"big\",\"end_line\":99999999999}", &r);
    CHECK(strstr(t, "[big:1-300 of 1000]") && strstr(t, " 300 | line 300\n") && !strstr(t, "line 301"));

    static const struct { const char *name, *args, *why; } bad[] = {
        { "edit_file", "{\"path\":\"a.txt\"}", "no such tool in SCOPE mode" },
        { "run_cmd", "{}", "no such tool" },
        { "read_file", "{\"path\":", "not a complete JSON object" },
        { "read_file", "[1]", "not a complete JSON object" },
        { "read_file", "{}", "missing argument: path" },
        { "read_file", "{\"path\":7}", "must be a string" },
        { "read_file", "{\"path\":\"a.txt\\u0000/x\"}", "NUL" },
        { "search_grep", "{\"pattern\":\"\"}", "empty" },
        { "search_grep", "{\"pattern\":\"a\\nb\"}", "one line" },
        { "search_grep", "{\"pattern\":\"a(b\",\"regex\":true}", "not a regular expression" },
        { "search_grep", "{\"pattern\":\"(a)\\\\1\",\"regex\":true}", "back-references" },
        { "search_grep", "{\"pattern\":\"((a{1,99}){99}){99}\",\"regex\":true}", "too large" },
        { "file_outline", "{\"path\":\"a.txt\"}", "no outline for this kind of file" },
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(strstr(run(root, bad[i].name, bad[i].args, &r), bad[i].why) != NULL);
        CHECK(r.failed && strstr(str(&r.brief), bad[i].why));
    }
    CHECK_STR(read_file(tmp_path("t/a.txt")), "one\ntwo\nthree\n");

    CHECK_STR(run(root, "search_grep", "{\"pattern\":\"t\",\"glob\":\"*.txt\"}", &r),
              "a.txt:2: two\na.txt:3: three\n[2 matches in 1 file]");
    CHECK_STR(str(&r.title), "\"t\" *.txt");
    CHECK(strstr(run(root, "search_grep", "{\"pattern\":\".*\"}", &r), "[0 matches")); /* literal */
    t = run(root, "search_grep", "{\"pattern\":\"line\"}", &r);
    CHECK(strstr(t, "big:150: line 150\n[150 matches") && strstr(t, "stopped early"));

    AiToolEnv env = { .root = root, .live = edited, .ctx = "new text\n" }; /* unsaved edits */
    ai_tool_result_free(&r);
    ai_tool_run(&env, "read_file", "{\"path\":\"a.txt\"}", 16, &r);
    CHECK_STR(str(&r.text), "[a.txt:1-1 of 1]\n   1 | new text\n");
    ai_tool_result_free(&r);
    ai_tool_run(&env, "search_grep", "{\"pattern\":\"text\"}", 18, &r);
    CHECK(strstr(str(&r.text), "a.txt:1: new text") != NULL);

    FILE *f = fopen(tmp_path("t/bin"), "wb");
    CHECK(f && fwrite("a\0b\n", 1, 4, f) == 4 && fclose(f) == 0);
    CHECK(refused(root, "bin", "binary"));

    AiJson j;
    ai_tools_json(&json, AI_API_OPENAI, 0, 0);
    CHECK(ai_json_parse(&j, str(&json), json.len) == 0 && ai_json_at(&j, 0, 4) >= 0);
    CHECK(ai_json_at(&j, 0, 5) == AI_JSON_NONE && !strstr(str(&json), "edit_file"));
    ai_json_free(&j);
    ai_tool_result_free(&r);
    ai_strbuf_free(&big);
    ai_strbuf_free(&json);
}

static void test_ai_grep(void)
{
    char root[1100];
    AiToolResult r = { 0 };
    make_dir("g");
    make_dir("g/src");
    make_dir("g/src/a");
    make_dir("g/src/a/b");
    write_file(tmp_path("g/one.c"), "int Foo;\nint bar;\n\nfoo(1);\nx\ny\nz\nfoo[2] = a.b;\nend\n");
    write_file(tmp_path("g/src/two.c"), "FOO\n");
    write_file(tmp_path("g/src/a/b/deep.c"), "foo\n");
    write_file(tmp_path("g/src/a/b/deep2.c"), "nothing");
    snprintf(root, sizeof root, "%s", tmp_path("g"));
#define GREP(args) run(root, "search_grep", "{\"pattern\":" args "}", &r)
    CHECK_STR(GREP("\"foo\",\"glob\":\"one.c\""),          /* no upper case: both */
              "one.c:1: int Foo;\none.c:4: foo(1);\none.c:8: foo[2] = a.b;\n[3 matches in 1 file]");
    CHECK_STR(GREP("\"Foo\""), "one.c:1: int Foo;\n[1 match in 1 file]");
    CHECK_STR(GREP("\"foo\",\"ignore_case\":false,\"files_only\":true"),
              "one.c (2)\nsrc/a/b/deep.c (1)\n[3 matches in 2 files]");
    CHECK_STR(GREP("\"^FOO$\",\"regex\":true,\"ignore_case\":true"),
              "src/a/b/deep.c:1: foo\nsrc/two.c:1: FOO\n[2 matches in 2 files]");
    CHECK_STR(str(&r.title), "/^FOO$/");
    CHECK_STR(GREP("\"fo+[[(]|^$\",\"regex\":true"),         /* a line at a time */
              "one.c:3: \none.c:4: foo(1);\none.c:8: foo[2] = a.b;\n[3 matches in 1 file]");
    CHECK(strstr(GREP("\"\\\\Sar\",\"regex\":true,\"glob\":\"one.c\""), "one.c:2: int bar;\n[1 match"));
    CHECK(strstr(GREP("\"[]x{9999}]\",\"regex\":true"), "one.c:5: x\n")); /* no repeat in a set */
    CHECK_STR(GREP("\"foo\",\"ignore_case\":false,\"context\":1,\"glob\":\"one.c\""),
              "one.c-3- \none.c:4: foo(1);\none.c-5- x\n"
              "--\none.c-7- z\none.c:8: foo[2] = a.b;\none.c-9- end\n[2 matches in 1 file]");
    CHECK_STR(GREP("\"int\",\"context\":99"),               /* each line once; at most 5 */
              "one.c:1: int Foo;\none.c:2: int bar;\none.c-3- \none.c-4- foo(1);\none.c-5- x\n"
              "one.c-6- y\none.c-7- z\n[2 matches in 1 file]");

#define LIST(args) run(root, "list_files", args, &r)
    CHECK_STR(LIST("{}"), "one.c\nsrc/a/b/deep.c\nsrc/a/b/deep2.c\nsrc/two.c\n[4 files]");
    CHECK_STR(LIST("{\"max_depth\":2}"),
              "one.c\nsrc/a/ (2 files below)\nsrc/two.c\n"
              "[2 files; folders with \"below\": raise max_depth, or use a glob]");
    CHECK(strstr(LIST("{\"max_depth\":1}"), "one.c\nsrc/ (3 files below)\n[1 file;") != NULL);
    run(root, "read_file", "{\"path\":\"one.c\",\"intent\":\"see\\nwhat \\u001b[2J is there\"}", &r);
    CHECK_STR(str(&r.intent), "see what \xEF\xBF\xBD[2J is there");
    ai_tool_result_free(&r);
}

static const char *outline(const char *path, const char *text)
{
    static char out[4096];
    AiStrBuf b = { 0 };
    long n = ai_outline(path, text, strlen(text), &b), rows = 0;
    for (size_t i = 0; i < b.len; i++)
        rows += b.s[i] == '\n';
    CHECK(n < 0 || n == rows);
    snprintf(out, sizeof out, "%s", n < 0 ? "none" : str(&b));
    ai_strbuf_free(&b);
    return out;
}

static void test_ai_outline(void)
{
    static const char c[] =
        "#include <a.h>\n#define N 3\n#define MAX(a, b) \\\n    ((a) > (b))\n"
        "/* int old(void)\nint commented(void) {\n*/\n"
        "typedef struct {\n    int a;\n} Pair;\ntypedef int (*Fn)(void);\n"
        "struct node {\n    int x;\n};\nenum { A, B };\nstatic struct node head;\n"
        "static int proto(int a);\nstatic int proto2(int a,\n                  int b);\n"
        "static const char *find(const char *s,\n                        int n)\n{\n"
        "    if (n)\n        return call(s);\n}\nint one(void) { return 1; }\n"
        "static const int table[] = { F(1) };\n";
    CHECK_STR(outline("x/a.c", c),
              "L3  #define MAX(a, b)\nL8  typedef struct { ... } Pair;\n"
              "L11  typedef int (*Fn)(void);\nL12  struct node\nL15  enum { A, B };\n"
              "L20  static const char *find(const char *s\nL26  int one(void) { return 1; }\n");
    CHECK_STR(outline("a.h", "int f(void);\nvoid g(int a,\n       int b);\nextern int v;\n"),
              "L1  int f(void)\nL2  void g(int a\n");
    CHECK_STR(outline("a.cpp", "namespace n {\nclass Foo : public Bar {\npublic:\n  int size() const {\n"
                               "    if (x) {\n    }\n    call(1);\n  }\n};\nFoo::Foo(int a)\n{\n}\n"),
              "L1  namespace n\nL2  class Foo : public Bar\nL4    int size() const\nL10  Foo::Foo(int a)\n");
    CHECK_STR(outline("a.py", "import x\nclass A(B):\n    async def f(self):\n        define = 1\ndef g():\n"),
              "L2  class A(B):\nL3      async def f(self):\nL5  def g():\n");
    CHECK_STR(outline("a.ts", "import a from 'b';\nexport default class A {\n  private load(u: string) {\n"
                              "    if (u) {\n    items.map((x) => {\n  }\n}\n"
                              "export const go = async (x) => {\nconst n = 3;\ninterface I {\n"
                              "function* gen() {}\n"),
              "L2  export default class A\nL3    private load(u: string)\n"
              "L8  export const go = async (x) =>\nL10  interface I\nL11  function* gen() {}\n");
    CHECK_STR(outline("a.rs", "use x;\npub(crate) struct S {\nimpl<T> S<T> {\n    pub async fn f(&self) {\n"
                              "const N: u8 = 1;\nmacro_rules! m {\n"),
              "L2  pub(crate) struct S\nL3  impl<T> S<T>\nL4      pub async fn f(&self)\n"
              "L6  macro_rules! m\n");
    CHECK_STR(outline("a.go", "package a\ntype T struct {\nfunc (t *T) F() {\n\tfunc() {\n"),
              "L2  type T struct\nL3  func (t *T) F()\n");
    CHECK_STR(outline("run", "#!/bin/sh\nbuild() {\n  echo (a)\n}\nfunction my-test {\n"),
              "L2  build()\nL5  function my-test\n");
    CHECK_STR(outline("README.md", "# One\n```\n# no\n```\n## Two\n#tag\n"), "L1  # One\nL5  ## Two\n");
    CHECK_STR(outline("a.c", ""), "");
    CHECK_STR(outline("a.txt", "# a\n"), "none");
    CHECK_STR(outline("dir.c/plain", "int f(void) {\n"), "none");

    AiToolResult r = { 0 };
    char root[1100];
    snprintf(root, sizeof root, "%s", tmp_path("g"));
    CHECK_STR(run(root, "file_outline", "{\"path\":\"one.c\"}", &r), "[one.c: 0 definitions in 9 lines]\n");
    CHECK_STR(str(&r.brief), "0 definitions");
    ai_tool_result_free(&r);
}

static void test_ai_truncate(void)
{
    AiStrBuf in = { 0 }, out = { 0 }, again = { 0 };
    ai_truncate("abc", 3, 3, &out);
    CHECK_STR(str(&out), "abc");                            /* nothing to cut */
    for (int i = 0; i < 4000; i++)
        ai_strbuf_printf(&in, "row %04d\n", i);             /* 36000 bytes */
    ai_strbuf_clear(&out);
    ai_truncate(in.s, in.len, 16384, &out);
    ai_truncate(in.s, in.len, 16384, &again);
    CHECK_STR(str(&out), str(&again));
    CHECK(out.len < 16384 + 64 && strncmp(out.s, "row 0000\n", 9) == 0);
    CHECK(strcmp(out.s + out.len - 9, "row 3999\n") == 0);
    const char *mark = strstr(out.s, "[... ");
    size_t cut = mark ? strtoul(mark + 5, NULL, 10) : 0;
    const char *after = mark ? strstr(mark, " bytes cut ...]\n") : NULL;
    CHECK(mark && mark[-1] == '\n' && after && strncmp(after + 16, "row ", 4) == 0); /* whole lines */
    if (after)
        CHECK((size_t)(mark - out.s) + cut + strlen(after + 16) == in.len); /* it counts right */

    ai_strbuf_clear(&in);
    for (int i = 0; i < 5000; i++)
        ai_strbuf_puts(&in, "é");                           /* one long line: no half characters */
    for (size_t most = 101; most < 105; most++) {
        ai_strbuf_clear(&out);
        ai_strbuf_clear(&again);
        ai_truncate(in.s, in.len, most, &out);
        ai_strbuf_add_clean(&again, out.s, out.len);
        CHECK(strstr(out.s, "bytes cut") && !strstr(again.s, AI_UTF8_BAD));
    }
    ai_strbuf_free(&in);
    ai_strbuf_free(&out);
    ai_strbuf_free(&again);
}

/* ---- calls in the stream ------------------------------------------------------------------------------ */

static void on_call(void *ctx, const AiEvent *ev)
{
    if (ev->type != AI_EV_CALL)
        return;
    AiBlock *b = ai_chat_call(ctx, ev->index, ev->id, ev->name);
    CHECK(b != NULL);
    if (b)
        ai_strbuf_add(&b->args, ev->text, ev->len);
}

static void feed(AiChat *c, const char *sse, size_t step)
{
    AiSse s = { 0 };
    ai_chat_free(c);
    ai_chat_add(c, AI_USER, "q", 1);
    for (size_t i = 0, n = strlen(sse); i < n; i += step)
        ai_sse_feed(&s, sse + i, n - i < step ? n - i : step, on_call, c);
    ai_sse_end(&s, on_call, c);
    ai_sse_free(&s);
}

#define CALLS(list) "data: {\"choices\":[{\"delta\":{\"tool_calls\":[" list "]}}]}\r\n\r\n"
#define PART(i, args) "{\"index\":" #i ",\"function\":{\"arguments\":\"" args "\"}}"
#define START(i, id, name) "{\"index\":" #i ",\"id\":\"" id "\",\"type\":\"function\"," \
                           "\"function\":{\"name\":\"" name "\",\"arguments\":\"\"}}"

static void test_ai_call_pieces(void)
{
    static const char sse[] =                               /* two calls, interleaved */
        CALLS(START(0, "c0", "read_file")) CALLS(START(1, "c1", "search_grep"))
        CALLS(PART(0, "{")) CALLS(PART(1, "{\\\"pat")) CALLS(PART(0, "\\\"path\\\":\\\""))
        CALLS(PART(1, "tern\\\":\\\"\\u00e9") "," PART(0, "a")) CALLS(PART(0, "."))
        CALLS(PART(1, "\\\\\\\"\\\"}")) CALLS(PART(0, "c\\\"}")) "data: [DONE]\n\n";
    AiChat c = { 0 };
    for (size_t step = 1; step <= sizeof sse; step = step < 70 ? step + 1 : step * 2) {
        feed(&c, sse, step);
        CHECK(c.n == 3 && c.blocks[1].kind == AI_CALL);
        if (c.n != 3)
            break;
        CHECK_STR(str(&c.blocks[1].name), "read_file");
        CHECK_STR(str(&c.blocks[1].id), "c0");
        CHECK_STR(str(&c.blocks[1].args), "{\"path\":\"a.c\"}");
        CHECK_STR(str(&c.blocks[2].name), "search_grep");
        CHECK_STR(str(&c.blocks[2].args), "{\"pattern\":\"\xC3\xA9\\\"\"}");
        CHECK(ai_chat_args_ok(&c.blocks[1]) && ai_chat_args_ok(&c.blocks[2]));
    }
    AiStrBuf slow = { 0 };                                  /* arguments one character at a time */
    ai_strbuf_puts(&slow, CALLS(START(0, "c", "list_files")));
    for (const char *s = "{'glob':'*.c'}"; *s; s++)
        ai_strbuf_printf(&slow, CALLS(PART(0, "%s%c")), *s == '\'' ? "\\" : "",
                         *s == '\'' ? '"' : *s);
    feed(&c, str(&slow), 1);
    CHECK(c.n == 2);
    CHECK_STR(str(&c.blocks[1].args), "{\"glob\":\"*.c\"}");
    ai_strbuf_free(&slow);

    /* Servers that bend the rules: no index, index 0 for all, no id, an object. */
    feed(&c, CALLS("{\"id\":\"a\",\"function\":{\"name\":\"list_files\",\"arguments\":\"{}\"}}")
             CALLS("{\"id\":\"b\",\"function\":{\"name\":\"list_files\",\"arguments\":\"{}\"}}"), 7);
    CHECK(c.n == 3);
    feed(&c, CALLS(START(0, "a", "list_files")) CALLS(PART(0, "{}"))
             CALLS(START(0, "b", "read_file")) CALLS(PART(0, "{}")), 7);
    CHECK(c.n == 3 && !strcmp(str(&c.blocks[1].args), "{}") && !strcmp(str(&c.blocks[2].args), "{}"));
    feed(&c, CALLS("{\"index\":0,\"function\":{\"name\":\"list_files\","
                   "\"arguments\":{\"glob\":\"x\"}}}"), 7);
    CHECK(c.n == 2 && ai_chat_name_calls(&c) == 0 && c.blocks[1].id.len > 0);
    CHECK_STR(str(&c.blocks[1].args), "{\"glob\":\"x\"}");
    ai_chat_free(&c);
}

/* ---- calls in the conversation ---------------------------------------------------------------------------- */

static AiBlock *call(AiChat *c, const char *id, const char *name, const char *args, const char *res)
{
    AiBlock *b = ai_chat_call(c, -1, id, name);
    CHECK(b != NULL);
    ai_strbuf_puts(&b->args, args);
    if (res) {
        ai_strbuf_puts(&b->text, res);
        ai_strbuf_puts(&b->title, "a.c:1-2");
        ai_strbuf_puts(&b->brief, "2 lines");
        b->done = 1;
    }
    return b;
}

static const char *request(const AiChat *c, const AiExtras *x)
{
    static char out[8192];
    AiConfig conf;
    AiStrBuf json = { 0 };
    AiJson j;
    ai_config_defaults(&conf);
    ai_chat_request(c, &conf, x, &json);
    CHECK(ai_json_parse(&j, json.s, json.len) == 0);
    long m = ai_json_at(&j, ai_json_get(&j, 0, "messages"), 1);
    snprintf(out, sizeof out, "%s", m >= 0 ? json.s + j.toks[m].start : "");
    ai_json_free(&j);
    ai_strbuf_free(&json);
    return out;
}

static void test_ai_call_request(void)
{
    AiChat c = { 0 };
    ai_chat_add(&c, AI_USER, "q", 1);
    c.step = 1;
    ai_chat_add(&c, AI_ASSISTANT, "look", 4);
    call(&c, "x", "read_file", "{\"path\":\"a.c\"}", "int a;");
    call(&c, "y", "read_file", "{\"pa", "Error: bad");      /* broken: sent as {} */
    ai_chat_add(&c, AI_NOTE, "ours", 4);
    c.step = 2;
    call(&c, "z", "list_files", "{}", "a.c");
    c.step = 3;
    ai_chat_add(&c, AI_ASSISTANT, "done", 4);
    ai_strbuf_puts(&c.blocks[0].pinned, "PINNED");
    CHECK_STR(request(&c, NULL),
              "{\"role\":\"user\",\"content\":\"PINNED\\n\\nq\"},"
              "{\"role\":\"assistant\",\"content\":\"look\",\"tool_calls\":["
              "{\"id\":\"x\",\"type\":\"function\",\"function\":{\"name\":\"read_file\","
              "\"arguments\":\"{\\\"path\\\":\\\"a.c\\\"}\"}},"
              "{\"id\":\"y\",\"type\":\"function\",\"function\":{\"name\":\"read_file\","
              "\"arguments\":\"{}\"}}]},"
              "{\"role\":\"tool\",\"tool_call_id\":\"x\",\"content\":\"int a;\"},"
              "{\"role\":\"tool\",\"tool_call_id\":\"y\",\"content\":\"Error: bad\"},"
              "{\"role\":\"assistant\",\"content\":null,\"tool_calls\":["
              "{\"id\":\"z\",\"type\":\"function\",\"function\":{\"name\":\"list_files\","
              "\"arguments\":\"{}\"}}]},"
              "{\"role\":\"tool\",\"tool_call_id\":\"z\",\"content\":\"a.c\"},"
              "{\"role\":\"assistant\",\"content\":\"done\"}]}");

    c.step = 4;                                             /* interrupted in the middle */
    ai_chat_add(&c, AI_USER, "r", 1);
    call(&c, "p", "list_files", "{}", "ran");
    call(&c, "w", "list_files", "{}", NULL);
    call(&c, "h", "read_file", "{\"path\":\"a", NULL);
    ai_chat_settle(&c, AI_INTERRUPTED_TEXT);
    const char *t = strstr(request(&c, NULL), "\"r\"");
    CHECK(t && strstr(t, "\"ran\"") && strstr(t, "\"content\":\"" AI_INTERRUPTED_TEXT "\"}]}"));
    CHECK(t && !strstr(t, "\"h\"") && ai_chat_next_call(&c) == NULL);
    ai_chat_free(&c);
}

static void test_ai_folds(void)
{
    AiChat c = { 0 };
    AiStrBuf t = { 0 };
    size_t first = 0;
    ai_chat_add(&c, AI_USER, "q", 1);
    c.step = 1;
    AiBlock *b = call(&c, "x", "read_file", "{}", "── you ──\n```\nlast\n\n");
    call(&c, "y", "list_files", "{}", "a.c");
    c.step = 2;
    ai_chat_add(&c, AI_ASSISTANT, "done", 4);
    b = &c.blocks[1];
    CHECK(b->folded);
#define HEAD "── you ───────────────────────\n\nq\n\n── ai ────────────────────────\n\n"
#define CLOSED " read_file a.c:1-2 (2 lines)\n"
#define NEXT "▸ list_files a.c:1-2 (2 lines)\n\ndone"
    ai_chat_text(&c, &t);
    CHECK_STR(str(&t), HEAD "▸" CLOSED NEXT);
    CHECK(ai_chat_call_at(&c, 6, &first) == 1 && first == 6);
    CHECK(ai_chat_call_at(&c, 7, &first) == 2 && first == 7);
    CHECK(ai_chat_call_at(&c, 5, &first) == c.n && ai_chat_call_at(&c, 8, &first) == c.n);
    CHECK(ai_chat_call_at(&c, 9, &first) == c.n && ai_chat_call_at(&c, 99, &first) == c.n);
    b->folded = 0;                                          /* indented: it cannot look like ours */
    ai_strbuf_clear(&t);
    ai_chat_text(&c, &t);
    CHECK_STR(str(&t), HEAD "▾" CLOSED "    ── you ──\n    ```\n    last\n" NEXT);
    CHECK(ai_chat_call_at(&c, 9, &first) == 1 && first == 6);
    CHECK(ai_chat_call_at(&c, 10, &first) == 2 && first == 10);
    b->done = 0;
    ai_strbuf_clear(&t);
    ai_chat_block_text(&c, 1, &t);
    CHECK(strstr(str(&t), "▸ read_file a.c:1-2 …") != NULL);
    ai_chat_free(&c);
    ai_strbuf_free(&t);
}

/* ---- pins ------------------------------------------------------------------------------------------------------ */

static const char *mentions(const char *s)
{
    static char out[300];
    AiMention m;
    size_t at = 0, n = 0;
    out[0] = '\0';
    while (ai_mention_next(s, strlen(s), &at, &m))
        n += (size_t)snprintf(out + n, sizeof out - n, "%c%.*s|", m.kind, (int)m.len, m.s);
    return out;
}

static void test_ai_mentions(void)
{
    CHECK_STR(mentions("see @src/a.c, (@b.h) and @term."), "@src/a.c|@b.h|@term|");
    CHECK_STR(mentions("@\"my file.txt\"! #selection #selection2 #selections #1"),
              "@my file.txt|#selection|#selection2|");
    CHECK_STR(mentions("me@x.org a#selection @ @, `@no` ```\n@no\n``` @yes"), "@yes|");
    CHECK_STR(mentions("it`s @a"), "@a|");
    CHECK_STR(mentions("```\n@no"), "");
    CHECK_STR(mentions("@\"open"), "");
}

static void test_ai_context(void)
{
    AiContext c = { 0 }, copy;
    AiStrBuf t = { 0 };
    ai_context_drawer(&c, &t);
    CHECK(strstr(str(&t), "Nothing is pinned") && ai_context_at(&c, 2) == 0);
    CHECK(ai_context_add(&c, 1, "@a.c", "a.c", "xxxx", 4) == 0);
    CHECK(ai_context_add(&c, 0, "#selection", "b.c:1-2", "sel", 3) == 0);
    CHECK(ai_context_add(&c, 0, "@term", "bash", "out", 3) == 0 && ai_context_bytes(&c) == 10);
    CHECK(ai_context_add(&c, 0, "@term", "bash", "newer", 5) == 0 && c.n == 3);
    ai_strbuf_clear(&t);
    ai_context_drawer(&c, &t);
    CHECK(strstr(str(&t), "\n\n@a.c  ~1 tok\n#selection  b.c:1-2  ~0 tok\n@term  bash  ~1 tok"));
    CHECK(ai_context_at(&c, 1) == 3 && ai_context_at(&c, 2) == 0 && ai_context_at(&c, 4) == 2);
    CHECK(ai_context_at(&c, 5) == 3 && ai_context_copy(&copy, &c) == 0);
    ai_context_drop(&c, 1);
    CHECK(c.n == 2 && copy.n == 3 && !ai_context_find(&c, "#selection"));
    CHECK_STR(str(&c.pins[1].text), "newer");
    while (c.n < AI_PINS_MAX) {
        char name[20];
        snprintf(name, sizeof name, "@%zu", c.n);
        CHECK(ai_context_add(&c, 0, name, "", "", 0) == 0);
    }
    CHECK(ai_context_add(&c, 0, "@more", "", "", 0) < 0 && c.n == AI_PINS_MAX);
    ai_strbuf_clear(&t);
    ai_context_put(&t, "x", "a\n```` b", 8);                /* the fence is longer */
    CHECK_STR(str(&t), "\n\n### x\n\n`````\na\n```` b\n`````");
    ai_context_free(&c);
    ai_context_free(&copy);
    ai_strbuf_free(&t);
}

void run_ai_tools_tests(void)
{
    RUN(test_ai_glob);
    RUN(test_ai_policy_rules);
    RUN(test_ai_ignore_like_git);
    RUN(test_ai_jail);
    RUN(test_ai_aiignore);
    RUN(test_ai_tools);
    RUN(test_ai_grep);
    RUN(test_ai_outline);
    RUN(test_ai_truncate);
    RUN(test_ai_call_pieces);
    RUN(test_ai_call_request);
    RUN(test_ai_folds);
    RUN(test_ai_mentions);
    RUN(test_ai_context);
}
