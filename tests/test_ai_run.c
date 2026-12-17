/* test_ai_run.c — run_cmd in the editor: real processes, the approval bar,
 * stopping them, and what the model is told. The model is a fake curl. */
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
#include "term.h"
#include "test.h"
#include "test_ai_help.h"

#define RUN_CMD(cmd) CALL(0, "r", "run_cmd", "{\\\"cmd\\\":\\\"" cmd "\\\"}")
#define ASKS "[y] run once  [a] allow session  [n] deny"

/* ./name in the project: a program of our own. */
static void script(const char *name, const char *text)
{
    char all[2048];
    snprintf(all, sizeof all, "#!/bin/sh\n%s\n", text);
    write_file(tmp_path(name), all);
    chmod(tmp_path(name), 0700);
}

/* In STAGE mode with these [exec] rules; request 1 is answered with `sse`,
 * the second with "done". */
static SoapEditor *run_editor(const char *rules, const char *sse)
{
    SoapEditor *ed = agent_editor();
    char text[400];
    snprintf(text, sizeof text, "[exec]\n%s", rules);
    conf(text);
    answer(1, sse);
    answer(2, DELTA("done"));
    return ed;
}

/* Until that state, or 10 s. */
static int until(SoapEditor *ed, AiState state)
{
    for (long long end = now_ms() + 10000; ed->ai->state != state;) {
        if (now_ms() > end)
            return 0;
        spin_once(ed);
    }
    return 1;
}

/* Until the question is there, at once and not at the next key; then long enough. */
static int asked(SoapEditor *ed)
{
    if (!until(ed, AI_APPROVE))
        return 0;
    ed->ai->run.since -= AI_APPROVE_PAUSE_MS;
    return ed->mode == MODE_AI_APPROVE;
}

static int exists(const char *name) { return access(tmp_path(name), F_OK) == 0; }

/* ---- results ---------------------------------------------------------------------------------- */

static void test_ai_run_result(void)
{
    script("show", "echo out; echo err >&2; printf '%s|' \"$@\"; echo; pwd; cat; exit 3");
    SoapEditor *ed = run_editor("allow = ./show\n", RUN_CMD("./show 'a  b' * $HOME #q"));
    ask(ed, "go");
    CHECK(spin(ed) && !ed->ai->failed);
    /* no shell, the project's folder, no input, stderr in its place */
    const char *got = body(2);
    CHECK(has(got, "\"content\":\"[exit 3]\\nout\\nerr\\na  b|*|$HOME|#q|\\n/"));
    CHECK(has(transcript(ed), "▸ run_cmd ./show 'a b' '*' '$HOME' '#q' (exit 3)\n\ndone"));
    CHECK(has(text_of(ed->ai->log), "[exit 3]\nout\nerr\n"));
    CHECK(has(body(1), "\"name\":\"run_cmd\"") && has(body(1), "commands that start with: ./show."));
    check_in_step(ed);
    finish(ed);

    ed = run_editor("allow = ./show, ./no\n", RUN_CMD("./no") CALL(1, "s", "run_cmd",
                    "{\\\"cmd\\\":\\\"rm code.c\\\"}") CALL(2, "t", "run_cmd",
                    "{\\\"cmd\\\":\\\"./show; rm code.c\\\"}"));
    ask(ed, "go");
    CHECK(spin(ed) && has(body(2), "[exit 127]\\nsoap: cannot run ./no: No such file"));
    CHECK(has(body(2), "do not allow this command. These can run: ./show, ./no"));
    CHECK(has(body(2), "there is no shell") && exists("code.c"));
    finish(ed);

    ed = run_editor("deny = make\n", DELTA("no tools")); /* nothing can run: no such tool */
    ask(ed, "go");
    CHECK(spin(ed) && !has(body(1), "run_cmd") && has(body(1), "You cannot run commands"));
    finish(ed);
}

