/* ai_squad.c — who works: /spawn adds an agent to the session. ai_orch.c
 * has the mechanics. See ai.h. */
#include <stdio.h>
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"

#define TITLE_MAX 100 /* characters of a goal that become its title */

static const char *const role_names[] = { "builder", "reviewer", "scout" };

/* Launch agent k with `task`; the focused one is in the session again after.
 * 0, or -1 + message. */
static int start(SoapEditor *ed, size_t k, const char *task, size_t len)
{
    AiSession *ai = ed->ai;
    ai_orch_use(ed, k);
    int rc = ai_launch(ed, task, len, ai->role == AI_AGENT_BUILDER ? AI_RUN : AI_SCOPE);
    ai_orch_use(ed, ai->focus);
    return rc;
}

/* Would a builder with this scope write where another one does? 1 + message. */
static int collides(SoapEditor *ed, const AiBrief *scope)
{
    const AiSession *ai = ed->ai;
    char why[300];
    for (size_t k = 1; k < ai->nagents; k++) {
        const AiSession *p = ai_agent_part(ai, k);
        if (p->role != AI_AGENT_BUILDER || p->brief.compete || scope->compete ||
            !ai_brief_meet(&p->brief, scope, why, sizeof why))
            continue;
        editor_error(ed, "%s", why);
        return 1;
    }
    return 0;
}

/* ---- /spawn ROLE [--model=NAME] [--compete] GOAL ------------------------------------------ */

typedef struct {
    AiAgentRole role;
    char model[AI_NAME_MAX];
    int compete;
    const char *goal;
    size_t len;
} Spawn;

static int next_word(const char **s, size_t *n, const char **word, size_t *wn)
{
    while (*n && strchr(" \n", **s)) {
        (*s)++;
        (*n)--;
    }
    *word = *s;
    while (*n && !strchr(" \n", **s)) {
        (*s)++;
        (*n)--;
    }
    *wn = (size_t)(*s - *word);
    return *wn > 0;
}

static int parse(SoapEditor *ed, const char *s, size_t n, Spawn *out)
{
    const char *w;
    size_t wn;
    *out = (Spawn){ .role = 3 };
    if (next_word(&s, &n, &w, &wn))
        for (int r = 0; r < 3; r++)
            if (strlen(role_names[r]) == wn && !memcmp(role_names[r], w, wn))
                out->role = (AiAgentRole)r;
    while ((int)out->role < 3 && next_word(&s, &n, &w, &wn)) {
        if (wn > 8 && !memcmp(w, "--model=", 8) && wn - 8 < sizeof out->model) {
            memcpy(out->model, w + 8, wn - 8);
            out->model[wn - 8] = '\0';
        } else if (wn == 9 && !memcmp(w, "--compete", 9)) {
            out->compete = 1;
        } else {
            out->goal = w;
            out->len = wn + n;
            break;
        }
    }
    if ((int)out->role < 3 && out->len)
        return 0;
    editor_error(ed, "/spawn builder|reviewer|scout [--model=NAME] [--compete] GOAL");
    return -1;
}

/* The lead's Brief, for another goal: its scope, without its steps. */
static int scope_of(SoapEditor *ed, const Spawn *sp, AiBrief *out)
{
    const AiSession *lead = ai_agent_part(ed->ai, 0);
    if (ai_brief_copy(&lead->brief, out) < 0) {
        editor_error(ed, "Out of memory");
        return -1;
    }
    for (size_t i = 0; i < out->nsteps; i++)
        ai_strbuf_free(&out->steps[i].text);
    out->nsteps = 0;
    ai_strbuf_clear(&out->title);
    ai_strbuf_add_line(&out->title, sp->goal, sp->len, TITLE_MAX);
    out->compete = sp->compete;
    return 0;
}

int ai_squad_spawn(SoapEditor *ed, const char *arg, size_t n)
{
    AiSession *ai = ed->ai;
    Spawn sp;
    char name[AI_BRIEF_NAME_MAX];
    if (parse(ed, arg, n, &sp) < 0)
        return -1;
    AiConfig test = ai->conf; /* only to ask */
    if (sp.model[0] && ai_config_use_named(&test, sp.model) < 0) {
        editor_error(ed, "ai.conf has no [model.%s]", sp.model);
        return -1;
    }
    snprintf(name, sizeof name, "%s%zu", role_names[sp.role], ai->nagents + 1);
    AiBrief scope;
    if (scope_of(ed, &sp, &scope) < 0)
        return -1;
    ai_strbuf_add(&scope.name, name, strlen(name)); /* for what collides() says */
    int k = -1;
    if (sp.role != AI_AGENT_BUILDER || !collides(ed, &scope))
        k = ai_orch_add(ed, &(AiAgentSpec){ name, sp.role, &scope, sp.model });
    ai_brief_free(&scope);
    if (k < 0)
        return -1;
    if (start(ed, (size_t)k, sp.goal, sp.len) < 0)
        return -1; /* it stays, as it is: the user can send it the task */
    editor_msg(ed, "#%d %s works on it  ·  %d in the Squad shows it", k + 1, name, k + 1);
    return 0;
}
