/* ai_approve.c — "may the AI run this?": MODE_AI_APPROVE and its fixed keys.
 * See ai_run.h.
 *
 * The question waits until the user can see it: the AI workspace is on
 * screen, in NORMAL, with no key half typed. Otherwise a `y` that was meant
 * for something else would answer it. */
#include <stdio.h>
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"
#include "editor_alert.h"
#include "editor_refresh.h" /* now_ms() */
#include "term.h"

/* ---- asking --------------------------------------------------------------------------- */

static int at_rest(const SoapEditor *ed)
{
    return ed->mode == MODE_NORMAL && !ed->npending && !ed->op && !ed->await && !ed->count;
}

/* Say once that a command waits. */
static int tell(SoapEditor *ed, const char *text)
{
    if (ed->ai->run.told || ed->msg[0] || editor_prompting(ed))
        return 0;
    ed->ai->run.told = 1;
    editor_msg(ed, "%s", text);
    return 1;
}

int ai_approve_tick(SoapEditor *ed, long long now)
{
    AiRun *run = &ed->ai->run;
    if (ed->mode == MODE_AI_APPROVE)
        return 0;
    if (!ai_ui_on_screen(ed)) {
        int marked = ai_ui_mark(ed, ALERT_WANTS);
        return tell(ed, "The AI asks to run a command  ·  :ai goes there") || marked;
    }
    if (!at_rest(ed))
        return tell(ed, "The AI asks to run a command  ·  answer in NORMAL");
    editor_set_mode(ed, MODE_AI_APPROVE);
    ed->msg[0] = '\0';
    run->since = now;
    return 1;
}

void ai_approve_close(SoapEditor *ed)
{
    if (ed->mode != MODE_AI_APPROVE)
        return;
    editor_set_mode(ed, MODE_NORMAL);
    if (layout_buf(&ed->layout) != ed->ai->command)
        return;
    editor_close_view(ed, 1); /* the session keeps the Buffer */
    ai_ui_focus_prompt(ed);
}

/* ---- the bar ------------------------------------------------------------------------------ */

int ai_approve_fits(const SoapEditor *ed)
{
    int label = (int)strlen(AI_APPROVE_LABEL);
    const AiRun *run = &ed->ai->run;
    return !strpbrk(ai_strbuf_str(&run->shown), "\n\t") && /* the bar would join the lines */
           label + 1 + utf8_columns(ai_strbuf_str(&run->shown)) <= ed->screen_cols;
}

void ai_approve_keys(const SoapEditor *ed, char *out, size_t cap)
{
    const AiRun *run = &ed->ai->run;
    if (!ai_approve_fits(ed) && !run->seen) {
        snprintf(out, cap, "%s", layout_buf(&ed->layout) == ed->ai->command
                                     ? "[j] read on to the end  [n] deny"
                                     : "[v] see all of it first  [n] deny");
        return;
    }
    int n = snprintf(out, cap, "[y] run once  %s[n] deny%s", run->scopable ? "[s] add to mission scope  " : "",
                     ai_approve_fits(ed) ? "" : "  [v] view full");
    if (run->nunseen && n > 0 && (size_t)n < cap)
        snprintf(out + n, cap - (size_t)n, "  ·  not on disk: %s", ai_strbuf_str(&run->unseen));
    else if (run->asks && n > 0 && (size_t)n < cap)
        snprintf(out + n, cap - (size_t)n, "  ·  %s", run->asks);
}

/* ---- a command that is too long for it ------------------------------------------------------- */

/* One line of the command, broken to fit into the window; what goes on is
 * marked with "|". */
static void put_line(AiStrBuf *out, size_t i, const char *s, size_t len, size_t width)
{
    ai_strbuf_printf(out, "\n%3zu  ", i);
    size_t n = 0;
    for (size_t at = 0; at < len; n++) {
        unsigned long cp;
        size_t one = ai_utf8_decode(s + at, len - at, &cp);
        if (n && n % width == 0)
            ai_strbuf_puts(out, "\n  |  ");
        ai_strbuf_add(out, s + at, one ? one : 1);
        at += one ? one : 1;
    }
}

static int text_rows(const SoapEditor *ed)
{
    Geometry g;
    editor_geometry(ed, &g);
    return g.text_rows > 1 ? g.text_rows : 1;
}

/* Move down; at the last line all of it was on the screen. */
static void read_on(SoapEditor *ed, long rows)
{
    Buffer *b = ed->ai->command;
    long row = (long)b->cur.row + rows, last = (long)b->nlines - 1;
    b->cur = (Pos){ (size_t)(row < 0 ? 0 : row > last ? last : row), 0 };
    if (b->cur.row == (size_t)last || last < text_rows(ed))
        ed->ai->run.seen = 1;
}

static void show_all(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiStrBuf text = { 0 }; /* freed below */
    Geometry g;
    if (ai_ui_show(ed, ai->command) < 0) {
        editor_set_mode(ed, MODE_AI_APPROVE);
        return; /* without a window it can only be denied */
    }
    editor_geometry(ed, &g);
    int room = g.pane_w[layout_ws(&ed->layout)->active] - 12; /* numbers, "  1  " */
    size_t width = room > 16 ? (size_t)room / 2 : 8; /* half: some characters are wide */
    ai_strbuf_printf(&text, "The AI wants /bin/sh to run this (%s):\n", ai->run.asks);
    const char *s = ai->run.cmd;
    for (size_t i = 1;; i++) {
        size_t n = strcspn(s, "\n");
        put_line(&text, i, s, n, width);
        if (!s[n])
            break;
        s += n + 1;
    }
    int ok = !text.oom;
    ai_ui_set_text(ed, ai->command, ai_strbuf_str(&text), text.len);
    ai_strbuf_free(&text);
    ai->command->cur = (Pos){ 0, 0 };
    editor_set_mode(ed, MODE_AI_APPROVE);
    if (ok)
        read_on(ed, 0);
}

/* ---- keys ---------------------------------------------------------------------------------------- */

static void answer(SoapEditor *ed, int key)
{
    AiRun *run = &ed->ai->run;
    int yes = key == 'y' || key == 's';
    if (key == 's' && !run->scopable)
        return;
    if (yes && !ai_approve_fits(ed) && !run->seen)
        return; /* nobody can agree to what they did not see */
    ai_approve_close(ed);
    if (key == 's' && ai_run_scope(ed) < 0)
        editor_error(ed, "Could not add it to the run scope: it runs once");
    if (yes) {
        editor_msg(ed, "Running  ·  Ctrl+c stops it");
        ai_run_start(ed);
    } else {
        editor_msg(ed, "Denied: the AI is told");
        ai_run_refuse(ed);
    }
}

void ai_approve_key(SoapEditor *ed, int key)
{
    AiRun *run = &ed->ai->run;
    int reading = layout_buf(&ed->layout) == ed->ai->command;
    long long now = now_ms();
    if (key == CTRL_KEY('c')) {
        ai_interrupt(ed);
        return;
    }
    if (now - run->since < AI_APPROVE_PAUSE_MS) {
        run->since = now; /* still typing something else: wait for a pause */
        return;
    }
    switch (key) {
    case 'y': case 's': case 'n':
        answer(ed, key);
        break;
    case KEY_ESC:
        answer(ed, 'n');
        break;
    case 'v':
        if (!reading)
            show_all(ed);
        break;
    case 'j': case KEY_DOWN:
        if (reading)
            read_on(ed, 1);
        break;
    case 'k': case KEY_UP:
        if (reading)
            read_on(ed, -1);
        break;
    default:
        break;
    }
}