/* The key is for curl alone. */
static void test_ai_run_env(void)
{
    SoapEditor *ed = run_editor("allow = env\n", RUN_CMD("env"));
    ask(ed, "go");
    CHECK(spin(ed) && has(body(2), "PATH=") && !has(body(2), SECRET) && !has(body(2), KEY_VAR));
    CHECK(!has(text_of(ed->ai->log), SECRET));
    finish(ed);
}

/* Much output: the window stays responsive and the start and the end are kept. */
static void test_ai_run_output(void)
{
    script("big", "echo first; head -c 11000000 /dev/zero | tr '\\0' 'x'; echo; "
                  "printf 'a\\033[31mb\\000c\\n'; echo last");
    SoapEditor *ed = run_editor("allow = ./big\n", RUN_CMD("./big"));
    ask(ed, "go");
    CHECK(until(ed, AI_RUNNING) && ai_timeout(ed) > 0);
    CHECK(spin(ed));
    const AiBlock *b = &ed->ai->chat.blocks[1];
    const char *got = ai_strbuf_str(&b->text);
    CHECK(b->kind == AI_CALL && strlen(got) == b->text.len && b->text.len < AI_RESULT_MAX + 64);
    CHECK(has(got, "[exit 0]\nfirst\nxxx") && has(got, "bytes cut") && has(got, "last\n"));
    const Buffer *log = ed->ai->log;                      /* over 8 MiB: that has a gap too */
    int gaps = 0;
    for (size_t i = 0; i < log->nlines; i++)
        gaps += strstr(buffer_line(log, i)->s, "bytes of output dropped") != NULL;
    CHECK(gaps == 1 && !strchr(got, '\x1b'));
    CHECK(has(transcript(ed), "cut: see :ai log") && ed->ai->run.out.s == NULL);
    finish(ed);
}

static void test_ai_run_unseen(void)
{
    SoapEditor *ed = run_editor("allow = cat\nask = ./show\n", RUN_CMD("cat code.c"));
    ask(ed, "go");
    CHECK(spin(ed) && has(body(2), "\"content\":\"[exit 0]\\nint a;")); /* all is on disk */
    finish(ed);

    ed = run_editor("allow = cat\n",
                    CALL(0, "e", "edit_file", "{\\\"path\\\":\\\"code.c\\\",\\\"old_str\\\":"
                         "\\\"int b;\\\",\\\"new_str\\\":\\\"long b;\\\"}")
                    CALL(1, "f", "edit_file", "{\\\"path\\\":\\\"made.c\\\",\\\"old_str\\\":"
                         "\\\"\\\",\\\"new_str\\\":\\\"int n;\\\"}")
                    CALL(2, "r", "run_cmd", "{\\\"cmd\\\":\\\"cat code.c\\\"}"));
    command(ed, "ws 1");
    type(ed, "ggx");                                      /* unsaved, and in two windows */
    command(ed, "ai");
    ask(ed, "go");
    CHECK(spin(ed));
    CHECK(has(body(2), "[soap: ran on the files on disk. Not included: staged code.c; staged "
                       "made.c; unsaved code.c]\\n[exit 0]\\nint a;\\nint b;"));
    CHECK(has(transcript(ed), "(exit 0, without 3 staged or unsaved files)"));
    command(ed, "ai! clear");
    command(ed, "ws 1");
    command(ed, "e!");
    command(ed, "ai");
    answer(3, RUN_CMD("cat code.c"));                     /* nothing is pending again */
    answer(4, DELTA("ok"));
    ask(ed, "again");
    CHECK(spin(ed) && has(body(4), "[exit 0]") && !has(body(4), "Not included"));
    finish(ed);
}

/* An accepted hunk in a file that no window shows is still not on disk. */
static void test_ai_run_unseen_parked(void)
{
    write_file(tmp_path("parked.c"), "one\n");
    SoapEditor *ed = run_editor("allow = cat\n",
                                CALL(0, "e", "edit_file", "{\\\"path\\\":\\\"parked.c\\\","
                                     "\\\"old_str\\\":\\\"one\\\",\\\"new_str\\\":\\\"two\\\"}"));
    ask(ed, "go");
    CHECK(spin(ed) && ed->ai->hunks == 1);
    command(ed, "ai apply");
    answer(3, RUN_CMD("cat parked.c"));
    answer(4, DELTA("ok"));
    ask(ed, "run");
    CHECK(spin(ed) && has(body(4), "Not included: unsaved parked.c]\\n[exit 0]\\none"));
    command(ed, "wa");
    answer(5, RUN_CMD("cat parked.c"));
    answer(6, DELTA("ok"));
    ask(ed, "run");
    CHECK(spin(ed) && has(body(6), "\"content\":\"[exit 0]\\ntwo"));
    finish(ed);
}

