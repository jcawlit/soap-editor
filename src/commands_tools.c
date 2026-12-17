/* commands_tools.c — ':' commands that open tools: :funcs, :wiki, :make, :run.
 *
 * :make and :run block while the program runs (Ctrl+C cancels it). The
 * output appears in a read-only "*output*" tab in the right-hand pane.
 */
#include "commands.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "editor.h"
#include "editor_paths.h"
#include "editor_refresh.h"
#include "editor_root.h"
#include "editor_term.h"
#include "lookup.h"
#include "runner.h"
#include "syntax.h"
#include "wiki.h"

int cmd_funcs(SoapEditor *ed, const CmdArgs *a)
{
    (void)a;
    Buffer *b = editor_buf(ed);
    size_t len, count;
    char name[300];
    if (!b || b->kind != BUF_FILE) {
        editor_error(ed, ":funcs needs a C file in the active window");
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

/* Remember the page on screen so q can come back to it. */
static void push_back(SoapEditor *ed)
{
    const Buffer *b = editor_buf(ed);
    if (!b || b->kind != BUF_WIKI)
        return;
    if (ed->wiki_nback == SOAP_WIKI_BACK) { /* full: forget the oldest */
        memmove(&ed->wiki_back[0], &ed->wiki_back[1],
                (SOAP_WIKI_BACK - 1) * sizeof ed->wiki_back[0]);
        ed->wiki_nback--;
    }
    snprintf(ed->wiki_back[ed->wiki_nback].topic, SOAP_WIKI_TOPIC, "%s", ed->wiki_topic);
    ed->wiki_back[ed->wiki_nback++].row = b->cur.row;
}

/* Show the wiki index (topic ""), a page by name, or search results in the
 * one read-only wiki tab, with the cursor on `row`. With `push`, the page
 * on screen is remembered for q (back). */
int wiki_show(SoapEditor *ed, const char *topic, size_t row, int push)
{
    char name[300];
    size_t len, hits = 1;
    const WikiPage *p = *topic ? wiki_find(topic) : NULL;
    char *text; /* owned here */
    if (!*topic) {
        text = wiki_index_text(&len);
        snprintf(name, sizeof name, "*wiki*");
    } else if (p) {
        text = wiki_page_text(ed, p, &len);
        snprintf(name, sizeof name, "*wiki:%s*", p->name);
    } else {
        text = wiki_search_text(ed, topic, &len, &hits);
        snprintf(name, sizeof name, "*wiki search: %.200s*", topic);
    }
    if (!text) {
        editor_error(ed, "Out of memory");
        return -1;
    }
    if (!hits) {
        free(text);
        editor_error(ed, "Nothing in the wiki matches \"%s\"  ·  :wiki lists the pages", topic);
        return -1;
    }
    if (push)
        push_back(ed);
    Buffer *b = editor_scratch(ed, BUF_WIKI, name, text, len, NULL);
    free(text);
    if (!b)
        return -1;
    snprintf(ed->wiki_topic, sizeof ed->wiki_topic, "%s", topic);
    b->syntax = syntax_named(p ? "wiki" : "wiki-list");
    b->hl_valid = 0;
    b->cur = (Pos){ row < b->nlines ? row : 0, 0 };
    editor_set_mode(ed, MODE_NORMAL);
    editor_msg(ed, "Enter follows a link  ·  q goes %s", ed->wiki_nback ? "back" : "back / closes");
    return 0;
}

/* q in the wiki: the previous page, or 0 if there is none (close it). */
int wiki_go_back(SoapEditor *ed)
{
    if (ed->wiki_nback == 0)
        return 0;
    ed->wiki_nback--;
    char topic[SOAP_WIKI_TOPIC];
    snprintf(topic, sizeof topic, "%s", ed->wiki_back[ed->wiki_nback].topic);
    return wiki_show(ed, topic, ed->wiki_back[ed->wiki_nback].row, 0) == 0;
}

/* :wiki [page | words] */
int cmd_wiki(SoapEditor *ed, const CmdArgs *a)
{
    char topic[256];
    size_t n = strlen(a->args);
    while (n && a->args[n - 1] == ' ')
        n--;
    snprintf(topic, sizeof topic, "%.*s", (int)n, a->args);
    const Buffer *cur = editor_buf(ed);
    int from_wiki = cur && cur->kind == BUF_WIKI;
    if (!from_wiki)
        ed->wiki_nback = 0; /* a fresh visit starts a fresh history */
    return wiki_show(ed, topic, 0, from_wiki);
}

static int poll_cancel(void *ctx)
{
    SoapEditor *ed = ctx;
    return ed->cancelled && ed->cancelled(ed);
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

static int show_output(SoapEditor *ed, char *const argv[], const char *dir, const char *out,
                       size_t len, int code)
{
    size_t total;
    char name[64], *text = format_output(argv, out, len, code, &total); /* owned here */
    if (code == 0)
        snprintf(name, sizeof name, "*output* [ok]");
    else
        snprintf(name, sizeof name, "*output* [exit %d]", code);
    Buffer *b = text ? editor_scratch(ed, BUF_OUTPUT, name, text, total, dir)
                     : NULL; /* the output window: reused, or a new one */
    if (!text)
        editor_error(ed, "Out of memory");
    free(text);
    if (!b)
        return -1;
    cursor_to_first_diagnostic(b);
    ed->search_on = 0; /* n is the next error now (results.c) */
    layout_sync(&ed->layout);
    editor_set_mode(ed, MODE_NORMAL);
    return 0;
}

/* Run argv in `dir` and show its output. */
static int run_tool(SoapEditor *ed, char *const argv[], const char *dir)
{
    char *out;
    size_t len;
    int code;
    editor_msg(ed, "Running %s…  (Ctrl+C cancels)", argv[0]);
    if (ed->redraw)
        ed->redraw(ed);
    if (runner_capture(argv, dir, NULL, poll_cancel, ed, &out, &len, &code) < 0) {
        editor_error(ed, "Cannot run %s: %s", argv[0], strerror(errno));
        return -1;
    }
    editor_refresh_soon(ed); /* it may have changed files */
    int rc = show_output(ed, argv, dir, out, len, code);
    free(out);
    if (rc == 0 && code == 0)
        editor_msg(ed, "%s finished  ·  q closes the output", argv[0]);
    else if (rc == 0)
        editor_error(ed, "%s failed (exit %d)  ·  Enter on a file:line jumps to it", argv[0],
                     code);
    return rc;
}

static int run_line(SoapEditor *ed, const char *line, int in_project)
{
    char **argv, dir[4096], prog[4096 + SOAP_PROMPT_MAX];
    size_t argc;
    const char *root = ed->tree.root.path;
    if (runner_split_args(line, &argv, &argc) < 0) {
        editor_error(ed, "Unterminated quote in command");
        return -1;
    }
    if (argc == 0) {
        runner_free_args(argv);
        editor_error(ed, "Usage: :run <program> [args...]");
        return -1;
    }
    int here = !in_project && window_dir(ed, dir, sizeof dir);
    if (here && argv[0][0] != '/' && strchr(argv[0], '/')) { /* ./soap: built in the project? */
        snprintf(prog, sizeof prog, "%s/%s", dir, argv[0]);
        here = access(prog, X_OK) == 0;
    }
    int rc = run_tool(ed, argv, here ? dir : root);
    runner_free_args(argv);
    return rc;
}

/* :make [args] always runs at the top of the project. */
int cmd_make(SoapEditor *ed, const CmdArgs *a)
{
    char line[SOAP_PROMPT_MAX + 8];
    snprintf(line, sizeof line, "make %s", a->args);
    return run_line(ed, line, 1);
}

/* :run program args: in the focused window's folder. */
int cmd_run(SoapEditor *ed, const CmdArgs *a) { return run_line(ed, a->args, 0); }

int cmd_term(SoapEditor *ed, const CmdArgs *a)
{
    (void)a;
    return editor_term_open(ed, TERM_AUTO);
}

/* :tabterm [DIR]: a terminal in a new workspace; with DIR, the workspace
 * works there too (editor_root.c). */
int cmd_tabterm(SoapEditor *ed, const CmdArgs *a)
{
    char dir[4096];
    struct stat st;
    if (!a->args[0])
        return editor_term_open(ed, TERM_WORKSPACE);
    if (path_resolve(ed, a->args, PATH_EXISTING, dir, sizeof dir) < 0)
        return -1;
    if (stat(dir, &st) < 0 || !S_ISDIR(st.st_mode)) {
        editor_error(ed, "%s is not a folder", dir);
        return -1;
    }
    if (editor_term_open_in(ed, TERM_WORKSPACE, dir) < 0)
        return -1;
    return editor_root_set(ed, dir);
}
