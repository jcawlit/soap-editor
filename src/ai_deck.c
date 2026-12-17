/* ai_deck.c — the AI workspace, the Flight Deck:
 *
 *   ┌ Mission & Map ┬ viewer: the Spotlight, a file or a tool ┐
 *   │  (32%)        ├──────────────────────────────────────────┤
 *   │               │ Transcript                               │
 *   │               ├──────────────────────────────────────────┤
 *   │               │ Prompt                                   │
 *   └───────────────┴──────────────────────────────────────────┘
 *
 * Narrower than NARROW columns the left column is left out (gm brings it).
 * Every window that is not the Mission, the Transcript or the Prompt is a
 * viewer: files and tools open there, never over the conversation. See
 * ai_ui.h. */
#include <stdint.h>
#include <stdio.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"
#include "termpane.h"

#define NARROW 120 /* below this many columns: no Mission column, no sidebar */

enum { MISSION_WIDTH = 32, MAIN_WIDTH = 68 };
enum { VIEW_HEIGHT = 62, TRACE_HEIGHT = 28, PROMPT_HEIGHT = 10 }; /* the main column */
enum { VIEW_NARROW = 58, TRACE_NARROW = 32 };                     /* without the Mission */
enum { TRACE_ALONE = 82, PROMPT_ALONE = 18 };                     /* without a viewer */

static int is_chat(const SoapEditor *ed, const Buffer *b)
{
    return b && (b == ed->ai->transcript || b == ed->ai->prompt);
}

static int is_deck(const SoapEditor *ed, const Buffer *b)
{
    return is_chat(ed, b) || (b && b == ed->ai->mission);
}

static int is_viewer(const SoapEditor *ed, const Workspace *w, size_t i)
{
    return !is_deck(ed, w->panes[i].view.buf);
}

static int split(SoapEditor *ed, SplitDir dir)
{
    if (layout_split(&ed->layout, dir) == 0)
        return 0;
    editor_error(ed, "%d windows is the most: :q one first", LAYOUT_MAX_PANES);
    return -1;
}

/* The heights in the conversation's column, and the widths. */
static void sizes(const SoapEditor *ed, Workspace *w)
{
    size_t t = ai_ui_pane_of(w, ed->ai->transcript), p = ai_ui_pane_of(w, ed->ai->prompt);
    size_t m = ai_ui_pane_of(w, ed->ai->mission);
    if (t == SIZE_MAX || p == SIZE_MAX)
        return;
    int col = w->panes[t].col, viewers = 0;
    for (size_t i = 0; i < w->npanes; i++)
        viewers += w->panes[i].col == col && is_viewer(ed, w, i);
    int view = m == SIZE_MAX ? VIEW_NARROW : VIEW_HEIGHT;
    for (size_t i = 0; i < w->npanes; i++)
        if (w->panes[i].col == col && is_viewer(ed, w, i))
            w->panes[i].weight = view / viewers;
    w->panes[t].weight = !viewers ? TRACE_ALONE : m == SIZE_MAX ? TRACE_NARROW : TRACE_HEIGHT;
    w->panes[p].weight = viewers ? PROMPT_HEIGHT : PROMPT_ALONE;
    if (m != SIZE_MAX && tile_ncols(w) == 2) {
        w->width[w->panes[m].col] = MISSION_WIDTH;
        w->width[!w->panes[m].col] = MAIN_WIDTH;
    }
}

/* A new viewer above the Transcript, focused and empty. 0 or -1. */
static int open_viewer(SoapEditor *ed)
{
    Layout *L = &ed->layout;
    Workspace *w = layout_ws(L);
    size_t t = ai_ui_pane_of(w, ed->ai->transcript);
    layout_focus_pane(L, t != SIZE_MAX ? t : ai_ui_pane_of(w, ed->ai->prompt));
    if (split(ed, SPLIT_BELOW) < 0)
        return -1;
    if (t != SIZE_MAX) { /* above it */
        layout_sync(L);
        tile_move(w, 0, -1);
    }
    sizes(ed, w);
    return 0;
}

/* The Mission in a column of its own on the left; the focus stays. */
static int open_mission(SoapEditor *ed)
{
    Layout *L = &ed->layout;
    Workspace *w = layout_ws(L);
    size_t was = w->active, t = ai_ui_pane_of(w, ed->ai->transcript);
    if (t == SIZE_MAX || tile_ncols(w) >= LAYOUT_MAX_COLS) {
        editor_error(ed, "No room for the Mission: close a column first");
        return -1;
    }
    layout_focus_pane(L, t);
    if (split(ed, SPLIT_BELOW) < 0)
        return -1;
    layout_show_buffer(L, ed->ai->mission);
    layout_sync(L);
    tile_move(w, -1, 0); /* a new column at the left edge */
    sizes(ed, w);
    size_t m = ai_ui_pane_of(w, ed->ai->mission);
    layout_focus_pane(L, was + (m <= was)); /* everything after it moved by one */
    return 0;
}

/* The conversation, a viewer with the file that had the focus (or the
 * Spotlight), and on a wide screen the Mission. */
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
    if (open_viewer(ed) == 0) {
        layout_show_buffer(L, file.buf ? file.buf : ed->ai->spot); /* a file: the same Buffer */
        layout_view(L)->rowoff = file.rowoff;
        layout_view(L)->coloff = file.coloff;
    }
    if (ed->screen_cols < NARROW)
        ed->sidebar_visible = 0;
    else
        open_mission(ed);
    sizes(ed, w);
    return 0;
}

