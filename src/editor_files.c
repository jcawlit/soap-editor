/* editor_files.c — where files, terminals and tools open, saving, closing
 * and quitting: the policy over layout.c. See editor.h. */
#include "editor.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "ai_ui.h"
#include "editor_refresh.h"
#include "editor_rescue.h"
#include "syntax.h"
#include "editor_term.h"
#include "termpane.h"
#include "turn.h"

/* Would replacing the active view lose anything? Unsaved changes shown
 * nowhere else, or a running terminal, are kept unless `force` (files). */
static int keeps_view(SoapEditor *ed, const char *full, int force)
{
    const View *v = layout_view(&ed->layout);
    if (!v)
        return 0;
    if (v->term)
        return !((const TermPane *)v->term)->exited;
    if (force || !v->buf->dirty || v->buf->refs > 1 || (full && !strcmp(v->buf->path, full)))
        return 0;
    return 1;
}

/* The window a new view goes into when the active one must be kept: an
 * empty or read-only one in this workspace, else a new one. 0 or -1. */
static int other_window(SoapEditor *ed)
{
    Workspace *w = layout_ws(&ed->layout);
    for (size_t i = 0; i < w->npanes; i++) {
        const View *v = &w->panes[i].view;
        if (i != w->active && (view_empty(v) || (v->buf && v->buf->readonly &&
                                                 v->buf->kind != BUF_AI_TRANSCRIPT &&
                                                 v->buf->kind != BUF_AI_ROSTER)))
            return layout_focus_pane(&ed->layout, i);
    }
    if (layout_split(&ed->layout, SPLIT_AUTO) == 0)
        return 0;
    editor_error(ed, "%d windows is the most: :q one first", LAYOUT_MAX_PANES);
    return -1;
}

/* `b` was already loaded when it was opened again: reread it if it is out of
 * date, or (:e!) to drop the edits. Undo brings the old text back. */
static int refresh_open(SoapEditor *ed, Buffer *b, int force)
{
    DiskState now = buffer_disk_state(b);
    int on_disk = now == DISK_CHANGED || (now == DISK_SAME && b->disk.exists);
    if (!on_disk || !(force || (now == DISK_CHANGED && !b->dirty)) || buffer_reload(b) == 0)
        return 0;
    editor_error(ed, "Cannot reload %s: %s", b->path, strerror(errno));
    return -1;
}

int editor_open(SoapEditor *ed, const char *path, int force)
{
    if (ai_ui_focus_viewport(ed) < 0) /* files do not replace the AI's windows */
        return -1;
    char *full = layout_normalize_path(path); /* owned here */
    const View *v = layout_view(&ed->layout);
    Buffer *open = full ? layout_find_buffer(&ed->layout, full) : NULL;
    int was_here = open && v && v->buf == open; /* :e! on the file in this window */
    int keep = full && keeps_view(ed, full, force);
    if (keep && v->buf) {
        editor_error(ed, "No write since last change in %s (:w, or :e! %s to discard)",
                     editor_display_path(ed, v->buf->path), path);
        free(full);
        return -1;
    }
    free(full);
    if (keep && other_window(ed) < 0) /* a running terminal stays put */
        return -1;
    if (layout_open(&ed->layout, path) < 0) {
        editor_error(ed, "Cannot open %s: %s", path, strerror(errno));
        return -1;
    }
    Buffer *b = editor_buf(ed);
    if (refresh_open(ed, b, open == b && force && was_here) < 0)
        return -1;
    if (!b->syntax)
        b->syntax = syntax_for_path(b->path);
    tree_select_path(&ed->tree, b->path);
    editor_msg(ed, "\"%s\" %zu lines", editor_display_path(ed, b->path), b->nlines);
    rescue_hint(ed);
    return 0;
}

Buffer *editor_edit_buf(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (b && b->kind == BUF_TERM) {
        editor_error(ed, "Terminal text is read-only here: i types into the program");
        return NULL;
    }
    if (b && b->readonly) {
        editor_error(ed, "%s is read-only (q closes it)", b->path);
        return NULL;
    }
    return b;
}

/* The pane in this workspace already showing a tool view of `kind`. */
static size_t find_tool(const SoapEditor *ed, BufKind kind)
{
    const Workspace *w = layout_ws(&ed->layout);
    for (size_t i = 0; i < w->npanes; i++) {
        const Buffer *b = w->panes[i].view.buf;
        if (b && b->kind == kind)
            return i;
    }
    return SIZE_MAX;
}

/* Show `text` read-only in the window for tools of this kind (one per kind
 * per workspace): the existing one, the active window if it is empty, or a
 * new window. The AI workspace keeps tools in its right column (ai_ui.h). */
