/* test_ai_agent.c — turns in which the model uses tools, and what the user
 * does around them: folds, the Plan, the context drawer, @mentions. */
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "actions.h"
#include "ai.h"
#include "ai_json.h"
#include "ai_ui.h"
#include "editor.h"
#include "editor_refresh.h"
#include "editor_term.h"
#include "keymap.h"
#include "term.h"
#include "test.h"
#include "test_ai_help.h"

/* Request n gets sse<n>, and is kept as body<n>. */
#define STEPS "n=$(cat \"$d/n\" 2>/dev/null || echo 0)\nn=$((n+1))\necho $n > \"$d/n\"\n" \
              "cat > \"$d/body$n\"\ncat \"$d/sse$n\"" OK_STATUS
#define CALL(i, id, name, args) \
    "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":" #i ",\"id\":\"" id "\"," \
    "\"function\":{\"name\":\"" name "\",\"arguments\":\"" args "\"}}]}}]}\n\n"

static void answer(int n, const char *sse)
{
    char name[32];
    snprintf(name, sizeof name, "ai/sse%d", n);
    write_file(tmp_path(name), sse);
}

static const char *body(int n)
{
    char name[32];
    snprintf(name, sizeof name, "ai/body%d", n);
    return read_file(tmp_path(name));
}

static void ask(SoapEditor *ed, const char *text)
{
    if (ed->mode != MODE_INSERT)
        ai_ui_focus_prompt(ed);
    type(ed, "i");
    type(ed, text);
    send_prompt(ed);
}

static SoapEditor *agent_editor(void)
{
    unlink(tmp_path("ai/n"));
    for (int i = 1; i < 10; i++) { /* not another test's */
        char name[32];
        snprintf(name, sizeof name, "ai/body%d", i);
        unlink(tmp_path(name));
    }
    return ai_editor(STEPS);
}

static int has(const char *s, const char *want) { return strstr(s, want) != NULL; }

/* ---- the loop ------------------------------------------------------------------------------ */

static void test_ai_agent_loop(void)
{
    SoapEditor *ed = agent_editor();
    answer(1, DELTA("Let me look.") CALL(0, "c1", "read_file", "{\\\"path\\\":\\\"code.c\\\"}")
              CALL(1, "c2", "edit_file", "{\\\"path\\\":\\\"code.c\\\"}"));
    answer(2, CALL(0, "c3", "search_grep", "{\\\"pattern\\\":\\\"int b\\\",\\\"glob\\\":\\\"code.c\\\"}"));
    answer(3, DELTA("1. Change b."));
    type(ed, "iplan");
    send_prompt(ed);
    CHECK(spin(ed) && !ed->ai->failed && ed->ai->steps == 3);
    CHECK_STR(transcript(ed),
              YOU "plan\n\n" AI "Let me look.\n\n"
              "▸ read_file code.c:1-3 (3 lines)\n"
              "▸ edit_file (there is no such tool in PLAN mode, only read_file, search_grep, list_files)\n"
              "▸ search_grep \"int b\" code.c (1 match)\n\n1. Change b.");
    check_in_step(ed);
    CHECK_STR(read_file(tmp_path("code.c")), "int a;\nint b;\nint c;\n");
    CHECK(has(body(1), "\"tools\":[{\"type\":\"function\"") && has(body(1), "PLAN mode"));
    CHECK(has(body(2), "\"tool_call_id\":\"c1\",\"content\":\"[code.c, lines 1-3 of 3]\\nint a;"));
    CHECK(has(body(2), "\"tool_call_id\":\"c2\",\"content\":\"Error: there is no such tool"));
    CHECK(has(body(3), "\"tool_call_id\":\"c3\",\"content\":\"code.c:2: int b;\\n[1 match"));
    CHECK_STR(text_of(ed->ai->plan), "1. Change b.");
    CHECK(has(text_of(ed->ai->log), "── read_file {\"path\":\"code.c\"}\n[code.c, lines 1-3 of 3]\nint a;"));

    command(ed, "ai log");
    CHECK(editor_buf(ed) == ed->ai->log && drawn(ed, "search_grep"));
    type(ed, "q");

    char path[1024];                                    /* for models without tools */
    ai_config_path(path, sizeof path);
    write_file(path, "[provider]\nmodel = maker/tiny\napi_key_env =\ntools = false\n");
    answer(4, DELTA("ok"));
    ask(ed, "x");
    CHECK(spin(ed) && !has(body(4), "\"tools\":") && has(body(4), "You cannot open files"));
    finish(ed);
}

