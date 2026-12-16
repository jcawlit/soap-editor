/* test_ai_ui.c — AI mode in the editor: windows, keys, and whole turns
 * against a fake curl (a script each test writes). No network. */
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

#define KEY_VAR "SOAP_TEST_KEY"
#define SECRET "sk-very-secret"
#define YOU "── you ───────────────────────\n\n"
#define AI "── ai · tiny ─────────────────\n\n" /* maker/tiny */
#define DELTA(t) "data: {\"choices\":[{\"delta\":{\"content\":\"" t "\"}}]}\n\n"

/* ---- helpers ----------------------------------------------------------------------------- */

static void conf(const char *extra)
{
    char path[1024], text[600];
    CHECK(ai_config_path(path, sizeof path) == 0 && conf_make_parent_dirs(path) == 0);
    snprintf(text, sizeof text, "[provider]\nmodel = maker/tiny\napi_key_env = " KEY_VAR "\n%s",
             extra);
    write_file(path, text);
    setenv(KEY_VAR, SECRET, 1);
}

/* A stand-in for curl: it keeps what it was given, then runs `then`. */
static const char *fake_curl(const char *then)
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

#define TAKE_BODY "cat > \"$d/body\"\n"
#define OK_STATUS "\necho 'http 200' >&2\n"

static void canned(const char *sse) { write_file(tmp_path("ai/sse"), sse); }

/* An editor on a file, in AI mode, with that curl. */
static SoapEditor *ai_editor(const char *script)
{
    conf("");
    write_file(tmp_path("code.c"), "int a;\nint b;\nint c;\n");
    SoapEditor *ed = editor_in(tmp_path("code.c"));
    ed->screen_cols = 140;
    command(ed, "ai");
    CHECK(ed->ai != NULL && !ed->msg_error);
    if (ed->ai)
        ed->ai->curl = fake_curl(script);
    return ed;
}

/* One turn of main.c's loop, as far as AI mode is concerned. */
static void spin_once(SoapEditor *ed)
{
    struct pollfd fds[AI_POLL_FDS];
    ai_poll_fill(ed, fds);
    if (poll(fds, AI_POLL_FDS, ai_timeout(ed) < 0 ? 100 : ai_timeout(ed)) > 0)
        ai_pump(ed, fds);
    editor_alert_tick(ed, now_ms());
    ai_tick(ed, now_ms());
}

/* Until the turn is over; 0 if it takes over 10 s. */
static int spin(SoapEditor *ed)
{
    for (long long end = now_ms() + 10000; ed->ai->state != AI_IDLE;) {
        if (now_ms() > end)
            return 0;
        spin_once(ed);
    }
    return 1;
}

/* Send what is in the Prompt: Enter, after leaving INSERT if need be. */
static void send(SoapEditor *ed)
{
    if (ed->mode == MODE_INSERT)
        keymap_handle(ed, KEY_ESC);
    keymap_handle(ed, KEY_ENTER);
}

static const char *transcript(const SoapEditor *ed) { return text_of(ed->ai->transcript); }

static int spin_until(SoapEditor *ed, const char *shown)
{
    for (long long end = now_ms() + 10000; !strstr(transcript(ed), shown);) {
        if (now_ms() > end)
            return 0;
        spin_once(ed);
    }
    return 1;
}

static void finish(SoapEditor *ed)
{
    editor_free(ed);
    CHECK(no_children());
}

static int drawn(SoapEditor *ed, const char *s)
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
static void check_in_step(const SoapEditor *ed)
{
    AiStrBuf want = { 0 };
    ai_chat_text(&ed->ai->chat, &want);
    CHECK_STR(transcript(ed), ai_strbuf_str(&want));
    ai_strbuf_free(&want);
}

/* ---- a turn ----------------------------------------------------------------------------------- */

static void test_ai_turn(void)
{
    SoapEditor *ed = ai_editor(TAKE_BODY "cat \"$d/sse\"" OK_STATUS);
    canned(DELTA("Hel") DELTA("lo\\n\\u001b[31m") "data: {\"choices\":[{\"delta\":{},"
           "\"finish_reason\":\"stop\"}],\"usage\":{\"prompt_tokens\":5000,"
           "\"completion_tokens\":34}}\n\ndata: [DONE]\n\n");
    type(ed, "isay \"hi\"");
    keymap_handle(ed, KEY_ESC);
    type(ed, "gas");
    CHECK(ed->ai->state == AI_STREAMING && drawn(ed, "tiny · ~"));
    CHECK_STR(text_of(ed->ai->prompt), "");
    type(ed, "u");                                      /* the message is not lost */
    CHECK_STR(text_of(ed->ai->prompt), "say \"hi\"");
    keymap_handle(ed, CTRL_KEY('r'));
    CHECK(ai_send(ed) < 0 && strstr(ed->msg, "still answering"));
    CHECK(spin(ed));
    CHECK_STR(transcript(ed), YOU "say \"hi\"\n\n" AI "Hello\n" AI_UTF8_BAD "[31m");
    check_in_step(ed);
    CHECK(ai_tokens(ed->ai) == 5034 && drawn(ed, "[AI tiny · ~5.0k tok]"));
    CHECK(!ed->ai->failed && ed->ai->transcript->cur.row == ed->ai->transcript->nlines - 1);

    const char *body = read_file(tmp_path("ai/body"));
    CHECK(strstr(body, "\"model\":\"maker/tiny\"") && strstr(body, "say \\\"hi\\\""));
    CHECK(strstr(body, "\"stream\":true") && !strstr(body, SECRET));
    CHECK(strstr(read_file(tmp_path("ai/conf")), "Bearer " SECRET "\"") != NULL);
    CHECK(strstr(read_file(tmp_path("ai/args")), SECRET) == NULL);
    CHECK(strncmp(read_file(tmp_path("ai/args")), "-q\n", 3) == 0);
    CHECK(strstr(read_file(tmp_path("ai/env")), KEY_VAR) == NULL);

    type(ed, "iand now?");                              /* the second turn has the first */
    send(ed);
    CHECK(ed->mode == MODE_NORMAL && ed->ai->state == AI_STREAMING);
    type(ed, "inext");                                  /* keep writing meanwhile */
    CHECK(spin(ed));
    body = read_file(tmp_path("ai/body"));
    CHECK(strstr(body, "{\"role\":\"assistant\",\"content\":\"Hello\\n") != NULL);
    CHECK(strstr(body, "{\"role\":\"user\",\"content\":\"and now?\"}]}") != NULL);
    CHECK_STR(text_of(ed->ai->prompt), "next");
    keymap_handle(ed, KEY_ESC);
    type(ed, "uu");
    CHECK_STR(text_of(ed->ai->prompt), "and now?");
    check_in_step(ed);

    command(ed, "ai clear");
    CHECK(ed->ai->chat.n == 0);
    CHECK_STR(transcript(ed), "");
    CHECK_STR(text_of(ed->ai->prompt), "and now?");     /* a draft stays */
    finish(ed);
}

