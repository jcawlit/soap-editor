/* ai_cmd.c — :ai with its subcommands, and the keys of AI mode.
 *
 * To add a subcommand: write sub_xxx() and add a row to subs[]. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "ai.h"
#include "ai_ui.h"
#include "commands.h"
#include "editor.h"

/* ---- :ai ------------------------------------------------------------------------------- */

/* The first :ai: write ai.conf and show it. 1 if it did, 0 if there is one. */
static int first_time(SoapEditor *ed)
{
    char path[1024];
    if (ai_config_path(path, sizeof path) < 0) {
        editor_error(ed, "Cannot locate ai.conf: is $HOME set?");
        return -1;
    }
    int made = ai_config_create(ed, path);
    if (made <= 0)
        return made;
    if (editor_open(ed, path, 0) < 0)
        return -1;
    editor_set_mode(ed, MODE_NORMAL);
    editor_msg(ed, "Choose a model here and :w, then :ai  ·  :wiki ai explains the rest");
    return 1;
}

static int open_ai(SoapEditor *ed)
{
    int made = ed->ai ? 0 : first_time(ed);
    if (made)
        return made < 0 ? -1 : 0;
    char where[1100];
    size_t len;
    char *text = ai_selection(ed, &len, where, sizeof where); /* before the workspace changes */
    int rc = ai_session_start(ed) < 0 || ai_ui_open(ed) < 0 ? -1 : 0;
    if (rc == 0 && text)
        rc = ai_pin_selection(ed, text, len, where);
    if (rc == 0 && text)
        editor_msg(ed, "Pinned %s  ·  gac lists what is pinned", where);
    else if (rc == 0)
        editor_msg(ed, "AI  ·  i writes  ·  Enter in NORMAL sends  ·  :wiki ai");
    free(text);
    return rc;
}

/* ---- subcommands -------------------------------------------------------------------------- */

static void part_row(AiStrBuf *out, const char *name, size_t bytes)
{
    ai_strbuf_printf(out, "| %s | %zu | %zu |\n", name, bytes, bytes / 4);
}

/* :ai inspect — exactly what would be sent now, and how big each part is. */
static int sub_inspect(SoapEditor *ed)
{
    AiStrBuf json = { 0 }, out = { 0 }; /* both freed below */
    if (ai_next_request(ed, &json) < 0) {
        ai_strbuf_free(&json);
        return -1;
    }
    const AiSession *ai = ed->ai;
    size_t draft = 0, talk = ai_chat_bytes(&ai->chat), pins = ai_context_bytes(&ai->pins);
    for (size_t i = 0; i < ai->prompt->nlines; i++)
        draft += ai->prompt->lines[i].len + (i > 0);
    ai_strbuf_printf(&out, "# The next request\n\nPOST %s%s\n", ai->conf.base_url,
                     ai_api_path(ai->conf.api));
    if (ai->conf.api_key_env[0])
        ai_strbuf_printf(&out, "\n%s(the value of $%s, not shown)\n",
                         ai_api_auth(ai->conf.api), ai->conf.api_key_env);
    if (ai->conf.proxy_url[0])
        ai_strbuf_puts(&out, "\nSent through proxy_url from ai.conf\n");
    ai_strbuf_puts(&out, "\n| Part | Bytes | ~Tokens |\n|---|---|---|\n");
    part_row(&out, "System message and tools", ai_sent_bytes(ai) - talk - pins);
    part_row(&out, "Pinned, not sent yet (gac)", pins);
    part_row(&out, "Conversation", talk);
    part_row(&out, "Prompt, not sent yet", draft);
    part_row(&out, "Whole request", json.len);
    if (ai->in)
        ai_strbuf_printf(&out, "\nThe last request had %ld tokens; the server still had %ld of "
                               "them. The answer had %ld.\n", ai->in, ai->cached, ai->out);
    ai_strbuf_printf(&out, "\n```json\n%s\n```\n", ai_strbuf_str(&json));
    int rc = out.oom ? -1 : 0;
    if (rc < 0)
        editor_error(ed, "Out of memory");
    else
        ai_ui_set_text(ed, ai->payload, out.s, out.len);
    if (rc == 0 && (rc = ai_ui_show(ed, ai->payload)) == 0)
        editor_msg(ed, "The exact request  ·  q closes");
    ai_strbuf_free(&json);
    ai_strbuf_free(&out);
    return rc;
}