/* The model sees a file as it is in the editor; long results are cut for it
 * but are whole in the log. */
static void test_ai_agent_results(void)
{
    SoapEditor *ed = agent_editor();
    AiStrBuf big = { 0 };
    for (int i = 0; i < 400; i++)
        ai_strbuf_printf(&big, "row %03d %060d\n", i, i);
    write_file(tmp_path("big.txt"), ai_strbuf_str(&big));
    command(ed, "ws 1");
    type(ed, "ggx");
    command(ed, "ai");
    answer(1, CALL(0, "a", "read_file", "{\\\"path\\\":\\\"code.c\\\"}")
              CALL(1, "b", "read_file", "{\\\"path\\\":\\\"big.txt\\\"}"));
    answer(2, DELTA("ok"));
    ask(ed, "q");
    CHECK(spin(ed) && has(body(2), "\\nnt a;\\nint b;"));
    const AiBlock *b = &ed->ai->chat.blocks[2];
    CHECK(b->kind == AI_CALL && b->text.len < AI_RESULT_MAX + 64 && has(b->text.s, " bytes cut ...]"));
    CHECK(has(transcript(ed), "big.txt:1-400 (400 lines, cut: see :ai log)"));
    CHECK(!has(b->text.s, "row 200 ") && has(b->text.s, "row 399 ") && has(b->text.s, "row 000 "));
    const Buffer *log = ed->ai->log;
    size_t rows = 0;
    for (size_t i = 0; i < log->nlines; i++)
        rows += strncmp(log->lines[i].s, "row ", 4) == 0;
    CHECK(rows == 400);
    check_in_step(ed);
    ai_strbuf_free(&big);
    finish(ed);
}

static void test_ai_agent_fails(void)
{
    SoapEditor *ed = agent_editor();
    answer(1, CALL(0, "a", "list_files", "{\\\"glob\\\":\\\"code.c\\\"}"));
    answer(2, DELTA("half") CALL(0, "b", "list_files", "{}") "data: {\"error\":{\"message\":\"boom\"}}\n\n");
    answer(3, DELTA("fine"));
    ask(ed, "q");
    CHECK(spin(ed) && ed->ai->failed && has(transcript(ed), "half\n\n> Error: boom"));
    CHECK(ed->ai->chat.n == 4 && ai_chat_next_call(&ed->ai->chat) == NULL);
    check_in_step(ed);
    ai_ui_focus_prompt(ed);
    send_prompt(ed);                                    /* goes on: the first step still counts */
    CHECK(spin(ed) && !ed->ai->failed && !has(transcript(ed), "half"));
    CHECK(has(body(3), "\"tool_call_id\":\"a\"") && !has(body(3), "half"));
    CHECK(has(transcript(ed), "(1 file)\n\nfine"));
    check_in_step(ed);

    unlink(tmp_path("ai/n"));                           /* a model that never stops */
    ed->ai->curl = fake_curl("cat > /dev/null\ncat \"$d/sse1\"" OK_STATUS);
    command(ed, "ai clear");
    ask(ed, "loop");
    CHECK(spin(ed) && ed->ai->steps == AI_STEPS_MAX && has(transcript(ed), "> Paused after 50 steps"));
    ed->ai->curl = fake_curl("cat > \"$d/body9\"\ncat \"$d/sse3\"" OK_STATUS);
    size_t n = ed->ai->chat.n;
    ai_ui_focus_prompt(ed);
    send_prompt(ed);
    CHECK(spin(ed) && ed->ai->chat.n == n && !has(transcript(ed), "Paused"));
    check_in_step(ed);
    finish(ed);
}

/* Is there one result for each call in this request? */
static int paired(const char *json)
{
    size_t calls = 0, results = 0;
    for (const char *p = json; (p = strstr(p, "\"type\":\"function\",\"function\":{\"name\":\"")); p++)
        calls += strncmp(p - 2, "\",", 2) == 0;         /* after its id; not in "tools" */
    for (const char *p = json; (p = strstr(p, "\"role\":\"tool\"")); p++)
        results++;
    return calls == results;
}