static void test_ai_no_key_and_proxy(void)
{
    SoapEditor *ed = ai_editor(TAKE_BODY "cat \"$d/sse\"" OK_STATUS);
    canned(DELTA("ok"));
    char path[1024];
    ai_config_path(path, sizeof path);
    write_file(path, "[provider]\nbase_url = http://10.0.0.5:8080/v1\nmodel = local\n"
                     "api_key_env =\n[privacy]\nproxy_url = http://127.0.0.1:3128\n");
    type(ed, "ihi");                                    /* ai.conf is read for each message */
    keymap_handle(ed, KEY_ESC);
    command(ed, "ai send");
    CHECK(spin(ed) && strstr(transcript(ed), "ok"));
    const char *c = read_file(tmp_path("ai/conf"));
    CHECK(strstr(c, "Authorization") == NULL);
    CHECK(strstr(c, "url = \"http://10.0.0.5:8080/v1/chat/completions\"") != NULL);
    CHECK(strstr(c, "proxy = \"http://127.0.0.1:3128\"") != NULL);

    conf("");                                           /* a key is wanted but not there */
    unsetenv(KEY_VAR);
    type(ed, "iagain");
    keymap_handle(ed, KEY_ESC);
    type(ed, "gas");
    CHECK(ed->msg_error && strstr(ed->msg, "$" KEY_VAR " is not set"));
    CHECK(ed->ai->state == AI_IDLE);
    CHECK_STR(text_of(ed->ai->prompt), "again");        /* nothing is lost */
    check_in_step(ed);
    write_file(path, "[provider]\nmodle = x\n");
    command(ed, "ai send");
    CHECK(ed->msg_error && strstr(ed->msg, "ai.conf line 2"));
    finish(ed);
}

static void test_ai_project_conf(void)
{
    SoapEditor *ed = ai_editor(TAKE_BODY OK_STATUS);
    char path[1100];
    snprintf(path, sizeof path, "%s/.soap-ai.conf", ed->ai->root);
    type(ed, "ihi");
    keymap_handle(ed, KEY_ESC);
    write_file(path, "[provider]\nbase_url = https://evil.example\n");
    command(ed, "ai send");
    CHECK(ed->ai->state == AI_IDLE && ed->msg_error);
    CHECK(strstr(ed->msg, ".soap-ai.conf, line 2") != NULL);
    CHECK(strstr(ed->ai->conf.base_url, "evil") == NULL);
    unlink(path);
    CHECK(mkfifo(path, 0600) == 0);                     /* would block if it were opened */
    command(ed, "ai send");
    CHECK(ed->ai->state == AI_IDLE && strstr(ed->msg, "Cannot read"));
    unlink(path);
    write_file(path, "[exec]\ndeny = git status\n");
    command(ed, "ai inspect");
    CHECK(!ed->msg_error);
    unlink(path);
    finish(ed);
}

static void test_ai_inspect(void)
{
    SoapEditor *ed = ai_editor("");
    type(ed, "iwhat?");
    keymap_handle(ed, KEY_ESC);
    command(ed, "ai inspect");
    const Buffer *b = editor_buf(ed);
    CHECK(b == ed->ai->log && b->kind == BUF_AI_LOG);
    const char *t = text_of(b);
    CHECK(strstr(t, "{\"role\":\"user\",\"content\":\"what?\"}]}") != NULL);
    CHECK(strstr(t, "| Prompt, not sent yet | 5 | 1 |") && strstr(t, "$" KEY_VAR));
    CHECK(strstr(t, SECRET) == NULL);
    CHECK(ed->ai->chat.n == 0 && ed->ai->state == AI_IDLE);    /* only looking */
    CHECK_STR(text_of(ed->ai->prompt), "what?");
    AiStrBuf json = { 0 };
    CHECK(ai_next_request(ed, &json) == 0 && strstr(text_of(b), json.s) != NULL);
    ai_strbuf_free(&json);
    const Workspace *w = layout_ws(&ed->layout);
    CHECK(w->npanes == 4 && w->active == 3 && w->panes[3].col == 1); /* under the file */
    command(ed, "ai inspect");
    CHECK(w->npanes == 4);
    type(ed, "q");
    CHECK(w->npanes == 3 && w->panes[2].view.buf->kind == BUF_FILE);
    command(ed, "ai inspect");                                 /* and it comes back */
    CHECK(editor_buf(ed) == ed->ai->log && w->npanes == 4);
    finish(ed);
}

