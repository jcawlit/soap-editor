/* ai_ui.c — the windows of AI mode. See ai_ui.h. */
#include "ai_ui.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ai.h"
#include "editor.h"
#include "editor_alert.h"
#include "syntax.h"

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
    ai->spot = new_buffer(BUF_AI_SPOTLIGHT, "*ai:spotlight*");
    ai->mission = new_buffer(BUF_AI_ROSTER, "*ai:mission*");
    if (!ai->transcript || !ai->prompt || !ai->payload || !ai->log || !ai->brief_buf || !ai->drawer ||
        !ai->diff || !ai->command || !ai->spot || !ai->mission)
        return -1;
    ai->log->syntax = ai->drawer->syntax = ai->command->syntax = NULL; /* any text: no Markdown */
    ai->spot->syntax = ai->mission->syntax = NULL; /* the Spotlight: the file's own, later */
    static const char spot[] = "What the AI reads and edits shows here.";
    static const char mission[] = "MISSION & MAP\n\nNo Brief yet: ask for a change in SCOPE mode.";
    if (buffer_insert_text(ai->spot, (Pos){ 0, 0 }, spot, sizeof spot - 1, NULL) < 0 ||
        buffer_insert_text(ai->mission, (Pos){ 0, 0 }, mission, sizeof mission - 1, NULL) < 0)
        return -1;
    ai->spot->dirty = ai->mission->dirty = 0;
    ai->diff->syntax = syntax_named("diff");
    return 0;
}

void ai_ui_drop_buffers(AiSession *ai)
{
    Buffer **all[] = { &ai->transcript, &ai->prompt, &ai->payload, &ai->log,
                       &ai->brief_buf, &ai->drawer, &ai->diff, &ai->command, &ai->under,
                       &ai->spot, &ai->mission };
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) {
        if (*all[i] && --(*all[i])->refs <= 0)
            buffer_free(*all[i]);
        *all[i] = NULL;
    }
}

/* ---- where things are ------------------------------------------------------------------- */

size_t ai_ui_pane_of(const Workspace *w, const Buffer *b)
{
    for (size_t i = 0; i < w->npanes; i++)
        if (w->panes[i].view.buf == b)
            return i;
    return SIZE_MAX;
}

size_t ai_ui_ws(const SoapEditor *ed)
{
    const AiSession *ai = ed->ai;
    for (size_t i = 0; ai && i < ed->layout.nws; i++)
        if (ai_ui_pane_of(&ed->layout.ws[i], ai->transcript) != SIZE_MAX ||
            ai_ui_pane_of(&ed->layout.ws[i], ai->prompt) != SIZE_MAX)
            return i;
    return SIZE_MAX;
}

int ai_ui_on_screen(const SoapEditor *ed)
{
    return ed->ai && ai_ui_ws(ed) == ed->layout.active;
}

int ai_ui_busy(const SoapEditor *ed) { return ed->ai && ed->ai->state != AI_IDLE; }

void ai_ui_focus_prompt(SoapEditor *ed)
{
    const Buffer *b = ed->ai->prompt;
    size_t at = ai_ui_pane_of(layout_ws(&ed->layout), b);
    if (at == SIZE_MAX || (layout_buf(&ed->layout) == b && ed->mode != MODE_TREE))
        return; /* already there: INSERT stays INSERT */
    layout_focus_pane(&ed->layout, at);
    editor_set_mode(ed, MODE_NORMAL);
}

/* ---- the workspace's mark --------------------------------------------------------------------- */

int ai_ui_mark(SoapEditor *ed, int alert)
{
    size_t at = ai_ui_ws(ed);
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
