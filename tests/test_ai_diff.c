/* test_ai_diff.c — exact replacement, hunks and their text, the tools that edit: no editor. */
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ai_diff.h"
#include "ai_replace.h"
#include "ai_json.h"
#include "ai_tools.h"
#include "test.h"

static AiStrBuf sb(const char *s)
{
    AiStrBuf b = { 0 };
    ai_strbuf_puts(&b, s);
    return b;
}

static const char *str(const AiStrBuf *b) { return ai_strbuf_str(b); }

/* ---- matches ---------------------------------------------------------------------------- */

static size_t count(const char *s, const char *pat)
{
    size_t first;
    return ai_count_matches(s, strlen(s), pat, strlen(pat), &first);
}

static void test_replace_matches(void)
{
    size_t at = 99;
    CHECK(count("abc", "x") == 0 && count("", "x") == 0 && count("abc", "abcd") == 0);
    CHECK(count("abcabc", "bc") == 2 && count("aaaa", "aa") == 3); /* overlaps count */
    CHECK(count("abababa", "aba") == 3 && count("aabaaab", "aaab") == 1);
    CHECK(ai_count_matches("xxab", 4, "ab", 2, &at) == 1 && at == 2);
    unsigned seed = 3;
    for (int round = 0; round < 2000; round++) { /* against the plain way */
        char s[24], pat[5];
        size_t n, plen, want = 0, from = 0, got_at = 0;
        seed = seed * 1103515245u + 12345u;
        n = (seed >> 16) % 23, plen = 1 + (seed >> 24) % 4;
        for (size_t i = 0; i < n + plen; i++) {
            seed = seed * 1103515245u + 12345u;
            *(i < n ? &s[i] : &pat[i - n]) = (char)('a' + (seed >> 16) % 2);
        }
        for (size_t i = n; plen <= n && i-- > 0;)
            if (i + plen <= n && memcmp(s + i, pat, plen) == 0)
                want++, from = i;
        size_t got = ai_count_matches(s, n, pat, plen, &got_at);
        CHECK(got == want && (!want || got_at == from));
    }
}

static const char *replaced(const char *text, const char *old, const char *fresh)
{
    static char out[300];
    AiStrBuf t = sb(text), o = sb(old), f = sb(fresh), why = { 0 };
    size_t line = ai_replace(&t, &o, &f, &why);
    CHECK(!line == (why.len > 0) && (line || strcmp(str(&t), text) == 0));
    snprintf(out, sizeof out, "%zu|%s", line, line ? str(&t) : str(&why));
    ai_strbuf_free(&t);
    ai_strbuf_free(&o);
    ai_strbuf_free(&f);
    ai_strbuf_free(&why);
    return out;
}

static void test_replace(void)
{
    CHECK_STR(replaced("a\nb\nc\n", "b", "X\nY"), "2|a\nX\nY\nc\n");
    CHECK_STR(replaced("a\nb\n", "b\n", ""), "2|a\n");
    CHECK_STR(replaced("a\n", "a\n", ""), "1|");                     /* all of it */
    CHECK_STR(replaced("a\nb\n", "b\n", "b"), "2|a\nb");             /* byte for byte */
    CHECK_STR(replaced("a\nb", "a", "c"), "1|c\nb");
    CHECK(strstr(replaced("a\n", "", "y"), "0|old_str is empty"));
    CHECK(strstr(replaced("a\nb\n", "z", "y"), "0|old_str is not in the file"));
    CHECK(strstr(replaced("a\nb\na\n", "a", "y"), "0|old_str is in the file 2 times"));
    CHECK(strstr(replaced("aaa\n", "aa", "y"), "0|old_str is in the file 2 times"));
    CHECK(strstr(replaced("a\n", "a", "a"), "the same"));
    CHECK(strstr(replaced("a\r\nb\r\n", "a\nb", "y"), "\\r\\n"));
    CHECK_STR(replaced("a\r\nb\r\n", "a\r\nb", "y"), "1|y\r\n");
}

/* ---- hunks --------------------------------------------------------------------------------- */

static char *diff_of(const char *from, const char *to) /* malloc'd */
{
    AiStrBuf a = sb(from), b = sb(to), out = { 0 };
    AiHunks hs;
    CHECK(ai_diff_hunks(&a, &b, &hs) == 0);
    ai_diff_text("f.c", !from[0], &a, &b, &hs, &out);
    ai_strbuf_add(&out, "", 0);
    ai_hunks_free(&hs);
    ai_strbuf_free(&a);
    ai_strbuf_free(&b);
    return out.s;
}