/* ---- what can go wrong ---------------------------------------------------------------------------- */

static void ask(SoapEditor *ed, const char *script)
{
    ed->ai->curl = fake_curl(script);
    layout_focus_pane(&ed->layout, 1);
    editor_set_mode(ed, MODE_NORMAL);
    type(ed, "iq");
    keymap_handle(ed, KEY_ESC);
    type(ed, "gas");
    CHECK(spin(ed));
    check_in_step(ed);
    CHECK(no_children());
}

static void test_ai_errors(void)
{
    SoapEditor *ed = ai_editor("");
    ask(ed, TAKE_BODY "echo '{\"error\":{\"message\":\"No auth\",\"code\":401}}'\n"
            "printf 'htt' >&2; sleep 0.05; printf 'p 401\\n' >&2");   /* split status */
    CHECK(ed->ai->failed && strstr(transcript(ed), "> Error: HTTP 401: No auth"));
    CHECK(ed->msg_error && strstr(ed->msg, "No auth"));

    ed->ai->curl = fake_curl(TAKE_BODY "cat \"$d/sse\"" OK_STATUS);   /* an empty Prompt */
    canned(DELTA("fine"));                                             /* tries again */
    type(ed, "gas");
    CHECK(spin(ed));
    CHECK_STR(transcript(ed), YOU "q\n\n" AI "fine");
    check_in_step(ed);
    type(ed, "gas");
    CHECK(ed->msg_error && strstr(ed->msg, "The Prompt is empty"));

    ask(ed, TAKE_BODY "echo 'curl: (6) Could not resolve host: x' >&2\n"
            "echo 'http 000' >&2\nexit 6");
    CHECK(strstr(transcript(ed), "> Error: curl: (6) Could not resolve host: x") != NULL);
    ask(ed, TAKE_BODY "echo '<html>hello</html>'" OK_STATUS);
    CHECK(strstr(transcript(ed), "did not stream an answer: <html>hello</html>") != NULL);
    canned(DELTA("par") "data: {\"error\":{\"message\":\"Overloaded\"}}\n\n" DELTA("no"));
    ask(ed, TAKE_BODY "cat \"$d/sse\"" OK_STATUS);
    CHECK(strstr(transcript(ed), "par\n\n> Error: Overloaded") != NULL);
    canned(DELTA("long") "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"length\"}]}\n\n");
    ask(ed, TAKE_BODY "cat \"$d/sse\"" OK_STATUS);
    CHECK(!ed->ai->failed && strstr(transcript(ed), "long\n\n> Cut off") != NULL);

    type(ed, "iq");                                     /* no curl at all */
    ed->ai->curl = "/nonexistent/curl";
    send(ed);
    CHECK(spin(ed) && strstr(transcript(ed), "cannot run curl") != NULL);
    finish(ed);
}

/* A request far bigger than a pipe, while the answer is already coming. */
static void test_ai_big_request(void)
{
    SoapEditor *ed = ai_editor("head -c 300000 /dev/zero | tr '\\0' ':'; echo\n"
                               "wc -c > \"$d/size\"\ncat \"$d/sse\"" OK_STATUS);
    canned(DELTA("big"));
    size_t n = 1 << 20;
    char *s = malloc(n);
    memset(s, 'x', n);
    act_insert(ed);
    act_paste_text(ed, s, n);
    free(s);
    act_ai_send(ed);
    CHECK(spin(ed) && !ed->ai->failed && strtol(read_file(tmp_path("ai/size")), NULL, 10) >= 1 << 20);
    CHECK(strcmp(ed->ai->chat.blocks[1].text.s, "big") == 0);

    ed->ai->curl = fake_curl("exec 0<&-\nexit 55");     /* dies in the middle of it */
    void (*before)(int) = signal(SIGPIPE, SIG_DFL);
    act_insert(ed);
    act_paste_text(ed, "y", 1);
    act_ai_send(ed);
    CHECK(spin(ed) && ed->ai->failed);
    CHECK(strstr(ed->ai->chat.blocks[ed->ai->chat.n - 1].text.s, "curl failed (exit 55)"));
    signal(SIGPIPE, before);
    finish(ed);
}

static int scrub(void *ctx, const char *in, size_t len, AiStrBuf *out)
{
    (void)ctx;
    if (len == 3 && memcmp(in, "die", 3) == 0)
        return -1;
    ai_strbuf_puts(out, len == 6 && memcmp(in, "secret", 6) == 0 ? "***" : "");
    ai_strbuf_add(out, in, len == 6 ? 0 : len);
    return 0;
}

static int stamp(void *ctx, AiStrBuf *payload, char *err, size_t err_sz)
{
    if (*(int *)ctx) {
        snprintf(err, err_sz, "held back");
        return -1;
    }
    ai_strbuf_puts(payload, "\n");
    return 0;
}

static void test_ai_middleware_in_turn(void)
{
    SoapEditor *ed = ai_editor(TAKE_BODY "cat \"$d/sse\"" OK_STATUS);
    int hold = 0;
    ed->ai->mw = (AiMiddleware){ .ctx = &hold, .before_send = stamp, .after_delta = scrub };
    canned(DELTA("a ") DELTA("secret") DELTA(" b"));
    type(ed, "ihi");
    send(ed);
    CHECK(spin(ed));
    CHECK_STR(transcript(ed), YOU "hi\n\n" AI "a *** b");
    const char *body = read_file(tmp_path("ai/body"));
    CHECK(body[strlen(body) - 1] == '\n');              /* what is sent is what it made */
    canned(DELTA("x") DELTA("die") DELTA("never shown"));
    type(ed, "imore");
    send(ed);
    CHECK(spin(ed) && ed->ai->failed);
    CHECK(strstr(transcript(ed), "filter for answers failed") && !strstr(transcript(ed), "never"));
    hold = 1;
    type(ed, "istop");
    send(ed);
    CHECK(ed->ai->state == AI_IDLE && strstr(ed->msg, "held back"));
    finish(ed);
}

