/* editor_alert.c — marks for workspaces whose terminal wants attention. See
 * editor_alert.h. Times are in ms and passed in, so tests need no waiting. */
#include "editor_alert.h"

#include <limits.h>

#include "editor.h"

#define PROMPT_MS 500    /* the shell's prompt is back: the command is done */
#define QUIET_MS 3000    /* no output for this long after... */
#define STREAK_MS 2000   /* ...this much steady output: it waits for you */

int editor_alert_of(const Workspace *w)
{
    int best = w->alert;
    for (size_t p = 0; p < w->npanes; p++) {
        const TermPane *tp = w->panes[p].view.term;
        if (tp && tp->alert > best)
            best = tp->alert;
    }
    return best;
}

static int on_screen(const SoapEditor *ed, const TermPane *tp)
{
    const Workspace *w = layout_ws(&ed->layout);
    for (size_t p = 0; w && p < w->npanes; p++)
        if (w->panes[p].view.term == tp)
            return 1;
    return 0;
}

void editor_alert_output(SoapEditor *ed, TermPane *tp, long long now)
{
    int bell = tp->vt.bell;
    tp->vt.bell = 0;
    if (now - tp->last_output > QUIET_MS)
        tp->streak = now;
    tp->last_output = now;
    if (on_screen(ed, tp))
        return;
    if (bell)
        tp->alert = ALERT_WANTS;
    if (!termpane_at_prompt(tp))
        tp->working = 1;
}

/* When this hidden terminal's silence starts to mean something; 0 = never. */
static long long verdict_at(const TermPane *tp)
{
    if (!tp->working)
        return 0;
    if (termpane_at_prompt(tp))
        return tp->last_output + PROMPT_MS;
    return tp->last_output - tp->streak >= STREAK_MS ? tp->last_output + QUIET_MS : 0;
}

/* Workspace i just left or came on screen. */
static void seen(Workspace *w)
{
    w->alert = ALERT_NONE;
    for (size_t p = 0; p < w->npanes; p++) {
        TermPane *tp = w->panes[p].view.term;
        if (!tp)
            continue;
        tp->alert = ALERT_NONE;
        tp->working = !termpane_at_prompt(tp);
        tp->streak = tp->last_output; /* what it printed before was seen */
    }
}

static int check(SoapEditor *ed, size_t ws, TermPane *tp, long long now)
{
    long long at = verdict_at(tp);
    if (!at || now < at)
        return 0;
    int done = termpane_at_prompt(tp);
    tp->working = !done;
    tp->streak = tp->last_output;
    tp->alert = done ? ALERT_DONE : ALERT_WANTS;
    char name[64];
    termpane_title(tp, name, sizeof name);
    if (!ed->msg[0] && !editor_prompting(ed))
        editor_msg(ed, "Workspace %zu: %s %s", ws + 1, name,
                   done ? "has finished" : "went quiet: it may be waiting for you");
    return 1;
}

int editor_alert_tick(SoapEditor *ed, long long now)
{
    Layout *L = &ed->layout;
    int redraw = 0;
    if (ed->alert_ws != L->active) {
        if (ed->alert_ws < L->nws)
            seen(&L->ws[ed->alert_ws]);
        ed->alert_ws = L->active;
    }
    if (L->active < L->nws && editor_alert_of(&L->ws[L->active])) {
        seen(&L->ws[L->active]);
        redraw = 1;
    }
    for (size_t w = 0; w < L->nws; w++)
        for (size_t p = 0; w != L->active && p < L->ws[w].npanes; p++)
            if (L->ws[w].panes[p].view.term)
                redraw |= check(ed, w, L->ws[w].panes[p].view.term, now);
    return redraw;
}

int editor_alert_timeout(const SoapEditor *ed, long long now)
{
    const Layout *L = &ed->layout;
    long long best = -1;
    for (size_t w = 0; w < L->nws; w++)
        for (size_t p = 0; w != L->active && p < L->ws[w].npanes; p++) {
            const TermPane *tp = L->ws[w].panes[p].view.term;
            long long at = tp ? verdict_at(tp) : 0;
            if (at && (best < 0 || at - now < best))
                best = at - now > 0 ? at - now : 0;
        }
    return best > INT_MAX ? INT_MAX : (int)best;
}