/* What a command changes on disk is looked at again. */
static void test_ai_run_refresh(void)
{
    script("gen", "echo 'int fresh;' > code.c");
    SoapEditor *ed = run_editor("allow = ./gen\n", RUN_CMD("./gen"));
    ed->refresh.due = 0;
    ask(ed, "go");
    CHECK(spin(ed) && ed->refresh.due != 0 && has(body(2), "[exit 0]\\n[no output]"));
    finish(ed);
}

/* ---- the question -------------------------------------------------------------------------------- */

static void test_ai_approve(void)
{
    script("mark", "echo x >> marked; echo ran");
    unlink(tmp_path("marked"));
    SoapEditor *ed = run_editor("ask = ./mark\n", RUN_CMD("./mark 'a b'"));
    ask(ed, "go");
    CHECK(asked(ed) && ed->ai->run.proc.pid == 0 && ai_timeout(ed) == -1);
    CHECK(drawn(ed, " RUN? ") && drawn(ed, "./mark 'a b'") && drawn(ed, ASKS));
    CHECK(has(transcript(ed), "▸ run_cmd ./mark 'a b' …"));
    static const int others[] = { 'x', 'i', ':', 'Y', 'A', KEY_ENTER, ' ', 'd', 'u', KEY_TAB, 'q',
                                  'j', KEY_ALT('y'), CTRL_KEY('w'), KEY_PASTE };
    for (size_t i = 0; i < sizeof others / sizeof others[0]; i++)
        keymap_handle(ed, others[i]);
    act_paste_text(ed, "y\ny\n", 4);
    CHECK(ed->mode == MODE_AI_APPROVE && ed->ai->state == AI_APPROVE && !exists("marked"));
    type(ed, "y");
    CHECK(ed->mode == MODE_NORMAL && ed->ai->state == AI_RUNNING);
    CHECK(spin(ed) && has(body(2), "[exit 0]\\nran"));
    CHECK_STR(read_file(tmp_path("marked")), "x\n");

    answer(3, RUN_CMD("./mark 'a b'"));                   /* y was for once */
    answer(4, DELTA("ok"));
    ask(ed, "again");
    CHECK(asked(ed));
    type(ed, "n");
    CHECK(ed->mode == MODE_NORMAL && spin(ed) && has(body(4), "Error: the user said no"));
    CHECK(has(transcript(ed), "(refused)"));
    answer(5, RUN_CMD("./mark 'a b'"));
    answer(6, DELTA("ok"));
    ask(ed, "again");
    CHECK(asked(ed));
    keymap_handle(ed, KEY_ESC);                           /* the same as n */
    CHECK(spin(ed) && strcmp(read_file(tmp_path("marked")), "x\n") == 0);
    check_in_step(ed);
    finish(ed);
}

/* `a` is about exactly these words, until :ai clear. */
static void test_ai_approve_session(void)
{
    script("mark", "echo \"$#\" >> marked");
    unlink(tmp_path("marked"));
    SoapEditor *ed = run_editor("ask = ./mark\n", RUN_CMD("./mark a b"));
    answer(2, RUN_CMD("./mark  a  'b'"));                 /* the same words */
    answer(3, RUN_CMD("./mark 'a b'"));                   /* not the same */
    answer(4, DELTA("ok"));
    ask(ed, "go");
    CHECK(asked(ed));
    type(ed, "a");
    CHECK(asked(ed) && ed->ai->steps == 3);
    CHECK_STR(read_file(tmp_path("marked")), "2\n2\n");
    type(ed, "n");
    CHECK(spin(ed));
    command(ed, "ai clear");
    answer(5, RUN_CMD("./mark a b"));
    answer(6, DELTA("ok"));
    ask(ed, "go");
    CHECK(asked(ed));
    type(ed, "n");
    CHECK(spin(ed) && strcmp(read_file(tmp_path("marked")), "2\n2\n") == 0);
    finish(ed);
}