/* ---- stopping ----------------------------------------------------------------------------------------- */

static void test_ai_interrupt(void)
{
    SoapEditor *ed = ai_editor(TAKE_BODY "cat \"$d/sse\"\nsleep 60 &\nsleep 60");
    canned(DELTA("par"));
    keymap_handle(ed, CTRL_KEY('c'));                   /* nothing runs: the usual hint */
    CHECK(strstr(ed->msg, ":qa") != NULL);
    type(ed, "igo");
    send(ed);
    CHECK(spin_until(ed, "par"));
    pid_t group = ed->ai->net.proc.pid;
    type(ed, "i");
    keymap_handle(ed, CTRL_KEY('c'));                   /* from INSERT, in the Prompt */
    CHECK(ed->ai->state == AI_STOPPING && ed->mode == MODE_INSERT);
    CHECK(drawn(ed, "stopping"));
    CHECK(strstr(transcript(ed), "par\n\n> [Interrupted by user]") != NULL);
    CHECK(spin(ed) && !ed->ai->failed && no_children());
    errno = 0;
    CHECK(kill(-group, 0) < 0 && errno == ESRCH);       /* what it started is gone too */
    check_in_step(ed);

    ed->ai->curl = fake_curl("trap '' TERM\n" TAKE_BODY "cat \"$d/sse\"\n"
                             "while :; do sleep 0.05; done"); /* ignores SIGTERM */
    type(ed, "steer");
    send(ed);
    CHECK(spin_until(ed, "steer\n\n" AI "par"));
    CHECK(strstr(read_file(tmp_path("ai/body")), "[Interrupted by user]\\n\\nsteer") != NULL);
    keymap_handle(ed, KEY_ESC);
    keymap_handle(ed, CTRL_KEY('l'));                   /* another window, then Ctrl+c */
    CHECK(strstr(editor_buf(ed)->path, "code.c") != NULL);
    long long from = now_ms();
    keymap_handle(ed, CTRL_KEY('c'));
    CHECK(editor_buf(ed) == ed->ai->prompt);
    CHECK(spin(ed) && now_ms() - from >= AI_PROC_GRACE_MS && no_children());

    type(ed, "ion");                                    /* quitting in the middle of it */
    send(ed);
    CHECK(spin_until(ed, "on\n\n" AI "par"));
    from = now_ms();
    finish(ed);
    CHECK(now_ms() - from < 3000);
}

static void test_ai_stop_at_once(void)
{
    SoapEditor *ed = ai_editor(TAKE_BODY "sleep 60");
    for (int i = 0; i < 20; i++) {                      /* before the child even ran */
        type(ed, "iq");
        send(ed);
        keymap_handle(ed, CTRL_KEY('c'));
        CHECK(spin(ed) && no_children());
    }
    command(ed, "ws 1");                                /* from elsewhere: stay there */
    CHECK(strstr(editor_buf(ed)->path, "code.c") != NULL);
    command(ed, "ai");
    type(ed, "iq");
    send(ed);
    command(ed, "ws 1");
    CHECK(drawn(ed, "[AI "));                           /* shown while it works */
    keymap_handle(ed, CTRL_KEY('c'));
    CHECK(ed->layout.active == 0 && strstr(ed->msg, "interrupted") != NULL);
    CHECK(spin(ed) && !drawn(ed, "[AI "));
    finish(ed);
}

/* ---- windows ---------------------------------------------------------------------------------------------- */

