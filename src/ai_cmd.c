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
#include "syntax.h"

/* ---- :ai ------------------------------------------------------------------------------- */

/* A fence longer than any run of ` in the text, so that it cannot end early. */
static size_t fence_len(const char *s, size_t len)
{
    size_t most = 2, run = 0;
    for (size_t i = 0; i < len; i++) {
        run = s[i] == '`' ? run + 1 : 0;
        most = run > most ? run : most;
    }
    return most + 1;
}

static void put_fence(AiStrBuf *out, size_t n)
{
    while (n--)
        ai_strbuf_add(out, "`", 1);
}

/* The selection as a Markdown code block with its place above it. Nothing is
 * added when there is no selection. */
static void quote_selection(SoapEditor *ed, AiStrBuf *out)
{
    Pos from, to;
    const Buffer *b = editor_buf(ed);
    int linewise = editor_visual_range(ed, &from, &to);
    if (linewise < 0)
        return;
    if (linewise)
        to.col = buffer_line(b, to.row)->len;
    size_t len, last = to.col || to.row == from.row ? to.row : to.row - 1;
    char *text = buffer_get_range(b, from, to, &len); /* owned here */
    if (!text) {
        out->oom = 1;
        return;
    }
    size_t fence = fence_len(text, len);
    int code = b->syntax && !syntax_is_prose(b->syntax);
    ai_strbuf_printf(out, "%s:%zu-%zu\n\n", editor_display_path(ed, b->path), from.row + 1,
                     last + 1);
    put_fence(out, fence);
    ai_strbuf_printf(out, "%s\n", code ? b->syntax->name : "");
    ai_strbuf_add(out, text, len);
    ai_strbuf_puts(out, len && text[len - 1] == '\n' ? "" : "\n");
    put_fence(out, fence);
    ai_strbuf_puts(out, "\n\n");
    free(text);
}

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
    AiStrBuf quote = { 0 }; /* freed below; read before the workspace changes */
    quote_selection(ed, &quote);
    int rc = ai_session_start(ed) < 0 || ai_ui_open(ed) < 0 ? -1 : 0;
    if (rc == 0 && quote.len)
        rc = ai_ui_add_to_prompt(ed, quote.s, quote.len);
    if (rc == 0 && quote.oom)
        rc = -1;
    if (rc == 0)
        editor_msg(ed, "AI  ·  i writes  ·  Enter in NORMAL sends  ·  :wiki ai");
    else if (!ed->msg_error || !ed->msg[0])
        editor_error(ed, "Out of memory");
    ai_strbuf_free(&quote);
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
    size_t system = strlen(ai_chat_system()), draft = 0;
    for (size_t i = 0; i < ai->prompt->nlines; i++)
        draft += ai->prompt->lines[i].len + (i > 0);
    ai_strbuf_printf(&out, "# The next request\n\nPOST %s/chat/completions\n", ai->conf.base_url);
    if (ai->conf.api_key_env[0])
        ai_strbuf_printf(&out, "\nAuthorization: Bearer (the value of $%s, not shown)\n",
                         ai->conf.api_key_env);
    if (ai->conf.proxy_url[0])
        ai_strbuf_puts(&out, "\nSent through proxy_url from ai.conf\n");
    ai_strbuf_puts(&out, "\n| Part | Bytes | ~Tokens |\n|---|---|---|\n");
    part_row(&out, "System message", system);
    part_row(&out, "Conversation", ai_chat_bytes(&ai->chat) - system);
    part_row(&out, "Prompt, not sent yet", draft);
    part_row(&out, "Whole request", json.len);
    ai_strbuf_printf(&out, "\n```json\n%s\n```\n", ai_strbuf_str(&json));
    int rc = out.oom ? -1 : ai_ui_show_log(ed, out.s, out.len);
    if (out.oom)
        editor_error(ed, "Out of memory");
    else if (rc == 0)
        editor_msg(ed, "The exact request  ·  q closes");
    ai_strbuf_free(&json);
    ai_strbuf_free(&out);
    return rc;
}

static const struct {
    const char *name;
    int (*fn)(SoapEditor *ed);
} subs[] = {
    { "send",    ai_send },
    { "inspect", sub_inspect },
    { "clear",   ai_clear },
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
            return subs[i].fn(ed);
        editor_error(ed, ":ai opens AI mode; then :ai %s", subs[i].name);
        return -1;
    }
    editor_error(ed, "Unknown :ai %.*s  ·  try :ai, or :ai send, inspect, clear", (int)n, a->args);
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

/* In NORMAL and the sidebar, Ctrl+c is act_quit_hint(), which stops it too. */
void act_ai_stop(SoapEditor *ed) { ai_interrupt(ed); }
