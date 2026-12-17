/* ai_launch.c — from SCOPE to RUN: Go launches the Mission Brief, /run a
 * task at once. Either way the model starts anew: the conversation so far
 * stays in the Transcript, but the next request holds only the system text,
 * the tools and the Brief with its map (AiChat.from). Then the Brief's
 * budget counts. See ai.h. */
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"

#define TITLE_MAX 100 /* characters of a /run task that become the title */

int ai_brief_ready(const AiSession *ai)
{
    return ai->brief.title.len || ai->brief.nsteps;
}

int ai_pick_model(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    const char *name = ai->model_pick[0] ? ai->model_pick : ai_strbuf_str(&ai->brief.model);
    if (ai->model_pick[0] && ai_config_use_named(&ai->conf, name) < 0) {
        editor_error(ed, "/model %s: ai.conf has no [model.%s] any more", name, name);
        return -1;
    } else if (ai->model_pick[0]) {
        return 0;
    }
    static const AiRole roles[] = { AI_ROLE_BUILDER, AI_ROLE_REVIEWER, AI_ROLE_SCOUT };
    if (ai->agent_no && !*name) {
        ai_config_use(&ai->conf, roles[ai->role]); /* an agent of several: as its role */
    } else if (ai->mode != AI_RUN) {
        ai_config_use(&ai->conf, AI_ROLE_DEFAULT);
    } else if (!*name) {
        ai_config_use(&ai->conf, AI_ROLE_BUILDER);
    } else if (ai_config_use_named(&ai->conf, name) < 0) {
        editor_error(ed, "The Brief says model = %s, but ai.conf has no [model.%s]", name, name);
        return -1;
    }
    return 0;
}

/* ---- the budget ------------------------------------------------------------------------ */

int ai_budget_spent(SoapEditor *ed)
{
    const AiSession *ai = ed->ai;
    const AiBrief *b = &ai->brief;
    if (!ai->launched || ai->mode != AI_RUN)
        return 0;
    if (ai->mission_steps >= b->steps_max)
        editor_error(ed, "The mission's budget is spent: %ld of %ld steps. Raise it in the Brief "
                         "(budget = ...), then send", ai->mission_steps, b->steps_max);
    else if (ai->mission_tokens >= b->tokens_max)
        editor_error(ed, "The mission's budget is spent: %ld of %ld tokens. Raise it in the "
                         "Brief (budget = ...), then send", ai->mission_tokens, b->tokens_max);
    else
        return 0;
    return 1;
}

void ai_budget_count(AiSession *ai)
{
    if (!ai->launched)
        return;
    long fresh = ai->in > ai->cached ? ai->in - ai->cached : 0;
    ai->mission_tokens += fresh + ai->out;
}

/* ---- launching ----------------------------------------------------------------------------- */

typedef struct {
    AiMode mode;
    int launched;
    long steps, tokens;
    size_t from, n;
} Before;

static void undo(SoapEditor *ed, const Before *was)
{
    AiSession *ai = ed->ai;
    ai_chat_truncate(&ai->chat, was->n);
    ai->chat.from = was->from;
    ai->mode = was->mode;
    ai->launched = was->launched;
    ai->mission_steps = was->steps;
    ai->mission_tokens = was->tokens;
}

int ai_launch(SoapEditor *ed, const char *text, size_t len, AiMode mode)
{
    AiSession *ai = ed->ai;
    Before was = { ai->mode, ai->launched, ai->mission_steps, ai->mission_tokens,
                   ai->chat.from, ai->chat.n };
    unsigned long long sent = ai->brief_sent;
    ai_add_note(ed, AI_NOTE, "Launched: the model starts anew with the Brief");
    ai->mode = mode;
    ai->launched = 1;
    ai->mission_steps = ai->mission_tokens = 0;
    ai->chat.from = ai->chat.n;
    int rc = ai_chat_add(&ai->chat, AI_USER, text, len);
    if (rc == 0) { /* as it counts, also if its window waits for the user */
        AiStrBuf *pinned = &ai_chat_last(&ai->chat)->pinned;
        AiStrBuf brief = { 0 }; /* freed below */
        ai_brief_text(&ai->brief, &brief);
        if (brief.len && brief.s[brief.len - 1] == '\n')
            brief.s[--brief.len] = '\0';
        ai_context_intro(pinned);
        ai_context_put(pinned, "The Mission Brief", ai_strbuf_str(&brief), brief.len);
        ai->brief_sent = ai_hash(AI_HASH_START, ai_strbuf_str(&brief), brief.len);
        rc = pinned->oom || brief.oom ? -1 : 0;
        ai_strbuf_free(&brief);
    }
    if (rc == 0) {
        ai->chat.step++;
        ai->steps = 0;
        rc = ai_agent_step(ed);
    } else {
        editor_error(ed, "Out of memory");
    }
    if (rc < 0) {
        undo(ed, &was);
        ai->brief_sent = sent;
        ai_ui_rebuild(ed);
        return -1;
    }
    ai_context_forget(&ai->pins); /* not in this message: they go with the next one */
    ai_ui_rebuild(ed);
    ai_ui_drawer_refresh(ed);
    ai_ui_clear_prompt(ed);
    return 0;
}

int ai_go(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (ai->state != AI_IDLE) {
        editor_error(ed, "The AI is still busy (Ctrl+c stops it)");
        return -1;
    }
    if (ai_brief_sync(ed) < 0)
        return -1;
    if (!ai_brief_ready(ai)) {
        editor_error(ed, "The Brief is empty: ask for a change in SCOPE mode first, or send "
                         "/run TASK");
        return -1;
    }
    char why[200];
    if (ai_brief_overlap(&ai->brief, why, sizeof why)) {
        editor_error(ed, "%s", why);
        return -1;
    }
    if (ai->brief.nagents) /* the sections work; this one stays to talk to */
        return ai_squad_go(ed);
    static const char go[] = "Carry out the Mission Brief.";
    if (ai_launch(ed, go, sizeof go - 1, AI_RUN) < 0)
        return -1;
    editor_msg(ed, "Launched: %s  ·  Ctrl+c stops it", ai_strbuf_str(&ai->brief.title));
    return 0;
}

int ai_quick_run(SoapEditor *ed, const char *task, size_t len)
{
    AiSession *ai = ed->ai;
    while (len && (*task == ' ' || *task == '\n')) {
        task++;
        len--;
    }
    if (!len) {
        editor_error(ed, "/run needs a task: /run fix the warning in src/a.c");
        return -1;
    }
    if (ai_brief_sync(ed) < 0)
        return -1;
    if (!ai_brief_ready(ai)) { /* the task is the mission */
        ai_strbuf_clear(&ai->brief.title);
        ai_strbuf_add_line(&ai->brief.title, task, len, TITLE_MAX);
        ai_brief_changed(ed, 0);
    }
    if (ai_launch(ed, task, len, AI_RUN) < 0)
        return -1;
    editor_msg(ed, "Running: %s  ·  Ctrl+c stops it", ai_strbuf_str(&ai->brief.title));
    return 0;
}
