/* test_ai_agent.c — turns in which the model uses tools, and what the user
 * does around them: folds, the Plan, the context drawer, @mentions. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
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

/* ---- the loop ------------------------------------------------------------------------------ */

static void test_ai_agent_loop(void)
{
    SoapEditor *ed = agent_editor();
    ed->ai->mode = AI_SCOPE;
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
              "▸ edit_file (there is no such tool in SCOPE mode, only read_file, file_outline, search_grep, list_files, update_brief)\n"
              "▸ search_grep \"int b\" code.c (1 match)\n\n1. Change b.");
    check_in_step(ed);
    CHECK_STR(read_file(tmp_path("code.c")), "int a;\nint b;\nint c;\n");
    CHECK(has(body(1), "\"tools\":[{\"type\":\"function\"") && has(body(1), "SCOPE mode"));
    CHECK(has(body(2), "\"tool_call_id\":\"c1\",\"content\":\"[code.c:1-3 of 3]\\n   1 | int a;"));
    CHECK(has(body(2), "\"tool_call_id\":\"c2\",\"content\":\"Error: there is no such tool"));
    CHECK(has(body(3), "\"tool_call_id\":\"c3\",\"content\":\"code.c:2: int b;\\n[1 match"));
    CHECK_STR(text_of(ed->ai->brief_buf), "");           /* an answer is no Brief */
    CHECK(has(text_of(ed->ai->log), "── read_file {\"path\":\"code.c\"}\n[code.c:1-3 of 3]\n   1 | int a;"));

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
    ed->ai->mode = AI_SCOPE;
    AiStrBuf big = { 0 };
    for (int i = 0; i < 400; i++)
        ai_strbuf_printf(&big, "row %03d %0200d\n", i, i);
    write_file(tmp_path("big.txt"), ai_strbuf_str(&big));
    command(ed, "ws 1");
    type(ed, "ggx");
    command(ed, "ai");
    answer(1, CALL(0, "a", "read_file", "{\\\"path\\\":\\\"code.c\\\",\\\"intent\\\":\\\"find a\\\"}")
              CALL(1, "b", "search_grep", "{\\\"pattern\\\":\\\"row\\\",\\\"glob\\\":\\\"*.txt\\\"}"));
    answer(2, DELTA("ok"));
    ask(ed, "q");
    CHECK(spin(ed) && has(body(2), "   1 | nt a;\\n   2 | int b;"));
    const AiBlock *b = &ed->ai->chat.blocks[2];
    CHECK(b->kind == AI_CALL && b->text.len < AI_RESULT_MAX + 64 && has(b->text.s, " bytes cut ...]"));
    CHECK(has(transcript(ed), "search_grep \"row\" *.txt (150 matches, stopped early, cut: see :ai log)"));
    CHECK(!has(b->text.s, "row 075 ") && has(b->text.s, "row 149 ") && has(b->text.s, "row 000 "));
    CHECK(has(transcript(ed), "▸ read_file code.c:1-3 (3 lines) · find a\n"));
    const Buffer *log = ed->ai->log;
    size_t rows = 0;
    for (size_t i = 0; i < log->nlines; i++)
        rows += strncmp(log->lines[i].s, "big.txt:", 8) == 0;
    CHECK(rows == 150);
    check_in_step(ed);
    ai_strbuf_free(&big);
    finish(ed);
}

