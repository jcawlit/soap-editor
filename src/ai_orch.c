/* ai_orch.c — several agents at once, in one session.
 *
 * Each agent has its own conversation, curl, command, worktree, Brief and
 * Transcript: the first part of AiSession. The focused one's part is in the
 * session itself, so that everything else in AI mode works on it as before;
 * the others wait in bench[]. The event loop (ai_poll.c) puts each one's part
 * in place in turn, with ai_orch_use(), and the focused one back after it.
 * The parts move as bytes: nothing may point into them.
 *
 * Agent 0 is the lead: the one the user talks to first, which has the
 * Brief's window. The others come from the Brief's [agent.NAME] sections or
 * from /spawn. See ai.h. */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"

#define PART offsetof(AiSession, root) /* the bytes of one agent's part */

const AiSession *ai_agent_part(const AiSession *ai, size_t k)
{
    return k == ai->cur ? ai : ai->bench[k];
}

void ai_orch_use(SoapEditor *ed, size_t k)
{
    AiSession *ai = ed->ai;
    if (k == ai->cur || k >= ai->nagents)
        return;
    memcpy(ai->bench[ai->cur], ai, PART);
    memcpy(ai, ai->bench[k], PART);
    ai->cur = k;
}

/* ---- a new one ------------------------------------------------------------------------- */

/* Its part, in bench[k]: everything there is still empty. */
static int make_part(AiSession *ai, AiSession *p, const AiAgentSpec *spec, size_t k)
{
    char label[AI_BRIEF_NAME_MAX + 8];
    snprintf(label, sizeof label, "#%zu %s", k + 1, spec->name);
    p->agent_no = k;
    snprintf(p->name, sizeof p->name, "%s", spec->name);
    p->role = spec->role;
    p->conf = ai->conf;
    p->mode = spec->role == AI_AGENT_BUILDER ? AI_RUN : AI_SCOPE;
    ai_brief_init(&p->brief);
    if (ai_brief_copy(spec->scope, &p->brief) < 0 || ai_ui_agent_buffers(p, label) < 0)
        return -1;
    ai_strbuf_add(&p->after, ai_strbuf_str(&spec->scope->after), spec->scope->after.len);
    ai_strbuf_add(&p->brief.name, spec->name, strlen(spec->name)); /* for what it says */
    p->brief.role = spec->role;
    p->brief.compete = spec->scope->compete;
    if (spec->model && *spec->model)
        snprintf(p->model_pick, sizeof p->model_pick, "%s", spec->model);
    return p->after.oom || p->brief.name.oom ? -1 : 0;
}

static void free_part(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    ai_transport_free(&ai->net);
    ai_run_free(&ai->run);
    ai_brief_free(&ai->brief);
    ai_chat_free(&ai->chat);
    ai_work_end(ed);
    AiStrBuf *all[] = { &ai->error, &ai->allowed, &ai->steer, &ai->spot_path, &ai->spot_intent,
                        &ai->trail, &ai->allowed_due, &ai->after };
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++)
        ai_strbuf_free(all[i]);
    ai_ui_drop_agent_buffers(ai);
}

int ai_orch_add(SoapEditor *ed, const AiAgentSpec *spec)
{
    AiSession *ai = ed->ai;
    size_t k = ai->nagents;
    if (k == AI_AGENTS) {
        editor_error(ed, "%d agents are the most: /drop #N and close one first", AI_AGENTS);
        return -1;
    }
    for (size_t i = 0; i < k; i++)
        if (!strcmp(ai_agent_part(ai, i)->name, spec->name)) {
            editor_error(ed, "There is an agent %s already", spec->name);
            return -1;
        }
    if (!ai->bench[0] && !(ai->bench[0] = calloc(1, sizeof *ai))) {
        editor_error(ed, "Out of memory");
        return -1;
    }
    AiSession *p = calloc(1, sizeof *p);
    if (!p || make_part(ai, p, spec, k) < 0) {
        if (p) {
            ai_brief_free(&p->brief);
            ai_strbuf_free(&p->after);
            ai_ui_drop_agent_buffers(p);
        }
        free(p);
        editor_error(ed, "Out of memory");
        return -1;
    }
    ai->bench[k] = p;
    ai->nagents++;
    return (int)k;
}

void ai_orch_free(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    for (size_t k = ai->nagents; k-- > 1;) {
        ai_orch_use(ed, k);
        free_part(ed);
    }
    ai_orch_use(ed, 0);
    free_part(ed);
    for (size_t k = 0; k < AI_AGENTS; k++)
        free(ai->bench[k]);
}

/* ---- focus --------------------------------------------------------------------------------- */

/* Windows that show `from` show `to`. */
static void retarget(SoapEditor *ed, Buffer *from, Buffer *to)
{
    Layout *L = &ed->layout;
    layout_sync(L);
    for (size_t w = 0; w < L->nws; w++)
        for (size_t i = 0; i < L->ws[w].npanes; i++) {
            View *v = &L->ws[w].panes[i].view;
            if (v->buf != from)
                continue;
            from->refs--; /* the session keeps one */
            to->refs++;
            *v = (View){ .buf = to, .cur = to->cur };
        }
}

int ai_orch_focus(SoapEditor *ed, size_t k)
{
    AiSession *ai = ed->ai;
    if (k >= ai->nagents) {
        editor_error(ed, "There is no agent #%zu", k + 1);
        return -1;
    }
    if (k == ai->focus)
        return 0;
    Buffer *from[] = { ai->transcript, ai->log, ai->diff, ai->command };
    ai_orch_use(ed, k);
    ai->focus = k;
    Buffer *to[] = { ai->transcript, ai->log, ai->diff, ai->command };
    for (size_t i = 0; i < sizeof from / sizeof from[0]; i++)
        retarget(ed, from[i], to[i]);
    ai_spot_again(ed);
    ai_ui_mission(ed);
    return 0;
}

int ai_orch_find(const AiSession *ai, const char *word, size_t n)
{
    if (n >= 2 && word[0] == '#' && word[1] >= '1' && word[1] <= '0' + (int)ai->nagents && n == 2)
        return word[1] - '1';
    for (size_t k = 0; k < ai->nagents; k++) {
        const char *name = ai_agent_part(ai, k)->name;
        if (strlen(name) == n && !memcmp(name, word, n))
            return (int)k;
    }
    return -1;
}

size_t ai_command_groups(const SoapEditor *ed, pid_t out[AI_AGENTS])
{
    const AiSession *ai = ed->ai;
    size_t n = 0;
    for (size_t k = 0; ai && k < ai->nagents; k++)
        if (ai_agent_part(ai, k)->run.proc.pid)
            out[n++] = ai_agent_part(ai, k)->run.proc.pid;
    return n;
}