static void test_diff_text(void)
{
#define HEAD "--- a/f.c\n+++ b/f.c\n"
    static const char *const cases[][3] = {
        { "1\n2\n3\n4\n5\n6\n7\n8\n9\n", "1\n2\n3\n4\nX\n6\n7\n8\n9\n",
          HEAD "@@ -2,7 +2,7 @@\n 2\n 3\n 4\n-5\n+X\n 6\n 7\n 8\n" },
        { "a\nb\n", "a\n", HEAD "@@ -1,2 +1,1 @@\n a\n-b\n" },
        { "a\n", "", HEAD "@@ -1,1 +0,0 @@\n-a\n" },
        { "", "a\nb\n", "--- /dev/null\n+++ b/f.c\n@@ -0,0 +1,2 @@\n+a\n+b\n" },
        { "1\n2\n3\n4\n5\n6\n7\n8\n", "X\n2\n3\n4\n5\n6\n7\nY\n", /* 6 lines between: one */
          HEAD "@@ -1,8 +1,8 @@\n-1\n+X\n 2\n 3\n 4\n 5\n 6\n 7\n-8\n+Y\n" },
        { "1\n2\n3\n4\n5\n6\n7\n8\n9\n", "X\n2\n3\n4\n5\n6\n7\n8\nY\n", /* 7: two */
          HEAD "@@ -1,4 +1,4 @@\n-1\n+X\n 2\n 3\n 4\n@@ -6,4 +6,4 @@\n 6\n 7\n 8\n-9\n+Y\n" },
        { "a\n", "a\n", HEAD },
    };
#undef HEAD
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char *got = diff_of(cases[i][0], cases[i][1]);
        CHECK_STR(got, cases[i][2]);
        free(got);
    }
}

static void test_diff_parse(void)
{
    static const char text[] =
        "--- a/x.c\n+++ b/x.c\n"
        "@@ -1,3 +1,3 @@\n a\n--- a/no.c\n+++ b/no.c\n b\n"           /* lines that look like names */
        "@@ -20,2 +20,3 @@\n c\n+new\n d\n"
        "--- /dev/null\n+++ b/my dir/y.c\n@@ -0,0 +1,1 @@\n+z";
    AiDiffPart p;
    static const struct {
        size_t row, at, old_line;
        const char *path;
    } want[] = {
        { 0, 2, 1, "x.c" }, { 2, 2, 1, "x.c" }, { 3, 2, 0, "x.c" }, { 4, 2, 1, "x.c" },
        { 5, 2, 2, "x.c" }, { 6, 2, 2, "x.c" }, { 7, 7, 20, "x.c" }, { 8, 7, 19, "x.c" },
        { 9, 7, 20, "x.c" }, { 10, 7, 20, "x.c" }, { 11, 13, 0, "my dir/y.c" },
        { 14, 13, 0, "my dir/y.c" },
    };
    for (size_t i = 0; i < sizeof want / sizeof want[0]; i++) {
        int ok = ai_diff_at(text, strlen(text), want[i].row, &p);
        CHECK(ok && p.row == want[i].at && p.path_len == strlen(want[i].path) &&
              memcmp(p.path, want[i].path, p.path_len) == 0);
        CHECK(ok && ai_diff_old_line(&p, want[i].row) == want[i].old_line);
    }
    CHECK(!ai_diff_at(text, strlen(text), 15, &p));
    static const char *const bad[] = {
        "No edits", "@@ -1 +1 @@\n-a\n+b", "+++ b/x\n@@ -1,2 +1,2 @@\n a", "+++ b/x\n@@ -0,1 +1 @@\n-a\n+b",
        "+++ b/x\n@@ -a +1 @@\n", "+++ b/x\n@@ -1,1 +1,1 @@\n?\n", "+++ b/x\n@@ -1,1 +1,0 @@\n+a\n",
        "+++ b/x\n@@ -1,99999999999999999999 +1 @@\n-a\n", "+++ b/x\n@@ ",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        AiDiffReader r = { .s = bad[i], .len = strlen(bad[i]) };
        CHECK(ai_diff_next(&r, &p) == -1);
    }
    AiDiffReader none = { .s = "", .len = 0 };
    CHECK(ai_diff_next(&none, &p) == 0);
}

static unsigned next(unsigned *seed, unsigned n)
{
    *seed = *seed * 1103515245u + 12345u;
    return (*seed >> 16) % n;
}