static void test_ai_agent_fails(void)
{
    SoapEditor *ed = agent_editor();
    ed->ai->mode = AI_SCOPE;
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
    ed->ai->mode = AI_SCOPE;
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
    ed->ai->mode = AI_SCOPE;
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
    focus(ed, ed->ai->transcript);
    CHECK(t->cur.row == t->nlines - 1);
    type(ed, "za");
    CHECK(has(ed->msg, "No tool call"));
    type(ed, "gg6jza");
    CHECK(strncmp(t->lines[6].s, "▾ read_file", strlen("▾ read_file")) == 0 && t->cur.row == 6);
    CHECK_STR(t->lines[8].s, "       1 | int a;");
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

    focus(ed, ed->ai->prompt);                          /* other cursors stay with their text */
    View *v = &layout_ws(&ed->layout)->panes[pane_with(ed, t)].view;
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

/* ---- the Mission Brief ---------------------------------------------------------------------------- */

#define FIX_B "{\\\"title\\\":\\\"Fix b\\\",\\\"write\\\":[\\\"code.c\\\"],\\\"run\\\":[\\\"make\\\"]," \
              "\\\"steps\\\":[\\\"Change b\\\",\\\"Test\\\"],\\\"map\\\":[\\\"code.c:2  b\\\"]}"
#define FIX_B_TEXT "# Mission: Fix b\nwrite  = code.c\nrun    = make\nbudget = 25 steps, 80k tok\n\n" \
                   "## Steps\n[ ] 1. Change b\n[ ] 2. Test\n\n## Codebase Map\n- code.c:2  b"

static void test_ai_brief_window(void)
{
    SoapEditor *ed = agent_editor();
    ed->ai->mode = AI_SCOPE;
    Buffer *p = ed->ai->brief_buf;
    answer(1, CALL(0, "b1", "update_brief", FIX_B));
    answer(2, DELTA("Fix b in code.c: launch it when it looks right."));
    answer(3, DELTA("ok"));
    ask(ed, "fix b");
    CHECK(spin(ed) && !ed->ai->failed);
    CHECK_STR(text_of(p), FIX_B_TEXT);
    CHECK(has(body(1), "SCOPE mode") && has(body(1), "\"name\":\"update_brief\""));
    CHECK(has(body(2), "\"tool_call_id\":\"b1\",\"content\":\"The Brief has changed (title, write, "
                       "run, steps, map). 0 of 2 steps are done. Once it is complete"));
    CHECK(has(transcript(ed), "▸ update_brief title, write, run, steps, map (0/2 steps)"));
    ask(ed, "thanks");
    CHECK(spin(ed) && !has(body(3), "The Mission Brief"));   /* it wrote it */

    type(ed, "gam");
    CHECK(editor_buf(ed) == ed->ai->diff && drawn(ed, "[AI:RUN ") && has(ed->msg, "RUN"));
    type(ed, "gam");
    CHECK(editor_buf(ed) == p && drawn(ed, "# Mission: Fix b") && has(ed->msg, "SCOPE") &&
          drawn(ed, "[AI:SCOPE "));
    command(ed, "8");
    type(ed, "o[ ] 3. Mine");
    keymap_handle(ed, KEY_ESC);
    type(ed, "q");
    CHECK(editor_buf(ed) != p);
    command(ed, "ai brief");
    CHECK(editor_buf(ed) == p && has(text_of(p), "[ ] 2. Test\n[ ] 3. Mine\n"));
    answer(4, DELTA("ok"));
    ask(ed, "and mine");                                /* the user's version goes along */
    CHECK(spin(ed) && has(body(4), "The Mission Brief, as the user sees it") &&
          has(body(4), "[ ] 3. Mine") && ed->ai->brief.nsteps == 3);

    command(ed, "ai brief");                            /* an error: the last good one counts */
    type(ed, "ggObogus");
    keymap_handle(ed, KEY_ESC);
    CHECK(ai_brief_sync(ed) < 0 && has(ed->msg, "The Brief, line 1: expected key = value"));
    CHECK(ed->ai->brief.nsteps == 3 && !strcmp(ed->ai->brief.title.s, "Fix b"));
    type(ed, "u");
    CHECK(ai_brief_sync(ed) == 0);

    answer(5, CALL(0, "b2", "update_brief", "{\\\"step_active\\\":1}"));
    answer(6, DELTA("ok"));
    ask(ed, "go on");                                   /* not while the user types in it */
    command(ed, "ai brief");
    type(ed, "ix");
    CHECK(spin(ed));
    CHECK(has(text_of(p), "x# Mission: Fix b") && has(text_of(p), "[ ] 1. Change b"));
    keymap_handle(ed, KEY_ESC);
    ai_tick(ed, now_ms());
    CHECK(has(text_of(p), "\n[>] 1. Change b\n") && !has(text_of(p), "x# Mission"));
    type(ed, "u");
    CHECK(has(text_of(p), "x# Mission"));
    type(ed, "u");

    command(ed, "ai run");                              /* the scope holds */
    CHECK(ed->ai->mode == AI_RUN && editor_buf(ed) == ed->ai->diff);
    answer(7, CALL(0, "w", "write_file", "{\\\"path\\\":\\\"other.c\\\",\\\"content\\\":\\\"x\\\"}")
              CALL(1, "u", "update_brief", "{\\\"write\\\":[\\\"**\\\"]}")
              CALL(2, "d", "update_brief", "{\\\"step_done\\\":1}"));
    answer(8, DELTA("Done."));
    ask(ed, "go");
    CHECK(spin(ed) && has(body(7), "RUN mode") && access(tmp_path("other.c"), F_OK) != 0);
    CHECK(has(body(8), "directly]\\nError: it is outside the mission's write scope (write = code.c)"));
    CHECK(has(body(8), "\"tool_call_id\":\"u\",\"content\":\"Error: the mission runs"));
    CHECK(has(body(8), "\"tool_call_id\":\"d\",\"content\":\"The Brief has changed (step_done). "
                       "1 of 3 steps are done.\""));
    CHECK(has(text_of(p), "[x] 1. Change b"));
    command(ed, "qa");                                  /* a Brief is no unsaved file */
    CHECK(ed->quit);
    finish(ed);
}

/* ---- pins ------------------------------------------------------------------------------------------------ */

static void test_ai_drawer(void)
{
    SoapEditor *ed = agent_editor();
    ed->ai->mode = AI_SCOPE;
    const Workspace *w = layout_ws(&ed->layout);
    write_file(tmp_path("second.txt"), "2nd\n");
    for (int i = 1; i <= 3; i++)
        answer(i, DELTA("ok"));
    ask(ed, "look at @code.c and @second.txt.");
    CHECK(spin(ed) && ed->ai->pins.n == 2 && drawn(ed, "· 2ctx ·"));
    CHECK(has(body(1), "### code.c\\n\\n```\\nint a;\\nint b;\\nint c;\\n```\\n\\n### second.txt"));
    write_file(tmp_path("second.txt"), "changed\n");    /* read again for each message */
    ask(ed, "more");
    CHECK(spin(ed) && has(body(2), "it has changed: this is how it is now)\\n\\n```\\nchanged"));
    CHECK(has(body(2), "2nd"));                         /* what was sent stays as it was... */
    CHECK(count_of(body(2), "### code.c") == 1);        /* ...and is not sent twice */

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
    ed->ai->mode = AI_SCOPE;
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

/* ---- Anthropic's API ----------------------------------------------------------------------------------- */

#define EV(type, more) "data: {\"type\":\"" type "\"," more "}\n\n"
#define START(i, part) EV("content_block_start", "\"index\":" #i ",\"content_block\":{" part "}")
#define PART(i, delta) EV("content_block_delta", "\"index\":" #i ",\"delta\":{" delta "}")
#define USED(in, cached) EV("message_start", "\"message\":{\"usage\":{\"input_tokens\":" #in \
                            ",\"cache_read_input_tokens\":" #cached ",\"output_tokens\":1}}")
#define STOP(why) EV("message_delta", "\"delta\":{\"stop_reason\":\"" why "\"}," \
                     "\"usage\":{\"output_tokens\":9}")

/* A request without the mark for the cache, which moves. */
static const char *unmarked(int n)
{
    static char out[2][40000];
    static const char mark[] = ",\"cache_control\":{\"type\":\"ephemeral\"}";
    char *to = out[n % 2];
    for (const char *s = body(n); *s;) {
        if (strncmp(s, mark, sizeof mark - 1) == 0)
            s += sizeof mark - 1;
        else
            *to++ = *s++;
    }
    *to = '\0';
    return out[n % 2];
}

/* Is all that request n - 1 had still there in request n, unchanged? */
static int goes_on(int n)
{
    const char *a = unmarked(n - 1), *b = unmarked(n);
    size_t same = 0;
    while (a[same] && a[same] == b[same])
        same++;
    return strcmp(a + same, "]}") == 0 && b[same] == ',';
}

static void test_ai_claude_turn(void)
{
    SoapEditor *ed = agent_editor();
    conf("api = anthropic\nbase_url = https://x.example/v1\nthinking = adaptive\n");
    answer(1, USED(1000, 0) START(0, "\"type\":\"thinking\",\"thinking\":\"\",\"signature\":\"\"")
              PART(0, "\"type\":\"thinking_delta\",\"thinking\":\"Let me\"")
              PART(0, "\"type\":\"thinking_delta\",\"thinking\":\" see.\\nOK\"")
              PART(0, "\"type\":\"signature_delta\",\"signature\":\"SIG1\"")
              START(1, "\"type\":\"text\",\"text\":\"\"")
              PART(1, "\"type\":\"text_delta\",\"text\":\"Reading.\"")
              START(2, "\"type\":\"tool_use\",\"id\":\"t1\",\"name\":\"read_file\",\"input\":{}")
              PART(2, "\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"path\\\":\"")
              PART(2, "\"type\":\"input_json_delta\",\"partial_json\":\"\\\"code.c\\\"}\"")
              START(3, "\"type\":\"tool_use\",\"id\":\"t2\",\"name\":\"list_files\",\"input\":{}")
              PART(3, "\"type\":\"input_json_delta\",\"partial_json\":\"\"") STOP("tool_use"));
    answer(2, USED(100, 900) START(0, "\"type\":\"text\",\"text\":\"It\"")
              PART(0, "\"type\":\"text_delta\",\"text\":\" has a.\"") STOP("end_turn"));
    answer(3, USED(100, 900) PART(0, "\"type\":\"text_delta\",\"text\":\"Yes.\"") STOP("end_turn"));
    ask(ed, "what is in @code.c");
    CHECK(spin(ed) && !ed->msg_error);
    CHECK(has(transcript(ed), AI "▸ thinking (2 lines)\n\nReading.\n\n▸ read_file code.c:1-3"));
    CHECK(has(transcript(ed), "▸ list_files ") && has(transcript(ed), "\n\nIt has a."));
    CHECK(has(read_file(tmp_path("ai/conf")), "/v1/messages\""));
    CHECK(has(body(2), "{\"type\":\"thinking\",\"thinking\":\"Let me see.\\nOK\",\"signature\":\"SIG1\"},"
                       "{\"type\":\"text\",\"text\":\"Reading.\"},{\"type\":\"tool_use\",\"id\":\"t1\""));
    CHECK(has(body(2), "\"id\":\"t2\",\"name\":\"list_files\",\"input\":{}}"));
    CHECK(count_of(body(2), "cache_control") == 3 && goes_on(2));
    CHECK(ed->ai->in == 1000 && ed->ai->cached == 900 && ed->ai->out == 9);
    CHECK(drawn(ed, "tok (90% cached)"));
    write_file(tmp_path("code.c"), "int z;\n");         /* news go to the end */
    ask(ed, "sure?");
    CHECK(spin(ed) && goes_on(3) && has(body(3), "int z;"));
    check_in_step(ed);

    command(ed, "ai inspect");
    CHECK(has(text_of(ed->ai->payload), "POST https://x.example/v1/messages\n\nx-api-key: (the value"));
    CHECK(has(text_of(ed->ai->payload), "had 1000 tokens; the server still had 900"));
    CHECK(!has(text_of(ed->ai->payload), SECRET));
    ed->ai->mode = AI_SCOPE;                             /* other tools: signatures no longer hold */
    answer(4, STOP("refusal"));
    ask(ed, "and now");
    CHECK(spin(ed) && ed->msg_error && has(ed->msg, "content filter") && !has(body(4), "SIG1"));
    finish(ed);
}

/* Reasoning from an OpenAI-style server: shown, folded, never sent back. */
static void test_ai_thinking(void)
{
    SoapEditor *ed = agent_editor();
    answer(1, "data: {\"choices\":[{\"delta\":{\"reasoning\":\"Hm\\u001b[2J\"}}]}\n\n"
              "data: {\"choices\":[{\"delta\":{\"reasoning\":\" hm\"}}]}\n\n" DELTA("Yes."));
    answer(2, DELTA("No."));
    ask(ed, "q");
    CHECK(spin(ed));
    CHECK_STR(transcript(ed), YOU "q\n\n" AI "▸ thinking (1 line)\n\nYes.");
    command(ed, "ai");
    focus(ed, ed->ai->transcript);
    CHECK(editor_buf(ed) == ed->ai->transcript);
    type(ed, "gg/thinking");
    keymap_handle(ed, KEY_ENTER);
    type(ed, "za");
    CHECK(has(transcript(ed), "▾ thinking (1 line)\n    Hm\xEF\xBF\xBD[2J hm\n\nYes."));
    type(ed, "za");
    CHECK(has(transcript(ed), "▸ thinking (1 line)\n\nYes."));
    check_in_step(ed);
    ask(ed, "r");
    CHECK(spin(ed) && !has(body(2), "Hm") && has(body(2), "Yes."));
    finish(ed);
}

static void test_ai_mention_tools(void)
{
    SoapEditor *ed = agent_editor();
    ed->ai->mode = AI_SCOPE;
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

/* What the user sends while the AI works is queued, shown, and goes with
 * the next request; if the turn ends first it starts the next; Ctrl+c gives
 * it back. */
static void test_ai_steer(void)
{
    SoapEditor *ed = agent_editor();
    answer(1, CALL(0, "r1", "read_file", "{\\\"path\\\":\\\"code.c\\\"}"));
    answer(2, DELTA("Read it, and c too."));
    ask(ed, "read code.c");
    CHECK(ed->ai->state == AI_STREAMING);
    ask(ed, "also look at c");                             /* while it works */
    CHECK(has(transcript(ed), "↳ queued steer: also look at c") && has(ed->msg, "Queued"));
    CHECK_STR(text_of(ed->ai->prompt), "");
    ask(ed, "and b");
    CHECK(spin(ed) && !ed->ai->failed && !ed->ai->steer.len);
    const char *b = body(2);
    CHECK(has(b, "\"role\":\"tool\"") && has(b, "also look at c\\n\\nand b"));
    CHECK(!has(body(1), "also look at c"));
    CHECK(has(transcript(ed), "Read it, and c too."));

    answer(3, DELTA("Done."));                             /* the turn ends first */
    answer(4, DELTA("Sure, b."));
    ask(ed, "one");
    ask(ed, "two");
    CHECK(spin(ed) && !ed->ai->failed);
    CHECK(has(body(4), "two") && !has(body(3), "two") && has(transcript(ed), "Sure, b."));

    answer(5, DELTA("slow"));                              /* Ctrl+c gives it back */
    ask(ed, "three");
    ask(ed, "four");
    ai_interrupt(ed);
    CHECK(spin(ed) && !ed->ai->steer.len);
    CHECK_STR(text_of(ed->ai->prompt), "four");
    CHECK(has(transcript(ed), "back in the Prompt"));
    finish(ed);
}

/* /commands in the Prompt; a /word that is none of them is sent. */
static void test_ai_slash(void)
{
    SoapEditor *ed = agent_editor();
    conf("[model.big]\nprovider = default\nmodel = maker/big\n");
    char lines[2000] = "";
    for (int i = 0; i < 60; i++) /* a result long enough to age */
        snprintf(lines + strlen(lines), sizeof lines - strlen(lines), "int v%d;\n", i);
    write_file(tmp_path("code.c"), lines);
    answer(1, CALL(0, "r1", "read_file", "{\\\"path\\\":\\\"code.c\\\"}"));
    answer(2, DELTA("one"));
    ask(ed, "read it");
    CHECK(spin(ed) && has(body(2), "int v59;"));

    ask(ed, "/model nope");                                /* the Prompt keeps it */
    CHECK(ed->msg_error && has(ed->msg, "no [model.nope]"));
    CHECK_STR(text_of(ed->ai->prompt), "/model nope");
    ai_ui_set_text(ed, ed->ai->prompt, "", 0);
    keymap_handle(ed, KEY_ESC);
    ask(ed, "/model big");
    CHECK(!ed->msg_error && has(ed->msg, "big") && !strcmp(ed->ai->model_pick, "big"));
    CHECK_STR(text_of(ed->ai->prompt), "");
    keymap_handle(ed, KEY_ESC);
    ask(ed, "/compact");
    CHECK(has(ed->msg, "Compacted: 1 older"));
    keymap_handle(ed, KEY_ESC);
    answer(3, DELTA("two"));
    ask(ed, "go on");
    CHECK(spin(ed) && has(body(3), "maker/big") && !has(body(3), "int v59;"));
    CHECK(has(body(3), "[Earlier read_file"));

    keymap_handle(ed, KEY_ESC);
    ask(ed, "/model");                                     /* back to ai.conf's */
    CHECK(!ed->ai->model_pick[0]);
    keymap_handle(ed, KEY_ESC);
    answer(4, DELTA("three"));
    ask(ed, "/usr/bin is a folder");                       /* not a command: sent */
    CHECK(spin(ed) && has(body(4), "/usr/bin is a folder") && has(body(4), "maker/tiny"));

    keymap_handle(ed, KEY_ESC);
    answer(5, DELTA("four"));
    ask(ed, "more");
    ask(ed, "/go");                                        /* not while it works */
    CHECK(has(ed->msg, "/go waits until the AI is done") && !ed->ai->steer.len);
    CHECK(spin(ed));
    ai_ui_set_text(ed, ed->ai->prompt, "", 0);

    keymap_handle(ed, KEY_ESC);
    write_file(tmp_path("ai/sh"), "#!/bin/sh\npwd > \"$0.cwd\"\n");
    chmod(tmp_path("ai/sh"), 0700);
    setenv("SHELL", tmp_path("ai/sh"), 1);
    ask(ed, "/term");                                      /* where the AI works */
    CHECK(editor_term(ed) != NULL && ed->mode == MODE_TERM);
    for (long long end = now_ms() + 3000; now_ms() < end && access(tmp_path("ai/sh.cwd"), F_OK);)
        nanosleep(&(struct timespec){ 0, 10000000 }, NULL);
    char want[1100];
    snprintf(want, sizeof want, "%s\n", ed->ai->root);
    CHECK_STR(read_file(tmp_path("ai/sh.cwd")), want);
    setenv("SHELL", "/bin/sh", 1);
    finish(ed);
}

void run_ai_agent_tests(void)
{
    RUN(test_ai_agent_loop);
    RUN(test_ai_agent_results);
    RUN(test_ai_agent_fails);
    RUN(test_ai_agent_interrupt);
    RUN(test_ai_fold_keys);
    RUN(test_ai_brief_window);
    RUN(test_ai_steer);
    RUN(test_ai_slash);
    RUN(test_ai_drawer);
    RUN(test_ai_mention_rules);
    RUN(test_ai_mention_tools);
    RUN(test_ai_claude_turn);
    RUN(test_ai_thinking);
}
