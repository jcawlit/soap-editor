/* ai_squad_cmd.c — the Prompt's words for several agents: /land, /drop and
 * /term with #N or a name, /land all, and @all NOTE. See ai.h. */
#include <stdio.h>
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"
#include "editor_term.h"

/* The agent that arg names ("#2", "search"); -1 + message. */
static int which(SoapEditor *ed, const char *arg, size_t n)
{
    int k = ai_orch_find(ed->ai, arg, n);
    if (k < 0)
        editor_error(ed, "No agent is called %.*s: #1-#%zu or a name in the Squad", (int)n, arg,
                     ed->ai->nagents);
    return k;
}

static const char *name_of(const AiSession *p) { return p->name[0] ? p->name : "lead"; }

/* fn for agent k, with its part in place. */
static int as(SoapEditor *ed, size_t k, int (*fn)(SoapEditor *ed))
{
    ai_orch_use(ed, k);
    int rc = fn(ed);
    ai_orch_use(ed, ed->ai->focus);
    return rc;
}

static int drop_it(SoapEditor *ed) { return ai_drop(ed, 0); }

/* Each agent's edits in turn, from #1 on; the first that fails stops it. */
static int land_all(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiStrBuf landed = { 0 }; /* "#2 alpha, #3 beta"; freed below */
    int rc = 0;
    for (size_t k = 0; rc == 0 && k < ai->nagents; k++) {
        ai_orch_use(ed, k);
        int edits = ai->work.kind != AI_WT_NONE && (ai_review_refresh(ed), ai->changes.n > 0);
        ai_orch_use(ed, ai->focus);
        if (!edits)
            continue;
        char name[AI_BRIEF_NAME_MAX]; /* a copy: the parts move */
        snprintf(name, sizeof name, "%s", name_of(ai_agent_part(ai, k)));
        if ((rc = as(ed, k, ai_land)) < 0) {
            char said[sizeof ed->msg];
            snprintf(said, sizeof said, "%s", ed->msg);
            editor_error(ed, "%s%s#%zu %s: %s", ai_strbuf_str(&landed), landed.len ? "; then " : "",
                         k + 1, name, said);
        } else {
            ai_strbuf_printf(&landed, "%s#%zu %s", landed.len ? ", " : "Landed ", k + 1, name);
        }
    }
    if (rc == 0 && landed.len)
        editor_msg(ed, "%s: on disk, not staged", landed.s);
    else if (rc == 0)
        editor_msg(ed, "No agent has edits to land");
    ai_strbuf_free(&landed);
    return rc;
}

int ai_squad_land(SoapEditor *ed, const char *arg, size_t n)
{
    if (n == 3 && !memcmp(arg, "all", 3))
        return land_all(ed);
    int k = which(ed, arg, n);
    return k < 0 ? -1 : as(ed, (size_t)k, ai_land);
}

int ai_squad_drop(SoapEditor *ed, const char *arg, size_t n)
{
    int k = which(ed, arg, n);
    return k < 0 ? -1 : as(ed, (size_t)k, drop_it);
}

int ai_squad_term(SoapEditor *ed, const char *arg, size_t n)
{
    int k = n ? which(ed, arg, n) : (int)ed->ai->focus;
    if (k < 0)
        return -1;
    const AiSession *p = ai_agent_part(ed->ai, (size_t)k);
    char dir[AI_PATH_MAX]; /* a copy: opening a window may move the parts */
    snprintf(dir, sizeof dir, "%s", p->work.kind != AI_WT_NONE && p->work.root ? p->work.root
                                                                                 : ed->ai->root);
    if (ai_ui_tool_window(ed) < 0)
        return -1;
    return editor_term_open_in(ed, TERM_BELOW, dir);
}

int ai_squad_all(SoapEditor *ed, const char *note, size_t n)
{
    AiSession *ai = ed->ai;
    size_t told = 0;
    if (!n) {
        editor_error(ed, "@all NOTE: what every agent at work gets with its next request");
        return -1;
    }
    for (size_t k = 0; k < ai->nagents; k++) {
        if (!ai_steer_busy(ai_agent_part(ai, k)->state))
            continue;
        ai_orch_use(ed, k);
        told += ai_steer_queue(ed, note, n) == 0;
        ai_orch_use(ed, ai->focus);
    }
    if (!told) {
        editor_error(ed, "No agent is at work: @all goes to those that are");
        return -1;
    }
    editor_msg(ed, "To %zu agent%s: each gets it with its next request", told, told == 1 ? "" : "s");
    return 0;
}