Buffer *editor_scratch(SoapEditor *ed, BufKind kind, const char *name, const char *text,
                       size_t len, const char *link)
{
    size_t at = find_tool(ed, kind);
    int placed = at == SIZE_MAX ? ai_ui_tool_window(ed) : 0;
    if (placed < 0)
        return NULL;
    if (at != SIZE_MAX)
        layout_focus_pane(&ed->layout, at);
    else if (!placed && layout_view(&ed->layout) && layout_split(&ed->layout, SPLIT_AUTO) < 0) {
        editor_error(ed, "%d windows is the most: :q one first", LAYOUT_MAX_PANES);
        return NULL;
    }
    Buffer *b = at != SIZE_MAX ? editor_buf(ed) : buffer_new();
    char *link_copy = link ? strdup(link) : NULL; /* owned by the buffer below */
    if (!b || (link && !link_copy) || buffer_set_text(b, text, len) < 0 ||
        buffer_set_path(b, name) < 0) {
        free(link_copy);
        if (b && at == SIZE_MAX)
            buffer_free(b);
        editor_error(ed, "Cannot open %s: out of memory", name);
        return NULL;
    }
    free(b->link);
    b->link = link_copy;
    free(b->query); /* what a list shown here before was about */
    b->query = NULL;
    b->result_row = 0;
    b->syntax = NULL;
    b->kind = kind;
    b->readonly = 1;
    b->hl_valid = 0;
    if (at == SIZE_MAX)
        layout_show_buffer(&ed->layout, b);
    return b;
}

long editor_write(SoapEditor *ed, Buffer *b, int force)
{
    const char *name = editor_display_path(ed, b->path);
    if (!force && buffer_disk_state(b) == DISK_CHANGED) {
        editor_error(ed, "%s changed on disk (:w! overwrites it, :e! loads it)", name);
        return -1;
    }
    Turn *turn = turn_before_save(ed, b->path);
    long bytes = buffer_save(b);
    if (turn && bytes >= 0)
        turn_after_save(turn, b->path);
    if (bytes < 0)
        editor_error(ed, "Cannot write %s: %s", name, strerror(errno));
    else
        editor_refresh_soon(ed);
    return bytes;
}

int editor_save(SoapEditor *ed, int force)
{
    Buffer *b = editor_buf(ed);
    if (!b) {
        editor_error(ed, "No file to write");
        return -1;
    }
    if (b->kind != BUF_FILE) {
        editor_error(ed, "%s is not a file; nothing to write", b->path);
        return -1;
    }
    long bytes = editor_write(ed, b, force);
    if (bytes < 0)
        return -1;
    editor_msg(ed, "\"%s\" %zuL, %ldB written", editor_display_path(ed, b->path), b->nlines,
               bytes);
    return 0;
}

/* Is a program (an agent, a build) running in this terminal, or only its shell? */
static int busy(const TermPane *tp) { return tp && !tp->exited && !termpane_at_prompt(tp); }

static void running_name(const TermPane *tp, char *out, size_t cap)
{
    termpane_program(tp, out, cap);
    if (!out[0])
        termpane_title(tp, out, cap);
}

int editor_busy_error(SoapEditor *ed, const Workspace *w, const char *how)
{
    for (size_t p = 0; p < w->npanes; p++) {
        char name[64];
        const TermPane *tp = w->panes[p].view.term;
        if (!busy(tp))
            continue;
        running_name(tp, name, sizeof name);
        editor_error(ed, "%s is still running in workspace %d (%s stops it)", name,
                     (int)(w - ed->layout.ws) + 1, how);
        return -1;
    }
    return 0;
}

int editor_close_view(SoapEditor *ed, int force)
{
    const TermPane *tp = editor_term(ed);
    if (!force && busy(tp)) {
        char name[64];
        running_name(tp, name, sizeof name);
        editor_error(ed, "%s is still running (:q! stops it)", name);
        return -1;
    }
    ed->term_copy_of = NULL; /* a closed terminal's address may be reused */
    switch (layout_close_view(&ed->layout, force)) {
    case CLOSE_DIRTY:
        editor_error(ed, "No write since last change (:w, or add ! to discard)");
        return -1;
    case CLOSE_QUIT:
        ed->quit = 1;
        return 0;
    case CLOSE_OK:
        break;
    }
    if (ed->mode != MODE_TREE)
        editor_set_mode(ed, MODE_NORMAL);
    return 0;
}

int editor_quit_all(SoapEditor *ed, int force)
{
    const Layout *L = &ed->layout;
    const Buffer *first = NULL;
    size_t unsaved = 0;
    size_t it = 0;
    for (const Buffer *b; (b = layout_next_buffer(L, &it));)
        if (b->dirty && b->kind == BUF_FILE && b != first) {
            first = first ? first : b;
            unsaved++;
        }
    if (unsaved && !force) {
        editor_error(ed, "Unsaved changes in %s%s (:w them, or :qa! to discard)",
                     editor_display_path(ed, first->path), unsaved > 1 ? " and others" : "");
        return -1;
    }
    for (size_t w = 0; w < L->nws && !force; w++)
        if (editor_busy_error(ed, &L->ws[w], ":qa!") < 0)
            return -1;
    ed->quit = 1;
    return 0;
}