static void same(const AiStrBuf *a, const AiStrBuf *b)
{
    CHECK(!a->oom && a->len == b->len && memcmp(str(a), str(b), a->len) == 0);
}

/* Random texts: what was parsed is what was written, and hunks taken one at a
 * time in any order, accepted or rejected, end in `staged` or `base`. */
static void test_diff_random(void)
{
    unsigned seed = 11;
    for (int round = 0; round < 1500; round++) {
        AiStrBuf base = { 0 }, staged = { 0 };
        for (unsigned i = next(&seed, 40); i > 0; i--) {
            char line[3] = { (char)('a' + next(&seed, 6)), '\n', 0 };
            unsigned what = next(&seed, 12);
            if (what != 0)
                ai_strbuf_puts(&base, line);
            if (what != 1)
                ai_strbuf_puts(&staged, line);
            if (what == 2)
                ai_strbuf_puts(&staged, "new\n");
        }
        AiHunks hs;
        AiStrBuf text = { 0 }, out = { 0 };
        CHECK(ai_diff_hunks(&base, &staged, &hs) == 0);
        ai_diff_text("f", 0, &base, &staged, &hs, &text);
        AiDiffReader r = { .s = str(&text), .len = text.len };
        AiDiffPart p;
        size_t n = 0;
        while (ai_diff_next(&r, &p) == 1 && n < hs.n)
            n += memcmp(&p.h, &hs.h[n], sizeof p.h) == 0;
        CHECK(n == hs.n && ai_diff_next(&r, &p) == 0);
        ai_diff_apply(&base, &staged, hs.h, hs.n, &out);
        same(&out, &staged);
        ai_strbuf_free(&out);
        ai_strbuf_free(&text);

        AiStrBuf old = { 0 }, want = { 0 };
        int mode = round % 3; /* accept all, reject all, either */
        ai_strbuf_add(&old, str(&base), base.len);
        ai_strbuf_add(&want, str(&staged), staged.len);
        for (int steps = 0; hs.n && steps < 50; steps++) {
            AiHunk h = hs.h[next(&seed, (unsigned)hs.n)];
            if (mode == 0 || (mode == 2 && next(&seed, 2))) {
                ai_diff_apply(&base, &staged, &h, 1, &out);
                ai_strbuf_free(&base);
                base = out;
            } else {
                h = ai_hunk_reversed(h);
                ai_diff_apply(&staged, &base, &h, 1, &out);
                ai_strbuf_free(&staged);
                staged = out;
            }
            out = (AiStrBuf){ 0 };
            size_t left = hs.n;
            ai_hunks_free(&hs);
            CHECK(ai_diff_hunks(&base, &staged, &hs) == 0 && hs.n < left);
        }
        same(&base, &staged);
        if (mode != 2)
            same(&base, mode == 0 ? &want : &old);
        ai_strbuf_free(&old);
        ai_strbuf_free(&want);
        ai_strbuf_free(&base);
        ai_strbuf_free(&staged);
        ai_hunks_free(&hs);
    }
}

/* ---- edit_file, and what the other tools then see --------------------------------------------- */

static const char *run(const AiToolEnv *env, const char *name, const char *args)
{
    static char out[2000];
    AiToolResult r;
    ai_tool_run(env, name, args, strlen(args), &r);
    snprintf(out, sizeof out, "%s", str(&r.text));
    CHECK(r.failed == (strncmp(out, "Error: ", 7) == 0) && !(r.failed && r.edited));
    ai_tool_result_free(&r);
    return out;
}

static char *live_one(void *ctx, const char *full, size_t *len)
{
    const char *slash = strrchr(full, '/');
    if (strcmp(slash, "/open.c") != 0)
        return NULL;
    *len = strlen(ctx);
    return strdup(ctx);
}

/* One hunk of files that may not end with a \n. */
static const char *one(const char *from, const char *to, size_t i)
{
    static char got[200];
    AiStrBuf a = sb(from), b = sb(to), aw = sb(from), bw = sb(to), out = { 0 };
    AiHunks hs;
    ai_text_whole(&aw);
    ai_text_whole(&bw);
    CHECK(ai_diff_hunks(&aw, &bw, &hs) == 0 && i < hs.n);
    ai_diff_apply_one(&a, &b, hs.h[i], &out);
    snprintf(got, sizeof got, "%s", str(&out));
    ai_hunks_free(&hs);
    ai_strbuf_free(&a);
    ai_strbuf_free(&b);
    ai_strbuf_free(&aw);
    ai_strbuf_free(&bw);
    ai_strbuf_free(&out);
    return got;
}

