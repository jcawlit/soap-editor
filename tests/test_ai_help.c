/* test_ai_help.c — an editor in AI mode with a fake curl (a script each test
 * writes), for test_ai_ui.c and test_ai_agent.c. No network. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "actions.h"
#include "ai.h"
#include "ai_git.h"
#include "ai_ui.h"
#include "commands.h"
#include "editor.h"
#include "editor_alert.h"
#include "editor_refresh.h"
#include "keymap.h"
#include "render.h"
#include "syntax.h"
#include "term.h"
#include "test.h"
#include "test_ai_help.h"

void conf(const char *extra)
{
    char path[1024], text[600];
    CHECK(ai_config_path(path, sizeof path) == 0 && conf_make_parent_dirs(path) == 0);
    snprintf(text, sizeof text, "[provider]\nmodel = maker/tiny\napi_key_env = " KEY_VAR "\n%s",
             extra);
    write_file(path, text);
    setenv(KEY_VAR, SECRET, 1);
}

/* A stand-in for curl: it keeps what it was given, then runs `then`. */
const char *fake_curl(const char *then)
{
    static char path[1024];
    char text[4096];
    snprintf(path, sizeof path, "%s", tmp_path("fakecurl"));
    snprintf(text, sizeof text,
             "#!/bin/sh\nd='%s'\nprintf '%%s\\n' \"$@\" > \"$d/args\"\n"
             "cat /dev/fd/3 > \"$d/conf\"\nenv > \"$d/env\"\n%s\n", tmp_path("ai"), then);
    mkdir(tmp_path("ai"), 0700);
    write_file(path, text);
    chmod(path, 0700);
    return path;
}

void canned(const char *sse) { write_file(tmp_path("ai/sse"), sse); }

/* An editor on a file, in AI mode, with that curl. */
SoapEditor *ai_editor(const char *script)
{
    conf("");
    write_file(tmp_path("code.c"), "int a;\nint b;\nint c;\n");
    SoapEditor *ed = editor_in(tmp_path("code.c"));
    ed->screen_cols = 140;
    command(ed, "ai");
    CHECK(ed->ai != NULL && !ed->msg_error);
    if (ed->ai) {
        ed->ai->curl = fake_curl(script);
        ed->ai->mode = AI_RUN; /* most tests are about edits; SCOPE has its own */
    }
    return ed;
}

const char *git_says(const char *dir, const char *a, const char *b, const char *c)
{
    static char said[4000];
    AiGit g = { .cwd = dir };
    AiStrBuf out = { 0 };
    int rc = ai_git_line(&g, &out, &out, a, b, c, NULL);
    snprintf(said, sizeof said, "%s%s", rc ? "FAILED: " : "", ai_strbuf_str(&out));
    ai_strbuf_free(&out);
    return said;
}

void make_repo(void)
{
    char dir[1024], cache[1024];
    snprintf(dir, sizeof dir, "%s", tmp_path("repo"));
    rm_rf(dir);
    snprintf(cache, sizeof cache, "%s/.cache/soap", getenv("HOME")); /* the last one's worktrees */
    rm_rf(cache);
    mkdir(dir, 0700);
    mkdir(IN_REPO("sub"), 0700);
    write_file(IN_REPO("code.c"), TEN);
    write_file(IN_REPO("other.c"), "x\ny\n");
    write_file(IN_REPO("sub/in.c"), "in\n");
    write_file(IN_REPO(".gitignore"), "node_modules/\n");
    CHECK(!has(git_says(dir, "init", "-q", NULL), "FAILED"));
    CHECK(!has(git_says(dir, "add", "-A", NULL), "FAILED"));
    CHECK(!has(git_says(dir, "commit", "-q", "-mone"), "FAILED"));
}

SoapEditor *repo_editor(const char *script)
{
    conf("");
    make_repo();
    SoapEditor *ed = editor_in(IN_REPO("code.c"));
    ed->screen_cols = 140;
    command(ed, "ai");
    CHECK(ed->ai != NULL && !ed->msg_error);
    if (ed->ai) {
        ed->ai->curl = fake_curl(script);
        ed->ai->mode = AI_RUN; /* most tests are about edits; SCOPE has its own */
    }
    return ed;
}

/* One turn of main.c's loop, as far as AI mode is concerned. */
void spin_once(SoapEditor *ed)
{
    struct pollfd fds[AI_POLL_FDS];
    ai_poll_fill(ed, fds);
    if (poll(fds, AI_POLL_FDS, ai_timeout(ed) < 0 ? 100 : ai_timeout(ed)) > 0)
        ai_pump(ed, fds);
    editor_alert_tick(ed, now_ms());
    ai_tick(ed, now_ms());
}

