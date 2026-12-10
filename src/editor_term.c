/* editor_term.c — terminal tabs: placement, focus and modes. See editor_term.h. */
#include "editor_term.h"

#include <errno.h>
#include <string.h>

#include "editor.h"
#include "keymap.h"

TermPane *editor_term(const TrimEditor *ed)
{
    const FileTab *t = layout_tab(&ed->layout);
    return t ? t->term : NULL;
}

size_t editor_terms(const TrimEditor *ed, TermPane **out, size_t cap)
{
    const Layout *L = &ed->layout;
    size_t n = 0;
    for (size_t w = 0; w < L->nws; w++)
        for (size_t p = 0; p < L->ws[w].npanes; p++)
            for (size_t t = 0; t < L->ws[w].panes[p].ntabs; t++) {
                TermPane *tp = L->ws[w].panes[p].tabs[t].term;
                if (tp && tp->fd >= 0 && n < cap)
                    out[n++] = tp;
            }
    return n;
}

static void announce(TrimEditor *ed)
{
    char key[32];
    if (keymap_key_for(ed, KM_TERM, "term_leave", key, sizeof key) == 0)
        editor_msg(ed, "Terminal  ·  %s returns to NORMAL (then :q closes it)", key);
}

int editor_term_open(TrimEditor *ed, int new_workspace)
{
    Layout *L = &ed->layout;
    int rc = new_workspace ? layout_tabnew(L)
             : layout_ws(L)->npanes == 1 ? layout_split_empty(L)
                                         : layout_focus_pane(L, 1);
    if (rc < 0) {
        editor_error(ed, new_workspace ? "Too many workspaces" : "Cannot split");
        return -1;
    }
    Geometry g;
    editor_geometry(ed, &g);
    int rows = g.text_rows > 0 ? g.text_rows : 24;
    int cols = g.pane_w[layout_ws(L)->active] > 0 ? g.pane_w[layout_ws(L)->active] : 80;
    TermPane *tp = termpane_spawn(NULL, ed->tree.root.path, rows, cols);
    if (!tp) {
        editor_error(ed, "Cannot start a terminal: %s", strerror(errno));
        return -1;
    }
    if (layout_add_term(L, tp) < 0) {
        termpane_free(tp);
        editor_error(ed, "Too many tabs");
        return -1;
    }
    ed->last_focus = tp;
    editor_set_mode(ed, MODE_TERM);
    announce(ed);
    return 0;
}

int editor_term_enter(TrimEditor *ed)
{
    TermPane *tp = editor_term(ed);
    if (!tp)
        return 0;
    if (tp->exited) {
        editor_msg(ed, "The program has exited  ·  :q closes the tab");
        return 1;
    }
    tp->back = 0;
    editor_set_mode(ed, MODE_TERM);
    announce(ed);
    return 1;
}

void editor_term_sync(TrimEditor *ed)
{
    const FileTab *t = layout_tab(&ed->layout);
    const void *focus = ed->mode == MODE_TREE ? (const void *)&ed->tree
                        : !t                  ? NULL
                        : t->term             ? (const void *)t->term
                                              : (const void *)t->buf;
    int changed = focus != ed->last_focus;
    ed->last_focus = focus;
    if (ed->mode == MODE_TERM && (!t || !t->term || t->term->exited)) {
        editor_set_mode(ed, MODE_NORMAL);
        if (t && t->term)
            editor_msg(ed, "The program has exited  ·  :q closes the tab");
    } else if (changed && t && t->term && !t->term->exited && ed->mode == MODE_NORMAL) {
        editor_term_enter(ed);
    }
}

int editor_term_scroll(TrimEditor *ed, long lines)
{
    TermPane *tp = editor_term(ed);
    if (!tp)
        return 0;
    long back = tp->back + lines;
    if (back < 0 || lines == TERM_SCROLL_LIVE)
        back = 0;
    if (back > tp->vt.sb_count || lines == TERM_SCROLL_TOP)
        back = tp->vt.sb_count;
    tp->back = (int)back;
    return 1;
}

void editor_term_key(TrimEditor *ed, int key)
{
    TermPane *tp = editor_term(ed);
    if (tp && termpane_send_key(tp, key) < 0 && tp->fd >= 0)
        editor_error(ed, "Terminal write failed: %s", strerror(errno));
}