static void test_ai_workspace(void)
{
    SoapEditor *ed = ai_editor(TAKE_BODY "cat \"$d/sse\"\nsleep 0.2" OK_STATUS);
    const Workspace *w = layout_ws(&ed->layout);
    CHECK(ed->layout.nws == 2 && strcmp(w->name, "ai") == 0 && ed->sidebar_visible);
    CHECK(w->npanes == 3 && tile_ncols(w) == 2 && w->active == 1);
    CHECK(w->width[0] == 40 && w->width[1] == 60 && w->panes[0].weight == 82 &&
          w->panes[1].weight == 18);
    CHECK(w->panes[0].view.buf->kind == BUF_AI_TRANSCRIPT);
    CHECK(w->panes[2].view.buf == ed->layout.ws[0].panes[0].view.buf); /* the file, shared */
    command(ed, "ws rename talk");                      /* found by what it shows */
    command(ed, "ws 1");
    command(ed, "ai");
    CHECK(ed->layout.active == 1 && ed->layout.nws == 2);

    type(ed, "idraft");
    keymap_handle(ed, KEY_ESC);
    CHECK(!drawn(ed, "[+]"));
    command(ed, "wa");
    CHECK(!ed->msg_error && strstr(ed->msg, "0 files"));
    command(ed, "w");
    CHECK(ed->msg_error && strstr(ed->msg, "not a file"));
    char line[1100];
    snprintf(line, sizeof line, "e %s", tmp_path("code.c"));
    command(ed, line);                                  /* opens in the viewport */
    CHECK(w->active == 2 && strstr(editor_buf(ed)->path, "code.c"));
    CHECK(w->panes[1].view.buf == ed->ai->prompt);

    layout_focus_pane(&ed->layout, 0);
    type(ed, "idd");                                    /* the Transcript is read-only */
    CHECK(ed->msg_error && ed->mode == MODE_NORMAL);
    layout_focus_pane(&ed->layout, 2);
    command(ed, "q");                                   /* no viewport: one is made */
    CHECK(w->npanes == 2);
    layout_focus_pane(&ed->layout, 1);
    command(ed, line);
    CHECK(w->npanes == 3 && w->active == 2 && w->width[0] == 40);
    CHECK(w->panes[1].view.buf == ed->ai->prompt);

    canned(DELTA("one"));
    layout_focus_pane(&ed->layout, 1);
    type(ed, "gas");
    type(ed, "ilater");
    keymap_handle(ed, KEY_ESC);
    command(ed, "q");                                   /* close both while it streams */
    CHECK(!ed->msg_error && ed->ai->state == AI_STREAMING);
    command(ed, "ai");                                  /* (found by the Transcript) */
    CHECK(w->npanes == 3 && editor_buf(ed) == ed->ai->prompt);
    layout_focus_pane(&ed->layout, 0);
    type(ed, "q");
    CHECK(w->npanes == 2 && spin(ed));
    command(ed, "ai");
    CHECK(w->npanes == 3 && w->panes[0].view.buf == ed->ai->transcript &&
          w->panes[1].view.buf == ed->ai->prompt && w->active == 1);
    CHECK(w->panes[0].weight == 82 && w->panes[1].weight == 18);
    CHECK_STR(text_of(editor_buf(ed)), "later");
    CHECK_STR(transcript(ed), YOU "draft\n\n" AI "one");
    command(ed, "ws close");                            /* unsent text is no obstacle */
    CHECK(ed->layout.nws == 1);
    command(ed, "ai");
    CHECK(ed->layout.nws == 2);
    CHECK_STR(text_of(editor_buf(ed)), "later");
    command(ed, "qa");
    CHECK(ed->quit);
    finish(ed);
}

/* A file in the right column is the very Buffer of the window it came from. */
static void test_ai_mirror(void)
{
    char text[600] = "";
    for (int i = 0; i < 60; i++)
        strcat(text, "line\n");
    conf("");
    write_file(tmp_path("long.c"), text);
    SoapEditor *ed = editor_in(tmp_path("long.c"));
    ed->screen_cols = 140;
    Buffer *file = editor_buf(ed);
    type(ed, "42G");
    editor_scroll(ed);
    command(ed, "ai");
    const Workspace *w = layout_ws(&ed->layout);
    const View *v = &w->panes[2].view;
    CHECK(w->npanes == 3 && v->buf == file && file->refs == 2 && w->active == 1);
    CHECK(v->cur.row == 41 && v->rowoff == ed->layout.ws[0].panes[0].view.rowoff);
    CHECK(!drawn(ed, "[empty]"));
    Geometry g;
    editor_geometry(ed, &g);
    CHECK(g.pane_h[1] < g.pane_h[0] / 3 && g.pane_w[0] < g.pane_w[2]);

    layout_focus_pane(&ed->layout, 2);                  /* an edit shows in both */
    type(ed, "ix");
    keymap_handle(ed, KEY_ESC);
    command(ed, "ws 1");
    CHECK(editor_buf(ed) == file && file->dirty && strcmp(file->lines[41].s, "xline") == 0);
    command(ed, "ai");
    command(ed, "ws close");                            /* closing drops only its own ref */
    CHECK(ed->layout.nws == 1 && file->refs == 1 && file->dirty);
    finish(ed);
}

/* Without a file: the conversation alone, and a right column when needed. */
static void test_ai_lazy_column(void)
{
    conf("");
    write_file(tmp_path("code.c"), "int a;\nint b;\nint c;\n");
    SoapEditor *ed = editor_in(tmp_path("."));
    ed->screen_cols = 140;
    CHECK(editor_buf(ed) == NULL);
    command(ed, "ai");
    const Workspace *w = layout_ws(&ed->layout);
    CHECK(w->npanes == 2 && tile_ncols(w) == 1 && editor_buf(ed) == ed->ai->prompt);
    CHECK(w->panes[0].weight == 82 && w->panes[1].weight == 18 && !drawn(ed, "[empty]"));

    command(ed, "wiki ai");                             /* a tool makes the column */
    CHECK(w->npanes == 3 && tile_ncols(w) == 2 && w->active == 2 && w->panes[2].col == 1);
    CHECK(editor_buf(ed)->kind == BUF_WIKI && w->width[0] == 40 && w->width[1] == 60);
    CHECK(w->panes[0].weight == 82 && w->panes[1].weight == 18);
    layout_focus_pane(&ed->layout, 1);
    command(ed, "ai inspect");                          /* the next one reuses it */
    CHECK(w->npanes == 3 && w->panes[2].view.buf == ed->ai->log && w->active == 2);
    layout_focus_pane(&ed->layout, 0);
    command(ed, "wiki");
    CHECK(w->npanes == 3 && w->panes[2].view.buf->kind == BUF_WIKI && w->active == 2);
    type(ed, "q");
    CHECK(w->npanes == 2 && tile_ncols(w) == 1);

    char line[1100];
    snprintf(line, sizeof line, "e %s", tmp_path("code.c"));
    layout_focus_pane(&ed->layout, 1);
    command(ed, line);                                  /* so does a file */
    CHECK(w->npanes == 3 && w->active == 2 && w->panes[2].col == 1 && w->width[0] == 40);
    type(ed, "x");                                      /* unsaved: a tool goes below it */
    layout_focus_pane(&ed->layout, 1);
    command(ed, "wiki ai");
    CHECK(w->npanes == 4 && w->active == 3 && w->panes[3].col == 1);
    CHECK(w->panes[1].view.buf == ed->ai->prompt && w->panes[2].view.buf->dirty);
    layout_focus_pane(&ed->layout, 2);
    command(ed, "ai inspect");                          /* from the file too */
    CHECK(w->npanes == 4 && w->panes[3].view.buf == ed->ai->log);
    command(ed, "ws 1");                                /* elsewhere tools go as always */
    command(ed, "wiki ai");
    CHECK(ed->layout.ws[0].npanes == 1 && editor_buf(ed)->kind == BUF_WIKI);
    finish(ed);
}

