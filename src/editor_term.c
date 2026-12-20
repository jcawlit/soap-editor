/* editor_term.c — terminal windows: placement, focus and modes. See editor_term.h. */
#include "editor_term.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "editor.h"
#include "turn.h"
#include "editor_paths.h"
#include "keymap.h"

TermPane *editor_term(const SoapEditor *ed)
{
    const View *t = layout_view(&ed->layout);
    return t ? t->term : NULL;
}

size_t editor_terms(const SoapEditor *ed, TermPane **out, size_t cap)
{
    const Layout *L = &ed->layout;
    size_t n = 0;
    for (size_t w = 0; w < L->nws; w++)
        for (size_t p = 0; p < L->ws[w].npanes; p++) {
            TermPane *tp = L->ws[w].panes[p].view.term;
            if (tp && tp->fd >= 0 && n < cap)
                out[n++] = tp;
        }
    return n;
}

static void announce(SoapEditor *ed)
{
    char key[32];
    if (keymap_label(ed, KM_TERM, "stop_typing", key, sizeof key) == 0 ||
        keymap_label(ed, KM_TERM, "term_leave", key, sizeof key) == 0)
        editor_msg(ed, "Terminal  ·  %s returns to NORMAL (then :q closes it)", key);
}

/* Make the active pane the place for a new terminal; see editor_term_open. */
static int make_room(SoapEditor *ed, TermWhere where)
{
    Layout *L = &ed->layout;
    int full = layout_ws(L)->npanes >= LAYOUT_MAX_PANES;
    if (where == TERM_WORKSPACE || (where == TERM_AUTO && full)) {
        if (layout_tabnew(L) == 0)
            return 0;
        editor_error(ed, "%d workspaces is the most: close one with :ws close",
                     LAYOUT_MAX_WORKSPACES);
        return -1;
    }
    if (where == TERM_AUTO && !layout_view(L))
        return 0; /* an empty window: use it */
    if (layout_split(L, where == TERM_RIGHT ? SPLIT_RIGHT
                        : where == TERM_BELOW ? SPLIT_BELOW : SPLIT_AUTO) == 0)
        return 0;
    editor_error(ed, "%d windows is the most: :q one first, or :tabterm", LAYOUT_MAX_PANES);
    return -1;
}

int editor_term_open(SoapEditor *ed, TermWhere where) { return editor_term_open_in(ed, where, NULL); }

int editor_term_open_in(SoapEditor *ed, TermWhere where, const char *in)
{
    Layout *L = &ed->layout;
    char dir[4096]; /* start where the focused window is */
    int has_dir = in ? snprintf(dir, sizeof dir, "%s", in) < (int)sizeof dir
                     : window_dir(ed, dir, sizeof dir);
    if (make_room(ed, where) < 0)
        return -1;
    Geometry g;
    editor_geometry(ed, &g);
    int rows = g.text_rows > 0 ? g.text_rows : 24;
    int cols = g.pane_w[layout_ws(L)->active] > 0 ? g.pane_w[layout_ws(L)->active] : 80;
    TermPane *tp = termpane_spawn(NULL, has_dir ? dir : ed->tree.root.path, rows, cols);
    if (!tp) {
        editor_error(ed, "Cannot start a terminal: %s", strerror(errno));
        return -1;
    }
    layout_show_term(L, tp);
    ed->last_focus = tp;
    editor_set_mode(ed, MODE_TERM);
    announce(ed);
    return 0;
}

int editor_term_enter(SoapEditor *ed)
{
    TermPane *tp = editor_term(ed);
    if (!tp)
        return 0;
    if (tp->exited) {
        editor_msg(ed, "The program has exited  ·  :q closes the window");
        return 1;
    }
    tp->back = 0;
    editor_set_mode(ed, MODE_TERM);
    announce(ed);
    return 1;
}

void editor_term_sync(SoapEditor *ed)
{
    const View *t = layout_view(&ed->layout);
    const void *focus = ed->mode == MODE_TREE ? (const void *)&ed->tree
                        : !t                  ? NULL
                        : t->term             ? (const void *)t->term
                                              : (const void *)t->buf;
    int changed = focus != ed->last_focus;
    ed->last_focus = focus;
    if (ed->mode == MODE_TERM && (!t || !t->term || t->term->exited)) {
        editor_set_mode(ed, MODE_NORMAL);
        if (t && t->term)
            editor_msg(ed, "The program has exited  ·  :q closes the window");
    } else if (changed && t && t->term && !t->term->exited && ed->mode == MODE_NORMAL) {
        /* passing through on the way to another window: stay in NORMAL */
        editor_msg(ed, "Terminal  ·  i or a types into it");
    }
    editor_term_copy_sync(ed);
}

void editor_term_key(SoapEditor *ed, int key)
{
    TermPane *tp = editor_term(ed);
    if (tp)
        turn_key(ed, tp, key);
    if (tp && termpane_send_key(tp, key) < 0 && tp->fd >= 0)
        editor_error(ed, "Terminal write failed: %s", strerror(errno));
}
