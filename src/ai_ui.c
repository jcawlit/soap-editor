/* ai_ui.c — the windows of AI mode. See ai_ui.h. */
#include "ai_ui.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ai.h"
#include "editor.h"
#include "editor_alert.h"
#include "syntax.h"
#include "termpane.h"

#define NARROW 120 /* below this many columns :ai hides the sidebar */

enum { CHAT_WIDTH = 40, RIGHT_WIDTH = 60 };       /* the columns */
enum { TRANSCRIPT_HEIGHT = 82, PROMPT_HEIGHT = 18 }; /* in the chat's column */

/* ---- buffers ------------------------------------------------------------------------------- */

static Buffer *new_buffer(BufKind kind, const char *name)
{
    Buffer *b = buffer_new();
    if (!b || buffer_set_path(b, name) < 0) {
        buffer_free(b);
        return NULL;
    }
    b->kind = kind;
    b->readonly = kind != BUF_AI_PROMPT && kind != BUF_AI_BRIEF;
    b->syntax = syntax_named(kind == BUF_AI_TRANSCRIPT ? "chat" : "markdown");
    b->refs = 1; /* the session's */
    return b;
}

int ai_ui_make_buffers(AiSession *ai)
{
    ai->transcript = new_buffer(BUF_AI_TRANSCRIPT, "*ai*");
    ai->prompt = new_buffer(BUF_AI_PROMPT, "*ai:prompt*");
    ai->payload = new_buffer(BUF_AI_LOG, "*ai:payload*");
    ai->log = new_buffer(BUF_AI_LOG, "*ai:log*");
    ai->brief_buf = new_buffer(BUF_AI_BRIEF, "*ai:brief*");
    ai->drawer = new_buffer(BUF_AI_CONTEXT, "*ai:context*");
    ai->diff = new_buffer(BUF_AI_DIFF, "*ai:diff*");
    ai->command = new_buffer(BUF_AI_LOG, "*ai:command*");
    if (!ai->transcript || !ai->prompt || !ai->payload || !ai->log || !ai->brief_buf || !ai->drawer ||
        !ai->diff || !ai->command)
        return -1;
    ai->log->syntax = ai->drawer->syntax = ai->command->syntax = NULL; /* any text: no Markdown */
    ai->diff->syntax = syntax_named("diff");
    return 0;
}

void ai_ui_drop_buffers(AiSession *ai)
{
    Buffer **all[] = { &ai->transcript, &ai->prompt, &ai->payload, &ai->log,
                       &ai->brief_buf, &ai->drawer, &ai->diff, &ai->command, &ai->under };
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) {
        if (*all[i] && --(*all[i])->refs <= 0)
            buffer_free(*all[i]);
        *all[i] = NULL;
    }
}

/* ---- where things are ------------------------------------------------------------------- */

static size_t pane_of(const Workspace *w, const Buffer *b)
{
    for (size_t i = 0; i < w->npanes; i++)
        if (w->panes[i].view.buf == b)
            return i;
    return SIZE_MAX;
}

/* The AI workspace's index, or SIZE_MAX while there is none. */
static size_t ai_ws(const SoapEditor *ed)
{
    const AiSession *ai = ed->ai;
    for (size_t i = 0; ai && i < ed->layout.nws; i++)
        if (pane_of(&ed->layout.ws[i], ai->transcript) != SIZE_MAX ||
            pane_of(&ed->layout.ws[i], ai->prompt) != SIZE_MAX)
            return i;
    return SIZE_MAX;
}

int ai_ui_on_screen(const SoapEditor *ed)
{
    return ed->ai && ai_ws(ed) == ed->layout.active;
}

int ai_ui_busy(const SoapEditor *ed) { return ed->ai && ed->ai->state != AI_IDLE; }

void ai_ui_focus_prompt(SoapEditor *ed)
{
    const Buffer *b = ed->ai->prompt;
    size_t at = pane_of(layout_ws(&ed->layout), b);
    if (at == SIZE_MAX || (layout_buf(&ed->layout) == b && ed->mode != MODE_TREE))
        return; /* already there: INSERT stays INSERT */
    layout_focus_pane(&ed->layout, at);
    editor_set_mode(ed, MODE_NORMAL);
}

/* ---- the workspace ------------------------------------------------------------------------- */

static int is_chat(const SoapEditor *ed, const Buffer *b)
{
    return b && (b == ed->ai->transcript || b == ed->ai->prompt);
}

/* Is pane i beside the conversation, in a column without any of it? */
static int is_right(const SoapEditor *ed, const Workspace *w, size_t i)
{
    for (size_t k = 0; k < w->npanes; k++)
        if (w->panes[k].col == w->panes[i].col && is_chat(ed, w->panes[k].view.buf))
            return 0;
    return 1;
}

static int split(SoapEditor *ed, SplitDir dir)
{
    if (layout_split(&ed->layout, dir) == 0)
        return 0;
    editor_error(ed, "%d windows is the most: :q one first", LAYOUT_MAX_PANES);
    return -1;
}

/* A new, empty right column; the focus is on the conversation. 0 or -1. */
static int open_right(SoapEditor *ed)
{
    Workspace *w = layout_ws(&ed->layout);
    if (split(ed, SPLIT_RIGHT) < 0)
        return -1;
    if (tile_ncols(w) == 2) { /* (the split made them equal) */
        w->width[0] = CHAT_WIDTH;
        w->width[1] = RIGHT_WIDTH;
    }
    return 0;
}