/* Until the turn is over; 0 if it takes over 10 s. */
int spin(SoapEditor *ed)
{
    for (long long end = now_ms() + 10000; ed->ai->state != AI_IDLE;) {
        if (now_ms() > end)
            return 0;
        spin_once(ed);
    }
    return 1;
}

/* Send what is in the Prompt: Enter, after leaving INSERT if need be. */
void send_prompt(SoapEditor *ed)
{
    if (ed->mode == MODE_INSERT)
        keymap_handle(ed, KEY_ESC);
    keymap_handle(ed, KEY_ENTER);
}

const char *transcript(const SoapEditor *ed) { return text_of(ed->ai->transcript); }

int spin_until(SoapEditor *ed, const char *shown)
{
    for (long long end = now_ms() + 10000; !strstr(transcript(ed), shown);) {
        if (now_ms() > end)
            return 0;
        spin_once(ed);
    }
    return 1;
}

void finish(SoapEditor *ed)
{
    editor_free(ed);
    CHECK(no_children());
}

int drawn(SoapEditor *ed, const char *s)
{
    ABuf ab = { 0 };
    editor_scroll(ed);
    render_frame(ed, &ab);
    ab_append(&ab, "", 1);
    int found = strstr(ab.data, s) != NULL;
    ab_free(&ab);
    return found;
}

/* The Transcript is always what the conversation says. */
void check_in_step(const SoapEditor *ed)
{
    AiStrBuf want = { 0 };
    ai_chat_text(&ed->ai->chat, &want);
    CHECK_STR(transcript(ed), ai_strbuf_str(&want));
    ai_strbuf_free(&want);
}

/* ---- turns of several requests ---- */

/* Request n gets sse<n>, and is kept as body<n>. */
#define STEPS "n=$(cat \"$d/n\" 2>/dev/null || echo 0)\nn=$((n+1))\necho $n > \"$d/n\"\n" \
              "cat > \"$d/body$n\"\ncat \"$d/sse$n\"" OK_STATUS

void answer(int n, const char *sse)
{
    char name[32];
    snprintf(name, sizeof name, "ai/sse%d", n);
    write_file(tmp_path(name), sse);
}

const char *body(int n)
{
    char name[32];
    snprintf(name, sizeof name, "ai/body%d", n);
    return read_file(tmp_path(name));
}

void ask(SoapEditor *ed, const char *text)
{
    if (ed->mode != MODE_INSERT)
        ai_ui_focus_prompt(ed);
    type(ed, "i");
    type(ed, text);
    send_prompt(ed);
}

static void fresh_steps(void)
{
    unlink(tmp_path("ai/n"));
    for (int i = 1; i < 10; i++) { /* not another test's */
        char name[32];
        snprintf(name, sizeof name, "ai/body%d", i);
        unlink(tmp_path(name));
    }
}

SoapEditor *agent_editor(void)
{
    fresh_steps();
    return ai_editor(STEPS);
}

SoapEditor *repo_agent_editor(void)
{
    fresh_steps();
    return repo_editor(STEPS);
}

int has(const char *s, const char *want) { return strstr(s, want) != NULL; }

size_t count_of(const char *s, const char *what)
{
    size_t n = 0;
    while ((s = strstr(s, what)) != NULL) {
        n++;
        s++;
    }
    return n;
}

size_t pane_with(const SoapEditor *ed, const Buffer *b)
{
    const Workspace *w = layout_ws(&ed->layout);
    for (size_t i = 0; i < w->npanes; i++)
        if (w->panes[i].view.buf == b)
            return i;
    return SIZE_MAX;
}

void focus(SoapEditor *ed, const Buffer *b)
{
    size_t at = pane_with(ed, b);
    CHECK(at != SIZE_MAX);
    if (at != SIZE_MAX)
        layout_focus_pane(&ed->layout, at);
}

size_t viewer(const SoapEditor *ed)
{
    const Workspace *w = layout_ws(&ed->layout);
    const AiSession *ai = ed->ai;
    for (size_t i = 0; i < w->npanes; i++) {
        const Buffer *b = w->panes[i].view.buf;
        if (b != ai->transcript && b != ai->prompt && b != ai->mission)
            return i;
    }
    return SIZE_MAX;
}

void focus_viewer(SoapEditor *ed)
{
    size_t at = viewer(ed);
    CHECK(at != SIZE_MAX);
    if (at != SIZE_MAX)
        layout_focus_pane(&ed->layout, at);
}
