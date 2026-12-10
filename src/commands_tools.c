/* commands_tools.c — ':' commands that run tools: :funcs, :make, :run.
 *
 * :make and :run block while the program runs (Ctrl+C cancels it). The
 * output appears in a read-only "*output*" tab in the right-hand pane.
 */
#include "commands.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "editor.h"
#include "editor_term.h"
#include "lookup.h"
#include "runner.h"

int cmd_funcs(TrimEditor *ed, const CmdArgs *a)
{
    (void)a;
    Buffer *b = editor_buf(ed);
    size_t len, count;
    char name[300];
    if (!b || b->kind != BUF_FILE) {
        editor_error(ed, ":funcs needs a C file in the active tab");
        return -1;
    }
    char *text = lookup_funcs_text(b, &len, &count); /* owned here */
    if (!text) {
        editor_error(ed, "Out of memory");
        return -1;
    }
    const char *base = strrchr(b->path, '/');
    snprintf(name, sizeof name, "*funcs:%s*", base ? base + 1 : b->path);
    char *link = strdup(b->path); /* b->path must outlive the tab switch */
    Buffer *out = link ? editor_scratch(ed, BUF_FUNCS, name, text, len, link) : NULL;
    free(text);
    free(link);
    if (!out)
        return -1;
    editor_msg(ed, "%zu function%s  ·  Enter jumps, q closes", count, count == 1 ? "" : "s");
    return 0;
}

static int poll_cancel(void *ctx)
{
    TrimEditor *ed = ctx;
    return ed->cancelled && ed->cancelled(ed);
}

/* Focus the pane that should hold *output*: the one already showing it in
 * this workspace, else the right pane (created if there is only one). */
static int focus_output_pane(TrimEditor *ed)
{
    Workspace *w = layout_ws(&ed->layout);
    for (size_t p = 0; p < w->npanes; p++)
        for (size_t t = 0; t < w->panes[p].ntabs; t++) {
            const Buffer *b = w->panes[p].tabs[t].buf;
            if (b && b->kind == BUF_OUTPUT) {
                layout_focus_pane(&ed->layout, p);
                return 0;
            }
        }
    if (w->npanes == 1)
        return layout_split_empty(&ed->layout);
    layout_focus_pane(&ed->layout, 1);
    return 0;
}

/* Header line, captured output, footer: one malloc'd string (caller frees). */
static char *format_output(char *const argv[], const char *out, size_t len, int code,
                           size_t *total)
{
    char head[512], foot[64];
    size_t h = 0;
    for (size_t i = 0; argv[i] && h < sizeof head - 2; i++)
        h += (size_t)snprintf(head + h, sizeof head - h, "%s%s", i ? " " : "$ ", argv[i]);
    if (h >= sizeof head)
        h = sizeof head - 1;
    int nl = len && out[len - 1] != '\n';
    int f = code == 0 ? snprintf(foot, sizeof foot, "[ok]")
                      : snprintf(foot, sizeof foot, "[exit %d]", code);
    char *text = malloc(h + 1 + len + (size_t)nl + (size_t)f + 1);
    if (!text)
        return NULL;
    memcpy(text, head, h);
    text[h] = '\n';
    memcpy(text + h + 1, out, len);
    *total = h + 1 + len;
    if (nl)
        text[(*total)++] = '\n';
    memcpy(text + *total, foot, (size_t)f + 1);
    *total += (size_t)f;
    return text;
}

/* Put the cursor on the first file:line diagnostic, if there is one. */
static void cursor_to_first_diagnostic(Buffer *b)
{
    Diagnostic d;
    for (size_t r = 1; r < b->nlines; r++) {
        if (parse_diagnostic_line(b->lines[r].s, b->lines[r].len, &d)) {
            b->cur = (Pos){ r, 0 };
            return;
        }
    }
}

static int show_output(TrimEditor *ed, char *const argv[], const char *out, size_t len,
                       int code)
{
    size_t total;
    char name[64], *text = format_output(argv, out, len, code, &total); /* owned here */
    if (code == 0)
        snprintf(name, sizeof name, "*output* [ok]");
    else
        snprintf(name, sizeof name, "*output* [exit %d]", code);
    Buffer *b = NULL;
    if (text && focus_output_pane(ed) == 0)
        b = editor_scratch(ed, BUF_OUTPUT, name, text, total, ed->tree.root.path);
    free(text);
    if (!b) {
        editor_error(ed, "Cannot show output");
        return -1;
    }
    cursor_to_first_diagnostic(b);
    layout_sync(&ed->layout);
    editor_set_mode(ed, MODE_NORMAL);
    return 0;
}

/* Run argv in the workspace root and show its output. */
static int run_tool(TrimEditor *ed, char *const argv[])
{
    char *out;
    size_t len;
    int code;
    editor_msg(ed, "Running %s…  (Ctrl+C cancels)", argv[0]);
    if (ed->redraw)
        ed->redraw(ed);
    if (runner_capture(argv, ed->tree.root.path, NULL, poll_cancel, ed, &out, &len, &code) < 0) {
        editor_error(ed, "Cannot run %s: %s", argv[0], strerror(errno));
        return -1;
    }
    int rc = show_output(ed, argv, out, len, code);
    free(out);
    if (rc == 0 && code == 0)
        editor_msg(ed, "%s finished  ·  q closes the output", argv[0]);
    else if (rc == 0)
        editor_error(ed, "%s failed (exit %d)  ·  Enter on a file:line jumps to it", argv[0],
                     code);
    return rc;
}

/* ":make args" == ":run make args" */
int cmd_make(TrimEditor *ed, const CmdArgs *a)
{
    char line[TRIM_PROMPT_MAX + 8];
    snprintf(line, sizeof line, "make %s", a->args);
    CmdArgs run = *a;
    run.args = line;
    return cmd_run(ed, &run);
}

int cmd_run(TrimEditor *ed, const CmdArgs *a)
{
    char **argv;
    size_t argc;
    if (runner_split_args(a->args, &argv, &argc) < 0) {
        editor_error(ed, "Unterminated quote in command");
        return -1;
    }
    if (argc == 0) {
        runner_free_args(argv);
        editor_error(ed, "Usage: :run <program> [args...]");
        return -1;
    }
    int rc = run_tool(ed, argv);
    runner_free_args(argv);
    return rc;
}

int cmd_term(TrimEditor *ed, const CmdArgs *a)
{
    (void)a;
    return editor_term_open(ed, 0);
}

int cmd_tabterm(TrimEditor *ed, const CmdArgs *a)
{
    (void)a;
    return editor_term_open(ed, 1);
}