/* A `y` meant for something else must not answer. */
static void test_ai_approve_stray_keys(void)
{
    unlink(tmp_path("marked"));
    SoapEditor *ed = run_editor("ask = ./mark\n", RUN_CMD("./mark"));
    ask(ed, "go");
    type(ed, "i");                                        /* writing the next message */
    CHECK(until(ed, AI_APPROVE));
    spin_once(ed);
    CHECK(ed->mode == MODE_INSERT && has(ed->msg, "asks to run a command"));
    CHECK(drawn(ed, "asks!"));
    type(ed, "yay");
    spin_once(ed);
    CHECK(ed->ai->state == AI_APPROVE && strcmp(text_of(ed->ai->prompt), "yay") == 0);
    keymap_handle(ed, KEY_ESC);
    type(ed, "y");                                        /* yy: half typed */
    spin_once(ed);
    CHECK(ed->mode == MODE_NORMAL);
    type(ed, "y");
    spin_once(ed);
    CHECK(ed->mode == MODE_AI_APPROVE);
    type(ed, "yyyy");                                     /* just appeared */
    CHECK(ed->mode == MODE_AI_APPROVE && !exists("marked"));
    keymap_handle(ed, CTRL_KEY('c'));                     /* works at once */
    CHECK(ed->ai->state == AI_IDLE && ed->mode == MODE_NORMAL && editor_buf(ed) == ed->ai->prompt);
    CHECK(has(transcript(ed), "(not run)\n\n> [Interrupted by user]"));
    CHECK_STR(text_of(ed->ai->prompt), "yay");
    send_prompt(ed);                                      /* and go on */
    CHECK(spin(ed) && has(body(2), "\"content\":\"[Interrupted by user]\"") && !exists("marked"));
    CHECK(has(body(2), "[Interrupted by user]\\n\\nyay"));
    check_in_step(ed);
    finish(ed);
}

static void test_ai_approve_elsewhere(void)
{
    unlink(tmp_path("marked"));
    SoapEditor *ed = run_editor("ask = ./mark\n", RUN_CMD("./mark"));
    ask(ed, "go");
    command(ed, "ws 1");
    CHECK(until(ed, AI_APPROVE));
    CHECK(drawn(ed, "ai !]"));                            /* [2: ai !], without another event */
    CHECK(ed->mode == MODE_NORMAL && has(ed->msg, ":ai goes there"));
    CHECK(drawn(ed, "ai !]") && drawn(ed, "asks!"));      /* [2: ai !] */
    type(ed, "yyp");                                      /* just editing */
    spin_once(ed);
    CHECK(ed->ai->state == AI_APPROVE && strcmp(text_of(editor_buf(ed)), "int a;\nint a;\nint b;\nint c;") == 0);
    type(ed, "u");
    command(ed, "ws 2");
    spin_once(ed);
    CHECK(ed->mode == MODE_AI_APPROVE && !drawn(ed, "ai !]"));
    ed->ai->run.since = 0;
    type(ed, "n");
    CHECK(spin(ed));
    finish(ed);

    ed = run_editor("ask = ./mark\nallow = ./show\nplan = ./show\n", RUN_CMD("./mark"));
    ask(ed, "go");                                        /* PLAN came while it waited */
    command(ed, "ws 1");
    CHECK(until(ed, AI_APPROVE));
    command(ed, "ai plan");
    spin_once(ed);
    ed->ai->run.since = 0;
    type(ed, "y");
    CHECK(spin(ed) && has(body(2), "do not allow it in PLAN mode") && !exists("marked"));
    finish(ed);
}