/* Bring back the Transcript or the Prompt if its window was closed. */
static int restore(SoapEditor *ed)
{
    Layout *L = &ed->layout;
    Workspace *w = layout_ws(L);
    const AiSession *ai = ed->ai;
    size_t t = ai_ui_pane_of(w, ai->transcript), p = ai_ui_pane_of(w, ai->prompt);
    if (t != SIZE_MAX && p != SIZE_MAX)
        return 0;
    if (t == SIZE_MAX && p == SIZE_MAX) { /* below the last viewer */
        for (size_t i = 0; i < w->npanes; i++)
            if (is_viewer(ed, w, i))
                t = i;
        layout_focus_pane(L, t != SIZE_MAX ? t : w->npanes - 1);
        if (split(ed, SPLIT_BELOW) < 0)
            return -1;
        layout_show_buffer(L, ai->transcript);
        t = w->active;
    }
    layout_focus_pane(L, t != SIZE_MAX ? t : p);
    if (split(ed, SPLIT_BELOW) < 0)
        return -1;
    layout_show_buffer(L, t != SIZE_MAX ? ai->prompt : ai->transcript);
    if (t == SIZE_MAX) { /* it belongs above the Prompt */
        layout_sync(L);
        tile_move(w, 0, -1);
    }
    sizes(ed, w);
    return 0;
}

int ai_ui_open(SoapEditor *ed)
{
    size_t at = ai_ui_ws(ed);
    int away = at != ed->layout.active;
    if (at == SIZE_MAX && build(ed) < 0)
        return -1;
    while (at != SIZE_MAX && ed->layout.active != at)
        layout_cycle_ws(&ed->layout, 1);
    if (restore(ed) < 0)
        return -1;
    ai_ui_mission(ed);
    if (away && ed->ai->spot_path.len && !ai_spot_paused(ed))
        ai_ui_place(ed, ed->ai->spot); /* what it did meanwhile */
    layout_focus_pane(&ed->layout, ai_ui_pane_of(layout_ws(&ed->layout), ed->ai->prompt));
    editor_set_mode(ed, MODE_NORMAL);
    return 0;
}

int ai_ui_toggle_mission(SoapEditor *ed)
{
    if (ai_ui_open(ed) < 0)
        return -1;
    Layout *L = &ed->layout;
    Workspace *w = layout_ws(L);
    size_t m = ai_ui_pane_of(w, ed->ai->mission);
    if (m == SIZE_MAX)
        return open_mission(ed);
    layout_focus_pane(L, m);
    editor_close_view(ed, 1); /* the session keeps the Buffer */
    sizes(ed, w);
    layout_focus_pane(L, ai_ui_pane_of(w, ed->ai->prompt));
    return 0;
}

int ai_ui_focus_viewport(SoapEditor *ed)
{
    Layout *L = &ed->layout;
    const Workspace *w = layout_ws(L);
    if (!ed->ai || !is_deck(ed, layout_buf(L)))
        return 0;
    for (size_t i = 0; i < w->npanes; i++)
        if (is_viewer(ed, w, i))
            return layout_focus_pane(L, i);
    return open_viewer(ed);
}

/* Nothing there, or a tool's text, which can be had again. */
static int tool_fits(const View *v)
{
    return v->term ? v->term->exited : !v->buf || v->buf->kind != BUF_FILE;
}

int ai_ui_tool_window(SoapEditor *ed)
{
    Layout *L = &ed->layout;
    Workspace *w = layout_ws(L);
    size_t last = SIZE_MAX;
    if (!ai_ui_on_screen(ed))
        return 0;
    for (size_t i = 0; i < w->npanes; i++) {
        if (!is_viewer(ed, w, i))
            continue;
        last = i;
        if (tool_fits(&w->panes[i].view))
            return layout_focus_pane(L, i) < 0 ? -1 : 1;
    }
    if (last == SIZE_MAX)
        return open_viewer(ed) < 0 ? -1 : 1;
    layout_focus_pane(L, last); /* a file or a terminal: it stays, the tool goes below */
    if (split(ed, SPLIT_BELOW) < 0)
        return -1;
    sizes(ed, w);
    return 1;
}

int ai_ui_show(SoapEditor *ed, Buffer *b)
{
    Layout *L = &ed->layout;
    if (ai_ui_open(ed) < 0)
        return -1;
    size_t at = ai_ui_pane_of(layout_ws(L), b);
    if (at != SIZE_MAX)
        return layout_focus_pane(L, at);
    if (ai_ui_tool_window(ed) < 0)
        return -1;
    return layout_show_buffer(L, b);
}

/* May b take this window without asking? */
static int replaceable(const SoapEditor *ed, const View *v)
{
    const Buffer *b = v->buf;
    if (v->term)
        return 0;
    if (!b)
        return 1;
    if (b->kind == BUF_FILE)
        return !b->dirty;
    return b != ed->ai->diff && b != ed->ai->brief_buf;
}

void ai_ui_place(SoapEditor *ed, Buffer *b)
{
    Layout *L = &ed->layout;
    Workspace *w = layout_ws(L);
    if (!ai_ui_on_screen(ed) || ai_ui_pane_of(w, b) != SIZE_MAX)
        return;
    size_t was = w->active;
    for (size_t i = 0; i < w->npanes; i++) {
        if (i == was || !is_viewer(ed, w, i) || !replaceable(ed, &w->panes[i].view))
            continue;
        layout_focus_pane(L, i);
        layout_show_buffer(L, b);
        layout_focus_pane(L, was);
        return;
    }
}