/* Ctrl+c after any number of bytes, and between any two tools. */
static void test_ai_agent_interrupt(void)
{
    static const char sse[] = DELTA("hm") CALL(0, "a", "list_files", "{\\\"glob\\\":\\\"code.c\\\"}")
                              CALL(1, "b", "read_file", "{\\\"path\\\":\\\"code.c\\\"}");
    SoapEditor *ed = agent_editor();
    AiSession *ai = ed->ai;
    for (size_t cut = 0; cut <= sizeof sse + 2; cut += cut < sizeof sse - 1 ? 13 : 1) {
        size_t tools = cut < sizeof sse ? 0 : cut - sizeof sse;
        AiSse s = { 0 };
        command(ed, "ai clear");
        ai->curl = fake_curl("cat > /dev/null; sleep 60");
        ask(ed, "q");
        CHECK(ai->state == AI_STREAMING);
        ai_sse_feed(&s, sse, cut < sizeof sse ? cut : sizeof sse - 1, ai_agent_event, ed);
        ai_sse_free(&s);
        if (cut >= sizeof sse) { /* as if curl had ended well */
            ai_proc_stop(&ai->net.proc, now_ms());
            ai_transport_free(&ai->net);
            ai->state = AI_TOOLS;
            while (tools--)
                ai_agent_tool(ed);
        }
        keymap_handle(ed, CTRL_KEY('c'));
        CHECK(spin(ed) && ai_chat_next_call(&ai->chat) == NULL);
        CHECK(has(transcript(ed), "> [Interrupted by user]"));
        check_in_step(ed);
        ai->curl = fake_curl("cat > \"$d/body1\"\ncat \"$d/sse1\"" OK_STATUS);
        answer(1, DELTA("ok"));
        ask(ed, "go on");
        CHECK(spin(ed) && paired(body(1)) && has(body(1), "[Interrupted by user]\\n\\ngo on"));
        if (cut == sizeof sse + 1)
            CHECK(has(body(1), "[1 file]") && has(body(1), "\"b\",\"content\":\"[Interrupted by user]\""));
    }
    finish(ed);
}

/* ---- folds --------------------------------------------------------------------------------------- */

static void test_ai_fold_keys(void)
{
    SoapEditor *ed = agent_editor();
    answer(1, CALL(0, "a", "read_file", "{\\\"path\\\":\\\"code.c\\\"}")
              CALL(1, "b", "list_files", "{\\\"glob\\\":\\\"code.c\\\"}"));
    answer(2, DELTA("end"));
    ask(ed, "q");
    CHECK(spin(ed));
    Buffer *t = ed->ai->transcript;
    char closed[4096];
    snprintf(closed, sizeof closed, "%s", transcript(ed));
    type(ed, "za");
    CHECK(has(ed->msg, "in the AI Transcript"));        /* the Prompt has the focus */
    layout_focus_pane(&ed->layout, 0);
    CHECK(t->cur.row == t->nlines - 1);
    type(ed, "za");
    CHECK(has(ed->msg, "No tool call"));
    type(ed, "gg6jza");
    CHECK(strncmp(t->lines[6].s, "▾ read_file", strlen("▾ read_file")) == 0 && t->cur.row == 6);
    CHECK_STR(t->lines[8].s, "    int a;");
    CHECK(strncmp(t->lines[11].s, "▸ list_files", strlen("▸ list_files")) == 0);
    check_in_step(ed);
    type(ed, "5jza");                                   /* the second one, with the first open */
    CHECK_STR(t->lines[12].s, "    code.c");
    CHECK(t->cur.row == 11);
    check_in_step(ed);
    type(ed, "jza");                                    /* from inside it */
    CHECK(t->cur.row == 11);
    type(ed, "3kza");
    CHECK(t->cur.row == 6 && !t->dirty);
    CHECK_STR(transcript(ed), closed);

    layout_focus_pane(&ed->layout, 1);                  /* other cursors stay with their text */
    View *v = &layout_ws(&ed->layout)->panes[0].view;
    v->cur = (Pos){ 9, 0 };
    ed->ai->chat.blocks[1].folded = 0;
    ai_ui_update(ed, 1);
    CHECK_STR(t->lines[v->cur.row].s, "end");
    v->cur = (Pos){ 9, 2 };
    ed->ai->chat.blocks[1].folded = 1;
    ai_ui_update(ed, 1);
    CHECK(v->cur.row == 6);
    check_in_step(ed);
    finish(ed);
}

/* ---- the Plan ---------------------------------------------------------------------------------------- */