static void test_diff_apply_one(void)
{
#define MID "2\n3\n4\n5\n6\n7\n8\n"
    CHECK_STR(one("1\n" MID "9", "X\n" MID "Y", 0), "X\n" MID "9");
    CHECK_STR(one("1\n" MID "9", "X\n" MID "Y\n", 0), "X\n" MID "9");
    CHECK_STR(one("1\n" MID "9", "X\n" MID "Y\n", 1), "1\n" MID "Y\n");
    CHECK_STR(one("1\n" MID "9\n", "X\n" MID "Y", 1), "1\n" MID "Y");
    CHECK_STR(one("1\n" MID "9\n", "X\n" MID "Y", 0), "X\n" MID "9\n");
    CHECK_STR(one("a", "", 0), "");
#undef MID
}

static void test_diff_notes(void)
{
    const char *d = "--- a/x\n+++ b/x\n\\ mode\n--- a/y\n+++ b/y\n\\ gone\n@@ -1,1 +0,0 @@\n-a\n";
    AiDiffReader r = { .s = d, .len = strlen(d) };
    AiDiffPart p;
    CHECK(ai_diff_next(&r, &p) == 1 && p.note && p.row == 2 && p.rows == 1 && p.path[0] == 'x');
    CHECK(ai_diff_next(&r, &p) == 1 && !p.note && p.row == 6 && p.path[0] == 'y' && p.h.old_n == 1);
    CHECK(ai_diff_next(&r, &p) == 0);
    CHECK(ai_diff_at(d, strlen(d), 0, &p) == 1 && p.note);
    CHECK(ai_diff_at(d, strlen(d), 4, &p) == 1 && !p.note);
}

#define FILE_AT(name) (snprintf(p, sizeof p, "%s/" name, dir), p)
#define EDIT(path, old, new) \
    run(&env, "edit_file", "{\"path\":\"" path "\",\"old_str\":\"" old "\",\"new_str\":\"" new "\"}")
#define EDITS(path, list) run(&env, "edit_file", "{\"path\":\"" path "\",\"edits\":[" list "]}")
#define E(old, new) "{\"old_str\":\"" old "\",\"new_str\":\"" new "\"}"
#define WRITE(path, text) \
    run(&env, "write_file", "{\"path\":\"" path "\",\"content\":\"" text "\"}")
#define DELETE(path) run(&env, "delete_file", "{\"path\":\"" path "\"}")