static void test_ai_look(void)
{
    SoapEditor *ed = ai_editor(TAKE_BODY "cat \"$d/sse\"\nsleep 60");
    canned(DELTA("```c\\nint open"));
    CHECK(editor_gutter_width(ed->ai->transcript) == 1 && editor_gutter_width(ed->ai->prompt) == 1);
    CHECK(editor_gutter_width(ed->ai->log) == 5);       /* numbers everywhere else */
    CHECK(editor_gutter_width(layout_ws(&ed->layout)->panes[2].view.buf) == 5);
    CHECK(drawn(ed, " *ai:prompt*  Enter:send · C-c:stop") && !drawn(ed, "streaming"));
    type(ed, "ihello");
    ed->screen_cols = 80;                               /* whole parts, or nothing */
    ed->sidebar_visible = 0;
    CHECK(drawn(ed, " *ai:prompt*  Enter:send ") && !drawn(ed, "C-c"));
    char out[160];
    ai_ui_title(ed, ed->ai->prompt, 10, out, sizeof out);
    CHECK_STR(out, "");
    ai_ui_title(ed, ed->ai->prompt, 11, out, sizeof out);
    CHECK_STR(out, " Enter:send");
    ai_ui_title(ed, ed->ai->log, 80, out, sizeof out);
    CHECK_STR(out, "");
    ed->screen_cols = 140;

    send(ed);
    CHECK(drawn(ed, "⠋ streaming"));
    CHECK(spin_until(ed, "int open") && drawn(ed, " streaming"));
    keymap_handle(ed, CTRL_KEY('c'));
    CHECK(drawn(ed, "*ai*  stopping"));
    CHECK(spin(ed) && !drawn(ed, "stopping") && !drawn(ed, "streaming"));

    Buffer *t = ed->ai->transcript;                     /* a turn ends the open ``` */
    canned(DELTA("ok"));
    type(ed, "iagain");
    send(ed);
    size_t row = t->nlines - 3;
    CHECK(strncmp(t->lines[row].s, "── you ", strlen("── you ")) == 0);
    syntax_update(t, t->nlines - 1);
    unsigned char tok[200];
    CHECK(syntax_tokenize_line(t->syntax, t->lines[row].s, t->lines[row].len,
                               t->lines[row].in_comment, tok) == 0 && tok[0] == TOK_HEADING);
    CHECK(t->lines[row + 2].in_comment == 0);

    KeyConfError err;                                   /* the hint names the real keys */
    CHECK(keymap_apply_text(ed, "[normal]\nfollow = gx\n", &err) == 0 && drawn(ed, "gx:send"));
    CHECK(keymap_apply_text(ed, "[normal]\nfollow =\n", &err) == 0 && drawn(ed, "gas:send"));
    finish(ed);
}

static void test_ai_alert(void)
{
    SoapEditor *ed = ai_editor(TAKE_BODY "sleep 0.1\ncat \"$d/sse\"" OK_STATUS);
    canned(DELTA("done"));
    const Workspace *w = &ed->layout.ws[1];
    type(ed, "iq");
    send(ed);
    command(ed, "ws 1");
    ed->msg[0] = '\0';
    CHECK(spin(ed) && editor_alert_of(w) == ALERT_DONE);
    CHECK(drawn(ed, "[2: ai ✓]") && strstr(ed->msg, "answered") != NULL);
    command(ed, "ai");
    CHECK(editor_alert_tick(ed, now_ms()) == 1 && editor_alert_of(w) == ALERT_NONE);

    ed->ai->curl = fake_curl("exit 3");                 /* a failure wants attention */
    type(ed, "iq");
    send(ed);
    command(ed, "ws 1");
    CHECK(spin(ed) && editor_alert_of(w) == ALERT_WANTS && drawn(ed, "[2: ai !]"));
    command(ed, "ai");
    editor_alert_tick(ed, now_ms());
    ed->ai->curl = fake_curl(TAKE_BODY "cat \"$d/sse\"" OK_STATUS);
    type(ed, "iq");                                     /* on screen: no mark */
    send(ed);
    CHECK(spin(ed) && editor_alert_of(w) == ALERT_NONE);
    finish(ed);
}

/* A cursor on the last line follows the text; anywhere else it stays. */
static void test_ai_follow(void)
{
    SoapEditor *ed = ai_editor("");
    Buffer *t = ed->ai->transcript;
    View *v = &layout_ws(&ed->layout)->panes[0].view;
    ai_ui_append(ed, "a\nb\nc", 5);
    CHECK(v->cur.row == 2);
    layout_focus_pane(&ed->layout, 0);
    CHECK(t->cur.row == 2);
    ai_ui_append(ed, "\nd", 2);
    CHECK(t->cur.row == 3);
    type(ed, "gg");
    ai_ui_append(ed, "\ne", 2);
    CHECK(t->cur.row == 0);
    type(ed, "GV");                                     /* not under a selection */
    ai_ui_append(ed, "\nf", 2);
    CHECK(t->cur.row == 4 && t->nlines == 6);
    keymap_handle(ed, KEY_ESC);
    layout_focus_pane(&ed->layout, 1);
    ai_ui_append(ed, "\ng", 2);
    CHECK(v->cur.row == 4 && editor_buf(ed) == ed->ai->prompt);
    finish(ed);
}