/* What does not fit into the bar must have been on the screen. */
static void test_ai_approve_long(void)
{
    char cmd[3000] = "./mark", sse[4000];
    unlink(tmp_path("marked"));
    for (int i = 0; i < 120; i++)
        snprintf(cmd + strlen(cmd), sizeof cmd - strlen(cmd), " word%03d", i);
    snprintf(cmd + strlen(cmd), sizeof cmd - strlen(cmd), " %0200d evil", 7);
    snprintf(sse, sizeof sse, "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"r\","
             "\"function\":{\"name\":\"run_cmd\",\"arguments\":\"{\\\"cmd\\\":\\\"%s\\\"}\"}}]}}]}\n\n", cmd);
    SoapEditor *ed = run_editor("ask = ./mark\n", sse);
    ask(ed, "go");
    CHECK(asked(ed) && drawn(ed, "[v] see all of it first  [n] deny") && drawn(ed, "…"));
    type(ed, "ya");
    CHECK(ed->ai->state == AI_APPROVE);
    size_t panes = layout_ws(&ed->layout)->npanes;
    type(ed, "v");
    CHECK(editor_buf(ed) == ed->ai->command && drawn(ed, "read on to the end") && drawn(ed, "word003"));
    CHECK(!drawn(ed, "evil"));
    type(ed, "yavk");
    CHECK(ed->ai->state == AI_APPROVE && !exists("marked"));
    for (int i = 0; i < 2000 && !ed->ai->run.seen; i++)
        type(ed, "j");
    CHECK(drawn(ed, "evil") && drawn(ed, ASKS));
    type(ed, "y");
    CHECK(layout_ws(&ed->layout)->npanes == panes && editor_buf(ed) == ed->ai->prompt);
    CHECK(spin(ed) && exists("marked"));
    finish(ed);

    ed = run_editor("ask = ./mark\n", RUN_CMD("./mark a-longer-name-than-usual and-more"));
    ask(ed, "go");                                        /* a narrow terminal, then a wide one */
    CHECK(asked(ed));
    ed->screen_cols = 40;
    type(ed, "y");
    CHECK(ed->ai->state == AI_APPROVE);
    ed->screen_cols = 140;
    type(ed, "n");
    CHECK(spin(ed));
    finish(ed);
}

/* ---- stopping -------------------------------------------------------------------------------------- */

/* Is the process whose number is in this file still there? */
static int alive(const char *name)
{
    int pid = atoi(read_file(tmp_path(name)));
    for (int i = 0; i < 100 && pid > 1 && kill(pid, 0) == 0; i++)
        poll(NULL, 0, 10);                                 /* init reaps it */
    return pid <= 1 || kill(pid, 0) == 0;
}

/* A program that ignores SIGTERM, with a child of its own that does too. */
#define STUBBORN "trap '' TERM; (trap '' TERM; while :; do sleep 0.05; done) & " \
                 "echo $! > pid2; echo $$ > pid1; echo started; while :; do sleep 0.05; done"

