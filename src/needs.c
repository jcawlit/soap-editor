/* needs.c — :needs: one row per workspace, and going to the one you pick. The
 * marks are those of the top bar (editor_alert.c). */
#include "needs.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "actions.h"
#include "commands.h"
#include "editor.h"
#include "editor_alert.h"
#include "keymap.h"
#include "term.h"
#include "turn.h"

#define REDRAW_MS 1000
#define WORKING_MS 3000  /* it printed something this recently: it is at work */
#define NAME_COLS 20
#define PROGRAM_COLS 14

/* ---- what is in a workspace ------------------------------------------------------------- */

/* The pane whose terminal matters most: one that wants you, then an agent,
 * then any running program. -1: no terminal. */
static int main_pane(const Workspace *w)
{
    int best = -1, best_score = -1;
    for (size_t p = 0; p < w->npanes; p++) {
        const TermPane *tp = w->panes[p].view.term;
        int score = tp ? tp->alert * 4 + (tp->turn ? 2 : 0) + !termpane_at_prompt(tp) : -1;
        if (score > best_score) {
            best = (int)p;
            best_score = score;
        }
    }
    return best;
}

static const TermPane *main_term(const Workspace *w)
{
    int p = main_pane(w);
    return p < 0 ? NULL : w->panes[p].view.term;
}

/* Files to review that an agent in w changed. */
static size_t to_review(const SoapEditor *ed, const Workspace *w)
{
    for (size_t p = 0; ed->turns && p < w->npanes; p++) {
        const TermPane *tp = w->panes[p].view.term;
        if (tp && tp->turn && ed->turns->t[tp->turn - 1].changed)
            return ed->turns->t[tp->turn - 1].changed;
    }
    return 0;
}

static const char *state_of(const SoapEditor *ed, const Workspace *w, long long now)
{
    const TermPane *tp = main_term(w);
    int alert = editor_alert_of(w);
    if (w == layout_ws(&ed->layout))
        return "you are here";
    if (alert)
        return alert == ALERT_DONE ? "✓ finished" : "! waiting for you";
    if (!tp)
        return "";
    if (tp->exited)
        return "ended";
    if (termpane_at_prompt(tp))
        return "at the prompt";
    return now - tp->last_output < WORKING_MS ? "working" : "quiet";
}

/* Row r of the screen as text, without the blanks around it. Returns how many
 * letters and digits it has: a frame or a prompt sign has none. */
static int row_text(const VTerm *vt, int r, char *out, size_t cap)
{
    size_t n = 0;
    int letters = 0;
    for (int c = 0; c < vt->cols; c++) {
        const VtCell *cell = vterm_cell(vt, r, c);
        char ch[5] = "";
        memcpy(ch, cell->ch, 4);
        unsigned char first = (unsigned char)ch[0];
        size_t len = strlen(ch);
        if ((!len || first == ' ') && !n)
            continue;
        if (n + (len ? len : 1) >= cap)
            break;
        memcpy(out + n, len ? ch : " ", len ? len : 1);
        n += len ? len : 1;
        letters += isalnum(first) || (first >= 0xC3 && first != 0xE2); /* E2: lines, arrows */
    }
    while (n && out[n - 1] == ' ')
        n--;
    out[n] = '\0';
    return letters;
}

/* The last thing it said: the text above the cursor, which is in a prompt or
 * below the output. "" = nothing. */
static void last_said(const TermPane *tp, char *out, size_t cap)
{
    const VTerm *vt = &tp->vt;
    for (int r = vt->cy - 1; r >= 0; r--)
        if (row_text(vt, r, out, cap) >= 3)
            return;
    if (row_text(vt, vt->cy, out, cap) < 3)
        out[0] = '\0';
}

/* ---- the popup ----------------------------------------------------------------------------- */

/* `s` in exactly `cols` columns, a blank after it. */
static void add_column(char *out, size_t cap, const char *s, int cols)
{
    size_t n = strlen(out), len = 0;
    int used = 0;
    while (s[len] && (utf8_cont(s[len]) || used < cols))
        used += !utf8_cont(s[len++]);
    snprintf(out + n, cap - n, "%.*s%*s", (int)len, s, cols - used + 1, "");
}