static void chat_heights(const SoapEditor *ed, Workspace *w)
{
    w->panes[pane_of(w, ed->ai->transcript)].weight = TRANSCRIPT_HEIGHT;
    w->panes[pane_of(w, ed->ai->prompt)].weight = PROMPT_HEIGHT;
}

/* The Transcript over the Prompt, and on the right the file that had the
 * focus. Without one there is no right column until something needs it. */
static int build(SoapEditor *ed)
{
    Layout *L = &ed->layout;
    const View *v = layout_view(L);
    View file = v && v->buf && v->buf->kind == BUF_FILE ? *v : (View){ 0 };
    if (layout_tabnew(L) < 0) {
        editor_error(ed, "%d workspaces is the most: close one with :ws close",
                     LAYOUT_MAX_WORKSPACES);
        return -1;
    }
    Workspace *w = layout_ws(L);
    snprintf(w->name, sizeof w->name, "ai");
    layout_show_buffer(L, ed->ai->transcript);
    layout_split(L, SPLIT_BELOW);
    layout_show_buffer(L, ed->ai->prompt);
    chat_heights(ed, w);
    if (file.buf && open_right(ed) == 0) {
        layout_show_buffer(L, file.buf); /* the same Buffer: edits show in both */
        layout_view(L)->rowoff = file.rowoff;
        layout_view(L)->coloff = file.coloff;
    }
    if (ed->screen_cols < NARROW)
        ed->sidebar_visible = 0;
    return 0;
}

/* Bring back the Transcript or the Prompt if its window was closed. */
static int restore(SoapEditor *ed)
{
    Layout *L = &ed->layout;
    Workspace *w = layout_ws(L);
    const AiSession *ai = ed->ai;
    size_t t = pane_of(w, ai->transcript), p = pane_of(w, ai->prompt);
    if (t != SIZE_MAX && p != SIZE_MAX)
        return 0;
    layout_focus_pane(L, t != SIZE_MAX ? t : p);
    if (split(ed, SPLIT_BELOW) < 0)
        return -1;
    layout_show_buffer(L, t != SIZE_MAX ? ai->prompt : ai->transcript);
    if (t == SIZE_MAX) { /* it belongs above the Prompt */
        layout_sync(L);
        tile_move(w, 0, -1);
    }
    chat_heights(ed, w);
    return 0;
}

int ai_ui_open(SoapEditor *ed)
{
    size_t at = ai_ws(ed);
    if (at == SIZE_MAX && build(ed) < 0)
        return -1;
    while (at != SIZE_MAX && ed->layout.active != at)
        layout_cycle_ws(&ed->layout, 1);
    if (restore(ed) < 0)
        return -1;
    layout_focus_pane(&ed->layout, pane_of(layout_ws(&ed->layout), ed->ai->prompt));
    editor_set_mode(ed, MODE_NORMAL);
    return 0;
}

int ai_ui_focus_viewport(SoapEditor *ed)
{
    Layout *L = &ed->layout;
    const Workspace *w = layout_ws(L);
    if (!ed->ai || !is_chat(ed, layout_buf(L)))
        return 0;
    for (size_t i = 0; i < w->npanes; i++)
        if (is_right(ed, w, i))
            return layout_focus_pane(L, i);
    return open_right(ed);
}

/* Nothing there, or a tool's text, which can be had again. */
static int tool_fits(const View *v)
{
    return v->term ? v->term->exited : !v->buf || v->buf->kind != BUF_FILE;
}

int ai_ui_tool_window(SoapEditor *ed)
{
    Layout *L = &ed->layout;
    const Workspace *w = layout_ws(L);
    size_t last = SIZE_MAX;
    if (!ai_ui_on_screen(ed))
        return 0;
    for (size_t i = 0; i < w->npanes; i++) {
        if (!is_right(ed, w, i))
            continue;
        last = i;
        if (tool_fits(&w->panes[i].view))
            return layout_focus_pane(L, i) < 0 ? -1 : 1;
    }
    if (last != SIZE_MAX) { /* a file or a terminal: it stays, the tool goes below */
        layout_focus_pane(L, last);
        return split(ed, SPLIT_BELOW) < 0 ? -1 : 1;
    }
    size_t t = pane_of(w, ed->ai->transcript);
    layout_focus_pane(L, t != SIZE_MAX ? t : pane_of(w, ed->ai->prompt));
    return open_right(ed) < 0 ? -1 : 1;
}

int ai_ui_show(SoapEditor *ed, Buffer *b)
{
    Layout *L = &ed->layout;
    if (ai_ui_open(ed) < 0)
        return -1;
    size_t at = pane_of(layout_ws(L), b);
    if (at != SIZE_MAX)
        return layout_focus_pane(L, at);
    if (ai_ui_tool_window(ed) < 0)
        return -1;
    return layout_show_buffer(L, b);
}

/* ---- the workspace's mark --------------------------------------------------------------------- */

int ai_ui_mark(SoapEditor *ed, int alert)
{
    size_t at = ai_ws(ed);
    if (at == SIZE_MAX || at == ed->layout.active || ed->layout.ws[at].alert == alert)
        return 0;
    ed->layout.ws[at].alert = alert;
    return 1;
}

void ai_ui_notify(SoapEditor *ed, int failed)
{
    if (ai_ui_on_screen(ed))
        return;
    ai_ui_mark(ed, failed ? ALERT_WANTS : ALERT_DONE);
    if (!failed && !ed->msg[0] && !editor_prompting(ed))
        editor_msg(ed, "The AI has answered  ·  :ai goes there");
}
