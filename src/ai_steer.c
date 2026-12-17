/* ai_steer.c — what the user says while the AI works. A send while it
 * streams, runs a command or uses tools is queued, shown in the Transcript,
 * and goes with the next request as a message of the user's. If the turn
 * ends first, the queue starts the next one; if it is stopped or fails, the
 * text goes back to the Prompt. See ai.h. */
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"

#define SHOWN 120 /* characters of a steer in the Transcript's note */

int ai_steer_busy(AiState s)
{
    return s == AI_STREAMING || s == AI_TOOLS || s == AI_RUNNING;
}

int ai_steer_queue(SoapEditor *ed, const char *text, size_t len)
{
    AiSession *ai = ed->ai;
    AiStrBuf note = { 0 }; /* freed below */
    size_t was = ai->steer.len;
    if (was)
        ai_strbuf_puts(&ai->steer, "\n\n");
    ai_strbuf_add(&ai->steer, text, len);
    ai_strbuf_puts(&note, "↳ queued steer: ");
    ai_strbuf_add_line(&note, text, len, SHOWN);
    if (ai->steer.oom || note.oom) {
        ai->steer.oom = 0;
        ai->steer.len = was;
        if (ai->steer.s)
            ai->steer.s[was] = '\0';
        ai_strbuf_free(&note);
        editor_error(ed, "Out of memory");
        return -1;
    }
    ai_add_note(ed, AI_NOTE, ai_strbuf_str(&note));
    ai_strbuf_free(&note);
    ai_ui_clear_prompt(ed);
    editor_msg(ed, "Queued: it goes with the next request  ·  Ctrl+c stops the AI");
    return 0;
}

int ai_steer_take(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (!ai->steer.len)
        return 0;
    if (ai_add_message(ed, ai->steer.s, ai->steer.len) < 0)
        return -1;
    ai_strbuf_clear(&ai->steer);
    ai_ui_add_block(ed);
    return 0;
}

void ai_steer_return(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (!ai->steer.len)
        return;
    if (ai_ui_add_to_prompt(ed, ai->steer.s, ai->steer.len) == 0) {
        ai_strbuf_clear(&ai->steer);
        ai_add_note(ed, AI_NOTE, "The queued steer is back in the Prompt");
    }
}