/* In a folder of its own, outside of any git repository: the files change. */
static void test_edit_tools(void)
{
    char dir[] = "/tmp/soap-nogit-XXXXXX", p[100];
    CHECK(mkdtemp(dir) != NULL);
    char *root = realpath(dir, NULL);
    AiWorktree w;
    AiStrBuf why = { 0 };
    CHECK(ai_worktree_open(&w, root, "x", NULL, 0, &why) == 0 && w.kind == AI_WT_SNAPSHOT);
    AiToolEnv env = { .root = root, .live = live_one, .ctx = (char[]){ "typed\n" }, .work = &w,
                      .stage = 1 };
    write_file(FILE_AT("a.c"), "one\ntwo\none");
    write_file(FILE_AT("open.c"), "disk\n");
    write_file(FILE_AT(".env"), "K=1\n");
    write_file(FILE_AT(".aiignore"), "secret*\n");

    CHECK(strstr(EDIT("a.c", "three", "x"), "Error: old_str is not in the file"));
    CHECK(strstr(EDIT("a.c", "one", "x"), "Error: old_str is in the file 2 times"));
    CHECK(strstr(EDIT("a.c", "", "x"), "Error: old_str is empty"));
    CHECK(strstr(EDIT("open.c", "disk", "x"), "unsaved edits"));
    CHECK(strstr(WRITE("open.c", "x"), "unsaved edits") && strstr(DELETE("open.c"), "unsaved"));
    CHECK(strstr(EDIT("new.c", "x", "y"), "Error: there is no such file"));
    CHECK(strstr(EDIT(".env", "K", "x"), "blocked by") && strstr(DELETE(".env"), "blocked by"));
    CHECK(strstr(WRITE("secret.c", "x"), "blocked by"));
    CHECK(strstr(EDIT(".aiignore", "secret", "x"), "only the user"));
    CHECK(strstr(DELETE(".aiignore"), "only the user"));
    CHECK(strstr(WRITE(".gitignore", "x"), "only the user"));
    CHECK(strstr(WRITE("sub/.gitignore", "x"), "only the user"));
    CHECK(strstr(WRITE(".soap-ai.conf", "x"), "only the user"));
    CHECK(strstr(WRITE(".git/config", "x"), "Error: ") && strstr(DELETE("nothing.c"), "no such file"));
    CHECK(strstr(WRITE("../x.c", "x"), "Error: ") && strstr(WRITE("/tmp/x.c", "x"), "Error: "));
    CHECK(strstr(run(&env, "edit_file", "{\"path\":\"a.c\",\"old_str\":\"two\"}"), "needs old_str and new_str"));
    CHECK(strstr(run(&env, "edit_file", "{\"path\":\"a.c\",\"edits\":[]}"), "must be an array"));
    CHECK(strstr(run(&env, "edit_file", "{\"path\":\"a.c\",\"edits\":\"two\"}"), "must be an array"));
    CHECK(strstr(run(&env, "write_file", "{\"path\":\"b.c\"}"), "missing argument: content"));
    CHECK(w.snaps.n == 0);

    /* all or nothing */
    CHECK(strstr(EDITS("a.c", E("two", "2") "," E("nope", "x")), "edit 2: old_str is not in the file"));
    CHECK_STR(read_file(FILE_AT("a.c")), "one\ntwo\none");
    CHECK_STR(EDITS("a.c", E("two", "2\\n2b") "," E("2b\\none", "2b\\nlast")),
              "Edited a.c (+3 -2)\n@@ -1,3 +1,4 @@\n    1 | one\n-   2 | two\n-   3 | one\n"
              "+   2 | 2\n+   3 | 2b\n+   4 | last\n");
    CHECK_STR(read_file(FILE_AT("a.c")), "one\n2\n2b\nlast");
    CHECK(strstr(WRITE("deep/er/new.c", "fresh();\\n"), "Wrote the new file deep/er/new.c (1 lines)"));
    CHECK_STR(read_file(FILE_AT("deep/er/new.c")), "fresh();\n");
    CHECK(strstr(run(&env, "read_file", "{\"path\":\"a.c\",\"start_line\":4}"), "   4 | last"));
    CHECK(strstr(run(&env, "search_grep", "{\"pattern\":\"fresh\"}"), "deep/er/new.c:1: fresh();"));
    CHECK(strstr(DELETE("a.c"), "Deleted a.c") && access(FILE_AT("a.c"), F_OK) < 0);
    CHECK(w.snaps.n == 2);
    CHECK_STR(str(&w.snaps.c[0].base), "one\ntwo\none");

    AiStrBuf names = { 0 };
    CHECK(ai_snapshot_revert(&w, &names, &why) == 0 && !names.len);       /* all as it was */
    CHECK_STR(read_file(FILE_AT("a.c")), "one\ntwo\none");
    CHECK(access(FILE_AT("deep/er/new.c"), F_OK) < 0 && w.snaps.n == 0);

    env.stage = 0;                                                        /* PLAN */
    CHECK(strstr(EDIT("a.c", "two", "2"), "Error: there is no such tool in SCOPE mode"));
    CHECK(strstr(DELETE("a.c"), "Error: there is no such tool in SCOPE mode"));
    AiStrBuf json = { 0 }, stage = { 0 };
    ai_tools_json(&json, AI_API_OPENAI, 0, 0);
    ai_tools_json(&stage, AI_API_OPENAI, 1, 0);
    CHECK(!strstr(str(&json), "edit_file") && !strstr(str(&json), "write_file"));
    CHECK(strstr(str(&stage), "\"name\":\"edit_file\"") && strstr(str(&stage), "\"name\":\"delete_file\""));
    AiJson j;
    CHECK(ai_json_parse(&j, str(&stage), stage.len) == 0);                /* the long schema, too */
    ai_json_free(&j);
    ai_strbuf_free(&json);
    ai_strbuf_free(&stage);
    ai_strbuf_free(&names);
    ai_strbuf_free(&why);
    ai_worktree_free(&w);
    rmdir(FILE_AT("deep/er"));
    rmdir(FILE_AT("deep"));
    unlink(FILE_AT("a.c"));
    unlink(FILE_AT("open.c"));
    unlink(FILE_AT(".env"));
    unlink(FILE_AT(".aiignore"));
    CHECK(rmdir(dir) == 0);
    free(root);
}

void run_ai_diff_tests(void)
{
    RUN(test_replace_matches);
    RUN(test_replace);
    RUN(test_diff_text);
    RUN(test_diff_parse);
    RUN(test_diff_random);
    RUN(test_diff_apply_one);
    RUN(test_diff_notes);
    RUN(test_edit_tools);
}