static void test_ai_plan(void)
{
    SoapEditor *ed = agent_editor();
    Buffer *p = ed->ai->plan;
    for (int i = 1; i <= 4; i++)
        answer(i, i == 1 ? DELTA("# One") : i == 2 ? DELTA("# Two") : i == 3 ? DELTA("# Three")
                                                                           : DELTA("# Four"));
    ask(ed, "q");
    CHECK(spin(ed) && !has(body(1), "The plan"));
    type(ed, "gam");
    CHECK(editor_buf(ed) == p && drawn(ed, "# One") && has(ed->msg, "PLAN"));
    CHECK(layout_ws(&ed->layout)->panes[layout_ws(&ed->layout)->active].col == 1);
    type(ed, "A, mine");
    keymap_handle(ed, KEY_ESC);
    CHECK_STR(text_of(p), "# One, mine");
    type(ed, "q");
    CHECK(editor_buf(ed) != p);
    command(ed, "ai plan");
    CHECK(editor_buf(ed) == p);
    CHECK_STR(text_of(p), "# One, mine");               /* closing it loses nothing */

    ask(ed, "r");
    CHECK(spin(ed) && has(body(2), "The plan, as the user edited it\\n\\n```\\n# One, mine\\n```"));
    CHECK_STR(text_of(p), "# Two");
    command(ed, "ai plan");
    type(ed, "u");
    CHECK_STR(text_of(p), "# One, mine");               /* the user's version */
    keymap_handle(ed, CTRL_KEY('r'));
    CHECK_STR(text_of(p), "# Two");

    ask(ed, "s");                                       /* not while the user types in it */
    command(ed, "ai plan");
    type(ed, "ix");
    CHECK(spin(ed));
    CHECK_STR(text_of(p), "x# Two");
    keymap_handle(ed, KEY_ESC);
    ai_tick(ed, now_ms());
    CHECK_STR(text_of(p), "# Three");
    type(ed, "u");
    CHECK_STR(text_of(p), "x# Two");

    command(ed, "ai stage");
    CHECK(ed->msg_error && has(ed->msg, "later"));
    command(ed, "qa");                                  /* a Plan is no unsaved file */
    CHECK(ed->quit);
    finish(ed);
}

/* ---- pins ------------------------------------------------------------------------------------------------ */

static void test_ai_drawer(void)
{
    SoapEditor *ed = agent_editor();
    const Workspace *w = layout_ws(&ed->layout);
    write_file(tmp_path("second.txt"), "2nd\n");
    for (int i = 1; i <= 3; i++)
        answer(i, DELTA("ok"));
    ask(ed, "look at @code.c and @second.txt.");
    CHECK(spin(ed) && ed->ai->pins.n == 2 && drawn(ed, "· 2ctx ·"));
    CHECK(has(body(1), "### code.c\\n\\n```\\nint a;\\nint b;\\nint c;\\n```\\n\\n### second.txt"));
    write_file(tmp_path("second.txt"), "changed\n");    /* read again for each message */
    ask(ed, "more");
    CHECK(spin(ed) && has(body(2), "changed") && !has(body(2), "2nd"));

    command(ed, "wiki ai");
    Buffer *wiki = editor_buf(ed);
    size_t panes = w->npanes;
    type(ed, "gac");
    CHECK(editor_buf(ed) == ed->ai->drawer && w->npanes == panes && drawn(ed, "@second.txt"));
    type(ed, "ix");
    CHECK(ed->msg_error && ed->mode == MODE_NORMAL);
    type(ed, "Gd");
    CHECK(ed->ai->pins.n == 2);
    keymap_handle(ed, KEY_ESC);
    type(ed, "dw");                                     /* only dd */
    CHECK(ed->ai->pins.n == 2);
    type(ed, "dd");
    CHECK(ed->ai->pins.n == 1 && !has(text_of(ed->ai->drawer), "second.txt"));
    type(ed, "ggdd");
    CHECK(ed->ai->pins.n == 1 && has(ed->msg, "No pinned item"));
    type(ed, "q");
    CHECK(editor_buf(ed) == wiki && w->npanes == panes && wiki->refs == 1);
    type(ed, "gac");
    ai_ui_focus_prompt(ed);
    type(ed, "gac");                                    /* it closes from anywhere */
    CHECK(editor_buf(ed) == wiki);
    type(ed, "q");
    type(ed, "gac");                                    /* in a window of its own */
    CHECK(editor_buf(ed) == ed->ai->drawer);
    type(ed, "Gddq");
    CHECK(ed->ai->pins.n == 0 && has(text_of(ed->ai->drawer), "Nothing is pinned"));
    CHECK(editor_buf(ed) != ed->ai->drawer);
    ask(ed, "bare");
    CHECK(spin(ed) && !has(body(3), "Pinned by the user") && !drawn(ed, "ctx ·"));
    type(ed, "gac");                                    /* left open: nothing leaks */
    finish(ed);
}