static void test_ai_run_interrupt(void)
{
    script("loop", STUBBORN);
    SoapEditor *ed = run_editor("allow = ./loop\n", RUN_CMD("./loop") CALL(1, "z", "read_file",
                                "{\\\"path\\\":\\\"code.c\\\"}"));
    ask(ed, "go");
    CHECK(until(ed, AI_RUNNING));
    while (!ed->ai->run.out.len)
        spin_once(ed);
    CHECK(drawn(ed, "running"));
    type(ed, "2d");                                       /* half a command does not matter */
    keymap_handle(ed, CTRL_KEY('c'));
    CHECK(ed->ai->state == AI_STOPPING && editor_buf(ed) == ed->ai->prompt);
    CHECK(has(ed->msg, "Interrupted") && has(transcript(ed), "./loop (stopped)"));
    CHECK(has(transcript(ed), "code.c\"}") || has(transcript(ed), "read_file (not run)"));
    CHECK(has(transcript(ed), "> [Interrupted by user]"));
    CHECK(ai_send(ed) < 0 && has(ed->msg, "Still stopping"));
    CHECK(spin(ed) && !alive("pid1") && !alive("pid2"));
    ask(ed, "use make instead");                          /* steering: it knows all of it */
    CHECK(spin(ed) && !ed->ai->failed);
    CHECK(has(body(2), "[stopped]\\nstarted\\n\\n[Interrupted by user]"));
    CHECK(has(body(2), "\"tool_call_id\":\"z\",\"content\":\"[Interrupted by user]\""));
    CHECK(has(body(2), "[Interrupted by user]\\n\\nuse make instead") && has(body(2), "\"go\""));
    check_in_step(ed);
    finish(ed);

    ed = run_editor("allow = ./loop\n", RUN_CMD("./loop")); /* from another workspace */
    ask(ed, "go");
    CHECK(until(ed, AI_RUNNING));
    command(ed, "ws 1");
    keymap_handle(ed, CTRL_KEY('c'));
    CHECK(ed->layout.active == 0 && has(ed->msg, "was interrupted") && spin(ed));
    finish(ed);

    ed = run_editor("ask = ./loop\n", RUN_CMD("./loop")); /* ...while it asks */
    ask(ed, "go");
    command(ed, "ws 1");
    CHECK(until(ed, AI_APPROVE) && drawn(ed, "ai !]"));
    keymap_handle(ed, CTRL_KEY('c'));
    CHECK(ed->ai->state == AI_IDLE && !drawn(ed, "ai !]"));
    finish(ed);

    ed = run_editor("allow = ./loop\n", RUN_CMD("./loop")); /* soap closes */
    unlink(tmp_path("pid1"));
    ask(ed, "go");
    while (!ed->ai->run.out.len)
        spin_once(ed);
    finish(ed);
    CHECK(!alive("pid1") && !alive("pid2"));
}

/* It ends, but something it started holds the pipe. */
static void test_ai_run_background(void)
{
    script("bg", "(trap '' TERM; while :; do sleep 0.05; done) &\necho $! > pid2; echo hello");
    SoapEditor *ed = run_editor("allow = ./bg\n", RUN_CMD("./bg"));
    ask(ed, "go");
    CHECK(spin(ed) && has(body(2), "[exit 0]\\nhello") && !alive("pid2"));
    finish(ed);
}

static void test_ai_run_deadline(void)
{
    script("loop", STUBBORN);
    SoapEditor *ed = run_editor("allow = ./loop\n", RUN_CMD("./loop"));
    ask(ed, "go");
    while (!ed->ai->run.out.len)
        spin_once(ed);
    ed->ai->run.deadline = now_ms();
    CHECK(spin(ed) && has(body(2), "[stopped after 10 minutes]\\nstarted") && !alive("pid2"));
    finish(ed);
}

/* PLAN runs what [exec] plan lists, and nothing without it. */
static void test_ai_run_plan(void)
{
    SoapEditor *ed = run_editor("allow = cat\n", RUN_CMD("cat code.c"));
    ed->ai->mode = AI_PLAN;
    ask(ed, "go");
    CHECK(spin(ed) && !has(body(1), "\"name\":\"run_cmd\"") && has(body(2), "no such tool in PLAN mode"));
    finish(ed);
    ed = run_editor("allow = cat\nplan = cat\n", RUN_CMD("cat code.c"));
    ed->ai->mode = AI_PLAN;
    ask(ed, "go");
    CHECK(spin(ed) && has(body(1), "\"name\":\"run_cmd\"") && has(body(2), "[exit 0]\\nint a;"));
    finish(ed);
}

void run_ai_run_tests(void)
{
    RUN(test_ai_run_result);
    RUN(test_ai_run_env);
    RUN(test_ai_run_output);
    RUN(test_ai_run_unseen);
    RUN(test_ai_run_unseen_parked);
    RUN(test_ai_run_refresh);
    RUN(test_ai_approve);
    RUN(test_ai_approve_session);
    RUN(test_ai_approve_stray_keys);
    RUN(test_ai_approve_elsewhere);
    RUN(test_ai_approve_long);
    RUN(test_ai_run_interrupt);
    RUN(test_ai_run_background);
    RUN(test_ai_run_deadline);
    RUN(test_ai_run_plan);
}