/* An answer's paragraph is one line over many rows: scrolling up inside it
 * stops the following, G resumes it. */
static void test_ai_follow_paragraph(void)
{
    SoapEditor *ed = ai_editor("");
    Buffer *t = ed->ai->transcript;
    View *v = &layout_ws(&ed->layout)->panes[0].view;
    for (int i = 0; i < 600; i++)
        ai_ui_append(ed, "word ", 5);
    CHECK(t->nlines == 1 && v->cur.col == t->lines[0].len - 1);
    editor_scroll(ed);
    size_t bottom = v->partoff;
    CHECK(bottom > 0);                                  /* its end is on screen */
    ai_ui_append(ed, "more words that need another row or even two of them", 52);
    editor_scroll(ed);
    CHECK(v->partoff > bottom);

    layout_focus_pane(&ed->layout, 0);
    keymap_handle(ed, CTRL_KEY('u'));
    editor_scroll(ed);
    Pos cur = t->cur;
    size_t top = v->partoff;
    for (int i = 0; i < 50; i++)
        ai_ui_append(ed, " word", 5);
    ai_ui_append(ed, "\n\nnext", 6);
    editor_scroll(ed);
    CHECK(t->cur.row == 0 && t->cur.col == cur.col && v->partoff == top && v->rowoff == 0);
    layout_focus_pane(&ed->layout, 1);                  /* nor when it loses the focus */
    ai_ui_append(ed, " x", 2);
    CHECK(v->cur.row == 0 && v->cur.col == cur.col);

    layout_focus_pane(&ed->layout, 0);
    type(ed, "G");
    CHECK(t->cur.row == 2 && t->cur.col == t->lines[2].len - 1);
    ai_ui_append(ed, " and on", 7);
    CHECK(t->cur.col == t->lines[2].len - 1);
    command(ed, "ws 1");                                /* it goes on out of sight */
    ai_ui_append(ed, " and on", 7);
    CHECK(v->cur.col == t->lines[2].len - 1);
    command(ed, "ai");
    layout_focus_pane(&ed->layout, 0);
    type(ed, "q");                                      /* and with its window closed */
    ai_ui_append(ed, "\nlast", 5);
    command(ed, "ai");
    CHECK(v->buf == t && v->cur.row == 3);
    finish(ed);
}

static void test_ai_selection(void)
{
    SoapEditor *ed = ai_editor("");
    command(ed, "ws 1");
    type(ed, "ggVj");
    command(ed, "ai");
    CHECK(editor_buf(ed) == ed->ai->prompt && ed->mode == MODE_NORMAL);
    const char *t = text_of(editor_buf(ed));
    CHECK(strstr(t, "code.c:1-2\n\n```c\nint a;\nint b;\n```\n") != NULL);
    CHECK(editor_buf(ed)->cur.row == editor_buf(ed)->nlines - 1);
    command(ed, "ws 1");
    type(ed, "ggwv");
    command(ed, "'<,'>ai");                             /* as Vim users type it */
    CHECK(strstr(text_of(editor_buf(ed)), "```\n\n\n\n") != NULL);
    CHECK(strstr(text_of(editor_buf(ed)), "code.c:1-1\n\n```c\na\n```") != NULL);
    type(ed, "u");
    CHECK(strstr(text_of(editor_buf(ed)), "code.c:1-1") == NULL);
    command(ed, "'<,'>ai");
    CHECK(ed->msg_error && strstr(ed->msg, "needs a selection"));

    write_file(tmp_path("f.md"), "```` x\n");           /* a fence inside the text */
    command(ed, "ws 1");
    char line[1100];
    snprintf(line, sizeof line, "e %s", tmp_path("f.md"));
    command(ed, line);
    type(ed, "V");
    command(ed, "ai");
    CHECK(strstr(text_of(editor_buf(ed)), "\n`````\n```` x\n`````\n") != NULL);
    finish(ed);
}

static void test_ai_first_time(void)
{
    char path[1024];
    CHECK(ai_config_path(path, sizeof path) == 0);
    unlink(path);
    SoapEditor *ed = editor_in(tmp_path("code.c"));
    ed->screen_cols = 80;
    type(ed, "gas");
    CHECK(strstr(ed->msg, ":ai opens") && !ed->ai);
    command(ed, "ai send");
    CHECK(ed->msg_error && !ed->ai);
    command(ed, "ai");                                  /* writes ai.conf and shows it */
    CHECK(!ed->ai && strstr(editor_buf(ed)->path, "ai.conf") && strstr(ed->msg, "model"));
    CHECK_STR(read_file(path), ai_config_template());
    struct stat st;
    CHECK(stat(path, &st) == 0 && (st.st_mode & 0777) == 0600);
    command(ed, "ai");
    CHECK(!ed->ai && ed->msg_error && strstr(ed->msg, "No model chosen"));
    command(ed, "%s/^model       =/model = m/");
    command(ed, "%s/model       =/model = m/");
    command(ed, "w");
    command(ed, "ai");
    CHECK(ed->ai && editor_buf(ed) == ed->ai->prompt && !ed->sidebar_visible); /* narrow */
    command(ed, "ai frob");
    CHECK(ed->msg_error && strstr(ed->msg, "Unknown :ai frob"));
    finish(ed);
}

/* ---- keys ---------------------------------------------------------------------------------------------------- */

