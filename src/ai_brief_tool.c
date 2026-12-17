/* ai_brief_tool.c — update_brief, as a tool: the Brief changes, and the
 * model is told how far the mission is. See ai_tools.h. */
#include "ai_brief.h"
#include "ai_tools.h"

void ai_brief_tool(const AiToolEnv *env, const AiJson *args, AiToolResult *r)
{
    AiStrBuf changed = { 0 }, why = { 0 }; /* both freed below */
    AiBrief *b = env->mission;
    if (!b) {
        r->failed = 1;
        ai_strbuf_puts(&r->brief, "there is no Mission Brief here");
    } else if (ai_brief_update(b, args, 0, env->stage, &changed, &why) < 0) {
        r->failed = 1;
        ai_strbuf_puts(&r->brief, why.len ? why.s : "out of memory");
    } else {
        size_t done = 0;
        for (size_t i = 0; i < b->nsteps; i++)
            done += b->steps[i].state == AI_STEP_DONE;
        ai_strbuf_printf(&r->text, "The Brief has changed (%s). %zu of %zu steps are done.",
                         changed.s, done, b->nsteps);
        if (!env->stage)
            ai_strbuf_puts(&r->text, " Once it is complete, end your turn with a line or two "
                                     "about it: the user reads the Brief, may edit it, and "
                                     "launches the mission.");
        ai_strbuf_puts(&r->title, changed.s);
        ai_strbuf_printf(&r->brief, "%zu/%zu steps", done, b->nsteps);
        r->briefed = 1;
    }
    ai_strbuf_free(&changed);
    ai_strbuf_free(&why);
}