static int sub_drop(SoapEditor *ed) { return ai_drop(ed, 0); }
static int sub_drop_now(SoapEditor *ed) { return ai_drop(ed, 1); }
static int sub_cleanup(SoapEditor *ed) { return ai_cleanup(ed, 0); }
static int sub_cleanup_all(SoapEditor *ed) { return ai_cleanup(ed, 1); }

/* :ai! clear — forget the edits too. */
static int sub_clear_all(SoapEditor *ed)
{
    if (ed->ai->state == AI_IDLE && ed->ai->changes.n && ai_drop(ed, 1) < 0)
        return -1;
    return ai_clear(ed);
}

static const struct {
    const char *name;
    int (*fn)(SoapEditor *ed);
    int (*bang)(SoapEditor *ed); /* with a !; NULL = the same */
} subs[] = {
    { "send",    ai_send,          NULL },
    { "inspect", sub_inspect,      NULL },
    { "clear",   ai_clear,         sub_clear_all },
    { "scope",   ai_show_scope,    NULL },
    { "brief",   ai_show_brief,    NULL },
    { "context", ai_toggle_drawer, NULL },
    { "log",     ai_show_log,      NULL },
    { "run",     ai_show_run,      NULL },
    { "go",      ai_go,            NULL },
    { "follow",  ai_spot_follow,   NULL },
    { "diff",    ai_review_show,   NULL },
    { "land",    ai_land,          NULL },
    { "apply",   ai_land,          NULL }, /* its old name */
    { "drop",    sub_drop,         sub_drop_now },
    { "resume",  ai_resume,        NULL },
    { "cleanup", sub_cleanup,      sub_cleanup_all },
};
#define NSUBS (sizeof subs / sizeof subs[0])

const char *cmd_ai_name(size_t i) { return i < NSUBS ? subs[i].name : NULL; }

int cmd_ai(SoapEditor *ed, const CmdArgs *a)
{
    size_t n = strlen(a->args);
    while (n && a->args[n - 1] == ' ')
        n--;
    if (!n)
        return open_ai(ed);
    for (size_t i = 0; i < NSUBS; i++) {
        if (strlen(subs[i].name) != n || strncmp(subs[i].name, a->args, n) != 0)
            continue;
        if (ed->ai)
            return (a->bang && subs[i].bang ? subs[i].bang : subs[i].fn)(ed);
        editor_error(ed, ":ai opens AI mode; then :ai %s", subs[i].name);
        return -1;
    }
    editor_error(ed, "Unknown :ai %.*s  ·  try send, go, scope, brief, run, diff, land, drop, follow, "
                     "resume, cleanup, context, log, inspect, clear", (int)n, a->args);
    return -1;
}

/* ---- keys ----------------------------------------------------------------------------------- */

void act_ai_send(SoapEditor *ed)
{
    if (ai_ui_on_screen(ed))
        ai_send(ed);
    else
        editor_msg(ed, ":ai opens AI mode");
}

void act_ai_land(SoapEditor *ed)
{
    if (ed->ai)
        ai_land(ed);
    else
        editor_msg(ed, ":ai opens AI mode");
}

void act_ai_drop(SoapEditor *ed)
{
    if (ed->ai)
        ai_drop(ed, 0);
    else
        editor_msg(ed, ":ai opens AI mode");
}

void act_ai_mission(SoapEditor *ed)
{
    if (ed->ai)
        ai_ui_toggle_mission(ed);
    else
        editor_msg(ed, ":ai opens AI mode");
}

/* L and X: only in the diff window, where they are what gal and gax are. */
static int in_review(SoapEditor *ed)
{
    if (ed->ai && layout_buf(&ed->layout) == ed->ai->diff)
        return 1;
    editor_msg(ed, "L and X land and drop the AI's edits in its diff (:ai diff)");
    return 0;
}

void act_ai_review_land(SoapEditor *ed)
{
    if (in_review(ed))
        ai_land(ed);
}

void act_ai_review_drop(SoapEditor *ed)
{
    if (in_review(ed))
        ai_drop(ed, 0);
}

/* In NORMAL and the sidebar, Ctrl+c is act_quit_hint(), which stops it too. */
void act_ai_stop(SoapEditor *ed) { ai_interrupt(ed); }