static void refuses(SoapEditor *ed, const char *text, const char *why)
{
    size_t n = ed->ai->chat.n, pins = ed->ai->pins.n;
    ask(ed, text);
    CHECK(ed->ai->state == AI_IDLE && ed->msg_error && has(ed->msg, why));
    if (!has(ed->msg, why))
        fprintf(stderr, "  %s: %s\n", text, ed->msg);
    CHECK(ed->ai->chat.n == n && ed->ai->pins.n == pins);
    CHECK_STR(text_of(ed->ai->prompt), text);
    type(ed, "dd");
}

static void test_ai_mention_rules(void)
{
    SoapEditor *ed = agent_editor();
    mkdir(tmp_path("hid"), 0700);
    write_file(tmp_path(".env"), "TOP SECRET\n");
    write_file(tmp_path("hid/x.txt"), "TOP SECRET\n");
    write_file(tmp_path(".aiignore"), "hid/\n");
    for (int i = 1; i <= 4; i++)
        answer(i, DELTA("ok"));
    refuses(ed, "@.env", "blocked by .env*");
    refuses(ed, "@hid/x.txt", "blocked by hid/");
    refuses(ed, "@code.c @none.c", "no such file");     /* all or nothing */
    refuses(ed, "@../x", "\"..\"");
    refuses(ed, "@/etc/passwd", "absolute");
    refuses(ed, "@ai", "folder");
    refuses(ed, "@output", "no window has output");
    refuses(ed, "@term", "no terminal is open");

    ask(ed, "thanks @alice, `@none.c` is fine");        /* plain words */
    CHECK(spin(ed) && ed->ai->pins.n == 0 && !has(body(1), "Pinned"));

    write_file(tmp_path(".aiignore"), "hid/\n!.env\n"); /* the user allows it, and is told */
    ask(ed, "@.env");
    CHECK(spin(ed) && has(body(2), "TOP SECRET"));
    CHECK(has(transcript(ed), "> Sent because .aiignore allows it") && !has(body(2), "Sent because"));
    write_file(tmp_path(".aiignore"), "");              /* and changes their mind */
    ask(ed, "again");
    CHECK(spin(ed) && has(body(3), "Not available: blocked by .env*") && !has(body(3), "TOP SECRET"));
    check_in_step(ed);
    unlink(tmp_path(".aiignore"));
    unlink(tmp_path(".env"));

    command(ed, "ai inspect");                          /* looking pins nothing */
    size_t pins = ed->ai->pins.n;
    ai_ui_focus_prompt(ed);
    type(ed, "i@code.c");
    keymap_handle(ed, KEY_ESC);
    command(ed, "ai inspect");
    CHECK(has(text_of(ed->ai->payload), "### code.c") && ed->ai->pins.n == pins);
    finish(ed);
}

static void test_ai_mention_tools(void)
{
    SoapEditor *ed = agent_editor();
    for (int i = 1; i <= 3; i++)
        answer(i, DELTA("ok"));
    command(ed, "ws 1");
    editor_scratch(ed, BUF_OUTPUT, "*make*", "code.c:1:1: error: no\n", 22, NULL);
    command(ed, "ai");
    ask(ed, "fix @output");
    CHECK(spin(ed) && has(body(1), "### @output: *make*\\n\\n```\\ncode.c:1:1: error: no"));

    command(ed, "ws 1");
    setenv("SHELL", "/bin/sh", 1);
    CHECK(editor_term_open(ed, TERM_AUTO) == 0);
    TermPane *tp = editor_term(ed);
    CHECK(tp != NULL);
    if (tp) {
        vterm_feed(&tp->vt, "hello from a program\r\n", 22);
        editor_set_mode(ed, MODE_NORMAL);
        command(ed, "ai");
        ask(ed, "see @term");
        CHECK(spin(ed) && has(body(2), "### @term: ") && has(body(2), "hello from a program"));
    }
    finish(ed);
}

void run_ai_agent_tests(void)
{
    RUN(test_ai_agent_loop);
    RUN(test_ai_agent_results);
    RUN(test_ai_agent_fails);
    RUN(test_ai_agent_interrupt);
    RUN(test_ai_fold_keys);
    RUN(test_ai_plan);
    RUN(test_ai_drawer);
    RUN(test_ai_mention_rules);
    RUN(test_ai_mention_tools);
}