static void add_workspace(const SoapEditor *ed, Popup *p, size_t i, int details, long long now)
{
    const Workspace *w = &ed->layout.ws[i];
    const TermPane *tp = main_term(w);
    int selected = i == ed->needs.sel;
    char row[512], name[96], program[64] = "", said[POPUP_WIDTH * 4];
    size_t files = to_review(ed, w);
    if (tp)
        termpane_program(tp, program, sizeof program);
    snprintf(row, sizeof row, "%s%zu   ", selected ? "  ▸ " : "    ", i + 1);
    add_column(row, sizeof row, render_ws_name(w, name, sizeof name), NAME_COLS);
    add_column(row, sizeof row, program, PROGRAM_COLS);
    size_t n = strlen(row);
    n += (size_t)snprintf(row + n, sizeof row - n, "%s", state_of(ed, w, now));
    if (files)
        snprintf(row + n, sizeof row - n, " · %zu to review", files);
    popup_add(p, selected ? POPUP_SELECTED : POPUP_TEXT, row);
    if (!details)
        return;
    said[0] = '\0';
    if (tp && w != layout_ws(&ed->layout)) /* that one you can see */
        last_said(tp, said, sizeof said);
    snprintf(row, sizeof row, "        %s", said);
    if (said[0])
        popup_add(p, POPUP_DIM, row);
}

void needs_popup(const SoapEditor *ed, Popup *p, int body_rows, long long now)
{
    const Layout *L = &ed->layout;
    size_t waiting = 0;
    for (size_t i = 0; i < L->nws; i++)
        waiting += i != L->active && editor_alert_of(&L->ws[i]) != ALERT_NONE;
    snprintf(p->title, sizeof p->title, "What needs me?");
    if (waiting)
        snprintf(p->corner, sizeof p->corner, "%zu of %zu", waiting, L->nws);
    else
        snprintf(p->corner, sizeof p->corner, "nothing right now");
    p->footer = "1-9 or Enter go there   j k choose   q close";
    for (size_t i = 0; i < L->nws; i++)
        add_workspace(ed, p, i, 2 * (int)L->nws + 5 <= body_rows, now);
}

/* ---- keys ------------------------------------------------------------------------------------ */

/* The one to look at first: it waits, has finished, has files to review. */
static size_t most_urgent(const SoapEditor *ed)
{
    const Layout *L = &ed->layout;
    size_t best = L->active;
    int best_score = 0;
    for (size_t i = 0; i < L->nws; i++) {
        int score = editor_alert_of(&L->ws[i]) * 2 + (to_review(ed, &L->ws[i]) > 0);
        if (i != L->active && score > best_score) {
            best = i;
            best_score = score;
        }
    }
    return best;
}

void act_needs(SoapEditor *ed)
{
    ed->repeat.off = 1; /* not a change for "." */
    ed->needs.sel = most_urgent(ed);
    popup_show(ed, MODE_NEEDS);
}

int cmd_needs(SoapEditor *ed, const CmdArgs *a)
{
    (void)a;
    act_needs(ed);
    return 0;
}

/* Into workspace i, to the window that wants you if there is one. */
static void go_to(SoapEditor *ed, size_t i)
{
    Layout *L = &ed->layout;
    popup_close(ed);
    if (i == L->active)
        return; /* here already: the mode stays */
    const Workspace *w = &L->ws[i];
    const TermPane *tp = main_term(w);
    size_t pane = tp && tp->alert ? (size_t)main_pane(w) : w->active;
    focus_leave(ed);
    layout_focus_at(L, i, pane);
    focus_arrive(ed);
}

void needs_key(SoapEditor *ed, int key)
{
    size_t n = ed->layout.nws;
    if (ed->needs.sel >= n) /* a workspace went away meanwhile */
        ed->needs.sel = n - 1;
    if (key >= '1' && key <= '9') {
        if ((size_t)(key - '1') < n)
            go_to(ed, (size_t)(key - '1'));
        return;
    }
    switch (key) {
    case 'j': case 'n': case KEY_DOWN:
        ed->needs.sel = (ed->needs.sel + 1) % n;
        break;
    case 'k': case 'p': case KEY_UP:
        ed->needs.sel = (ed->needs.sel + n - 1) % n;
        break;
    case KEY_ENTER:
        go_to(ed, ed->needs.sel);
        break;
    case 'q': case KEY_ESC: case CTRL_KEY('c'):
        popup_close(ed);
        break;
    default:
        if (keymap_lookup(ed, MODE_NORMAL, &key, 1) == act_needs) /* the key that opened it */
            popup_close(ed);
        break;
    }
}

/* ---- time ------------------------------------------------------------------------------------- */

int needs_tick(SoapEditor *ed, long long now)
{
    if (ed->mode != MODE_NEEDS || now - ed->needs.drawn < REDRAW_MS)
        return 0;
    ed->needs.drawn = now;
    return 1;
}

int needs_timeout(const SoapEditor *ed, long long now)
{
    if (ed->mode != MODE_NEEDS)
        return -1;
    long long left = ed->needs.drawn + REDRAW_MS - now;
    return left > 0 ? (int)left : 0;
}