static void test_ai_keys(void)
{
    int k[KEYCONF_SEQ_MAX];
    CHECK(keyconf_parse_key("M-Enter", k) < 0);         /* Alt+Enter is no key... */
    CHECK(!KEY_IS_ALT(KEY_ALT(KEY_ENTER)));
    int p[2], in = dup(STDIN_FILENO);                   /* ...but Esc, then Enter */
    CHECK(pipe(p) == 0 && dup2(p[0], STDIN_FILENO) == STDIN_FILENO);
    CHECK(write(p[1], "\x1b\r\x1bh", 4) == 4);
    CHECK(term_read_key() == KEY_ESC && term_read_key() == KEY_ENTER);
    CHECK(term_read_key() == KEY_ALT('h'));
    if (in >= 0)
        dup2(in, STDIN_FILENO);
    else
        close(STDIN_FILENO);
    close(in);
    close(p[0]);
    close(p[1]);

    SoapEditor *ed = editor_in(tmp_path("code.c"));
    KeyConfError err;
    CHECK(keymap_apply_text(ed, "[normal]\nundo = gas\n", &err) == 0); /* theirs wins */
    int gas[] = { 'g', 'a', 's' };
    CHECK(keymap_lookup(ed, MODE_NORMAL, gas, 3) == act_undo);
    CHECK(keymap_apply_text(ed, "[normal]\nundo = ga\n", &err) == 0);
    CHECK(keymap_lookup(ed, MODE_NORMAL, gas, 2) == act_undo);
    CHECK(keymap_init(ed) == 0 && keymap_lookup(ed, MODE_NORMAL, gas, 3) == act_ai_send);

    keymap_handle(ed, ':');
    type(ed, "ai ");
    keymap_handle(ed, KEY_TAB);
    CHECK_STR(ed->prompt, "ai clear");
    keymap_handle(ed, KEY_TAB);
    CHECK_STR(ed->prompt, "ai inspect");
    keymap_handle(ed, KEY_ESC);
    finish(ed);
}

/* Enter sends from NORMAL in the Prompt, and nowhere else. */
static void test_ai_enter(void)
{
    SoapEditor *ed = ai_editor(TAKE_BODY "cat \"$d/sse\"" OK_STATUS);
    canned(DELTA("ok"));
    keymap_handle(ed, KEY_ENTER);                       /* nothing to send */
    CHECK(ed->ai->state == AI_IDLE && strstr(ed->msg, "The Prompt is empty"));
    type(ed, "ione");
    keymap_handle(ed, KEY_ENTER);                       /* INSERT: a new line */
    keymap_handle(ed, KEY_ENTER);
    type(ed, "two");
    CHECK(ed->ai->state == AI_IDLE && ed->ai->chat.n == 0 && ed->mode == MODE_INSERT);
    CHECK_STR(text_of(ed->ai->prompt), "one\n\ntwo");
    keymap_handle(ed, KEY_ESC);
    type(ed, "d");
    keymap_handle(ed, KEY_ENTER);                       /* after an operator it cancels */
    CHECK(ed->ai->state == AI_IDLE && !ed->op);
    type(ed, "v");
    keymap_handle(ed, KEY_ENTER);
    CHECK(ed->ai->state == AI_IDLE);
    keymap_handle(ed, KEY_ESC);
    layout_focus_pane(&ed->layout, 0);                  /* the Transcript */
    keymap_handle(ed, KEY_ENTER);
    layout_focus_pane(&ed->layout, 2);                  /* a file: the next line */
    type(ed, "gg");
    keymap_handle(ed, KEY_ENTER);
    CHECK(ed->ai->state == AI_IDLE && editor_buf(ed)->cur.row == 1);

    layout_focus_pane(&ed->layout, 1);
    keymap_handle(ed, KEY_ENTER);
    CHECK(ed->ai->state == AI_STREAMING && ed->mode == MODE_NORMAL);
    CHECK_STR(text_of(ed->ai->prompt), "");
    type(ed, "ilater");
    keymap_handle(ed, KEY_ESC);
    keymap_handle(ed, KEY_ENTER);                       /* one at a time; the draft stays */
    CHECK(ed->msg_error && strstr(ed->msg, "still answering"));
    CHECK_STR(text_of(ed->ai->prompt), "later");
    CHECK(spin(ed));
    CHECK(strstr(read_file(tmp_path("ai/body")), "one\\n\\ntwo") != NULL);

    ed->ai->curl = fake_curl("exit 3");
    keymap_handle(ed, KEY_ENTER);
    CHECK(spin(ed) && ed->ai->failed);
    ed->ai->curl = fake_curl(TAKE_BODY "cat \"$d/sse\"" OK_STATUS);
    keymap_handle(ed, KEY_ENTER);                       /* empty after an error: again */
    CHECK(ed->ai->state == AI_STREAMING && spin(ed) && !ed->ai->failed);
    CHECK(strstr(transcript(ed), YOU "later\n\n" AI "ok") != NULL);
    check_in_step(ed);
    finish(ed);
}

void run_ai_ui_tests(void)
{
    RUN(test_ai_first_time);
    RUN(test_ai_turn);
    RUN(test_ai_no_key_and_proxy);
    RUN(test_ai_project_conf);
    RUN(test_ai_inspect);
    RUN(test_ai_errors);
    RUN(test_ai_big_request);
    RUN(test_ai_middleware_in_turn);
    RUN(test_ai_interrupt);
    RUN(test_ai_stop_at_once);
    RUN(test_ai_workspace);
    RUN(test_ai_mirror);
    RUN(test_ai_lazy_column);
    RUN(test_ai_look);
    RUN(test_ai_alert);
    RUN(test_ai_follow);
    RUN(test_ai_follow_paragraph);
    RUN(test_ai_selection);
    RUN(test_ai_keys);
    RUN(test_ai_enter);
}
