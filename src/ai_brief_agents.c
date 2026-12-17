/* ai_brief_agents.c — a Brief for several agents:
 *
 *   [agent.search]
 *   role   = builder
 *   write  = src/ai_search.c, tests/test_ai_tools.c
 *   steps  = Add POSIX regex, Add tests
 *
 *   [agent.audit]
 *   role   = reviewer
 *   after  = search
 *
 * Each section is an AiBrief of its own. What it does not say itself it
 * has from the Brief: title, model, base, write, run, budget. Builders
 * that do not compete may not share a place to write. See ai_brief.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai_brief.h"
#include "ai_ignore.h"
#include "ai_policy.h"

static int fail(AiBriefError *err, int line, const char *msg)
{
    err->line = line;
    snprintf(err->msg, sizeof err->msg, "%s", msg);
    return -1;
}

static int name_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
           c == '_';
}

const AiBrief *ai_brief_agent(const AiBrief *b, const char *name, size_t n)
{
    for (size_t i = 0; i < b->nagents; i++)
        if (b->agents[i].name.len == n && !memcmp(b->agents[i].name.s, name, n))
            return &b->agents[i];
    return NULL;
}

int ai_brief_agent_begin(AiBrief *b, const char *s, const char *end, int line, AiBriefError *err)
{
    const char *name = s + 7, *close = memchr(name, ']', (size_t)(end - name));
    size_t n = close ? (size_t)(close - name) : 0;
    if (!close || close + 1 != end)
        return fail(err, line, "a section is [agent.NAME]");
    for (size_t i = 0; i < n; i++)
        if (!name_char(name[i]))
            n = 0;
    if (!n || n >= AI_BRIEF_NAME_MAX)
        return fail(err, line, "an agent's name has letters, digits, - and _ (at most 23)");
    if (ai_brief_agent(b, name, n))
        return fail(err, line, "there is an agent of that name already");
    if (b->nagents == AI_BRIEF_AGENTS)
        return fail(err, line, "5 [agent.NAME] sections are the most");
    if (!b->agents && !(b->agents = calloc(AI_BRIEF_AGENTS, sizeof *b->agents)))
        return fail(err, line, "out of memory");
    AiBrief *a = &b->agents[b->nagents++];
    ai_brief_init(a);
    ai_strbuf_add(&a->name, name, n);
    return a->name.oom ? fail(err, line, "out of memory") : 0;
}

/* "Add regex, [x] Add tests": the steps, each perhaps with its state. */
static int put_steps(AiBrief *a, const char *v, const char *end, int line, AiBriefError *err)
{
    while (v < end) {
        const char *comma = memchr(v, ',', (size_t)(end - v)), *stop = comma ? comma : end;
        while (v < stop && *v == ' ')
            v++;
        char state = AI_STEP_TODO;
        if (stop - v >= 3 && v[0] == '[' && v[2] == ']' && strchr(" >x!", v[1])) {
            state = v[1];
            for (v += 3; v < stop && *v == ' '; v++)
                ;
        }
        const char *to = stop;
        while (to > v && to[-1] == ' ')
            to--;
        if (to > v && a->nsteps == AI_BRIEF_STEPS_MAX)
            return fail(err, line, "too many steps");
        if (to > v) {
            AiStep *st = &a->steps[a->nsteps++];
            st->state = state;
            ai_strbuf_add(&st->text, v, (size_t)(to - v));
        }
        v = comma ? comma + 1 : end;
    }
    return 0;
}

static int is(const char *s, size_t n, const char *word)
{
    return strlen(word) == n && !memcmp(s, word, n);
}

int ai_brief_agent_key(AiBrief *a, const char *key, size_t k, const char *v, const char *end,
                       int line, AiBriefError *err)
{
    size_t n = (size_t)(end - v);
    if (is(key, k, "role")) {
        if (is(v, n, "builder"))
            a->role = AI_AGENT_BUILDER;
        else if (is(v, n, "reviewer"))
            a->role = AI_AGENT_REVIEWER;
        else if (is(v, n, "scout"))
            a->role = AI_AGENT_SCOUT;
        else
            return fail(err, line, "role is builder, reviewer or scout");
    } else if (is(key, k, "mode")) {
        if (!is(v, n, "compete") && !is(v, n, "split"))
            return fail(err, line, "mode is split or compete");
        a->compete = is(v, n, "compete");
    } else if (is(key, k, "after")) {
        ai_strbuf_clear(&a->after);
        for (const char *s = v; s < end;) {
            const char *comma = memchr(s, ',', (size_t)(end - s)), *stop = comma ? comma : end;
            while (s < stop && *s == ' ')
                s++;
            const char *to = stop;
            while (to > s && to[-1] == ' ')
                to--;
            if (to > s) {
                ai_strbuf_add(&a->after, s, (size_t)(to - s));
                ai_strbuf_puts(&a->after, "\n");
            }
            s = comma ? comma + 1 : end;
        }
    } else {
        a->nsteps = 0; /* steps: the list, anew */
        return put_steps(a, v, end, line, err);
    }
    return 0;
}

/* ---- once all is read ----------------------------------------------------------------- */

static void inherit(AiBrief *a, const AiBrief *b)
{
    const AiStrBuf *from[] = { &b->title, &b->model, &b->base };
    AiStrBuf *to[] = { &a->title, &a->model, &a->base };
    for (size_t i = 0; i < 3; i++)
        if (!to[i]->len)
            ai_strbuf_add(to[i], ai_strbuf_str(from[i]), from[i]->len);
    if (!(a->set & AI_SET_WRITE))
        ai_strbuf_add(&a->write, ai_strbuf_str(&b->write), b->write.len);
    if (!(a->set & AI_SET_RUN))
        ai_strbuf_add(&a->run, ai_strbuf_str(&b->run), b->run.len);
    if (!(a->set & AI_SET_BUDGET)) {
        a->steps_max = b->steps_max;
        a->tokens_max = b->tokens_max;
    }
}

/* Does `name` wait, through others, for itself? */
static int waits_for(const AiBrief *b, const AiBrief *a, const AiStrBuf *name, int depth)
{
    for (size_t i = 0; depth < AI_BRIEF_AGENTS && i < a->after.len;) {
        const char *nl = memchr(a->after.s + i, '\n', a->after.len - i);
        size_t n = (size_t)(nl - a->after.s) - i;
        const AiBrief *dep = ai_brief_agent(b, a->after.s + i, n);
        if (dep && (dep->name.len == name->len && !memcmp(dep->name.s, name->s, n)))
            return 1;
        if (dep && waits_for(b, dep, name, depth + 1))
            return 1;
        i += n + 1;
    }
    return 0;
}

int ai_brief_agents_end(AiBrief *b, AiBriefError *err)
{
    for (size_t i = 0; i < b->nagents; i++) {
        AiBrief *a = &b->agents[i];
        inherit(a, b);
        int oom = a->title.oom || a->model.oom || a->base.oom || a->write.oom || a->run.oom ||
                  a->after.oom;
        for (size_t s = 0; s < a->nsteps; s++)
            oom |= a->steps[s].text.oom;
        if (oom)
            return fail(err, 0, "out of memory");
        for (size_t k = 0; k < a->after.len;) {
            const char *nl = memchr(a->after.s + k, '\n', a->after.len - k);
            size_t n = (size_t)(nl - a->after.s) - k;
            if (!ai_brief_agent(b, a->after.s + k, n)) {
                snprintf(err->msg, sizeof err->msg, "[agent.%s] waits for %.*s: there is no such agent",
                         a->name.s, (int)n, a->after.s + k);
                return -1;
            }
            k += n + 1;
        }
        if (waits_for(b, a, &a->name, 0)) {
            snprintf(err->msg, sizeof err->msg, "[agent.%s] waits for itself (after = ...)",
                     a->name.s);
            return -1;
        }
    }
    return 0;
}

/* ---- the text ------------------------------------------------------------------------- */

void ai_brief_agents_text(const AiBrief *b, AiStrBuf *out)
{
    static const char *const roles[] = { "builder", "reviewer", "scout" };
    for (size_t i = 0; i < b->nagents; i++) {
        const AiBrief *a = &b->agents[i];
        ai_strbuf_printf(out, "\n[agent.%s]\nrole   = %s\n", a->name.s, roles[a->role]);
        if (a->model.len && strcmp(a->model.s, ai_strbuf_str(&b->model)))
            ai_strbuf_printf(out, "model  = %s\n", a->model.s);
        if (a->set & AI_SET_WRITE) {
            ai_strbuf_puts(out, "write  = ");
            ai_brief_list(&a->write, out);
            ai_strbuf_puts(out, "\n");
        }
        if (a->set & AI_SET_RUN) {
            ai_strbuf_puts(out, "run    = ");
            ai_brief_list(&a->run, out);
            ai_strbuf_puts(out, "\n");
        }
        if (a->set & AI_SET_BUDGET)
            ai_strbuf_printf(out, "budget = %ld steps, %ld tok\n", a->steps_max, a->tokens_max);
        if (a->compete)
            ai_strbuf_puts(out, "mode   = compete\n");
        if (a->after.len) {
            ai_strbuf_puts(out, "after  = ");
            ai_brief_list(&a->after, out);
            ai_strbuf_puts(out, "\n");
        }
        for (size_t s = 0; s < a->nsteps; s++)
            ai_strbuf_printf(out, "%s[%c] %s", s ? ", " : "steps  = ", a->steps[s].state,
                             a->steps[s].text.s);
        if (a->nsteps)
            ai_strbuf_puts(out, "\n");
    }
}

/* ---- where builders write ------------------------------------------------------------- */

static size_t literal(const char *glob)
{
    return strcspn(glob, "*?[");
}

/* Can a path match both? A literal one is asked of the other pattern; two
 * patterns share a place if one's fixed start begins the other's. */
static int globs_meet(const char *a, const char *b)
{
    size_t la = literal(a), lb = literal(b);
    if (!a[la] && !b[lb]) /* a folder holds the other, or the same */
        return ai_glob_path(a, b) || ai_glob_path(b, a);
    if (!a[la])
        return ai_glob_path(b, a);
    if (!b[lb])
        return ai_glob_path(a, b);
    size_t n = la < lb ? la : lb;
    return !strncmp(a, b, n);
}

int ai_brief_meet(const AiBrief *x, const AiBrief *y, char *why, size_t cap)
{
    if (!x->write.len || !y->write.len) {
        snprintf(why, cap, "[agent.%s] and [agent.%s] may both write anywhere: give each a write list",
                 ai_strbuf_str(&x->name), ai_strbuf_str(&y->name));
        return 1;
    }
    for (size_t i = 0; i < x->write.len;) {
        size_t n = (size_t)((char *)memchr(x->write.s + i, '\n', x->write.len - i) - x->write.s) - i;
        for (size_t k = 0; k < y->write.len;) {
            size_t m = (size_t)((char *)memchr(y->write.s + k, '\n', y->write.len - k) - y->write.s) - k;
            char a[AI_PATH_MAX], b[AI_PATH_MAX];
            snprintf(a, sizeof a, "%.*s", (int)n, x->write.s + i);
            snprintf(b, sizeof b, "%.*s", (int)m, y->write.s + k);
            if (globs_meet(a, b)) {
                snprintf(why, cap, "[agent.%s] (%s) and [agent.%s] (%s) may write the same files: "
                                   "narrow write, or say mode = compete", ai_strbuf_str(&x->name), a,
                         ai_strbuf_str(&y->name), b);
                return 1;
            }
            k += m + 1;
        }
        i += n + 1;
    }
    return 0;
}

int ai_brief_overlap(const AiBrief *b, char *why, size_t cap)
{
    for (size_t i = 0; i < b->nagents; i++)
        for (size_t k = i + 1; k < b->nagents; k++) {
            const AiBrief *x = &b->agents[i], *y = &b->agents[k];
            int both = x->role == AI_AGENT_BUILDER && y->role == AI_AGENT_BUILDER;
            if (both && !x->compete && !y->compete && ai_brief_meet(x, y, why, cap))
                return 1;
        }
    return 0;
}

int ai_brief_copy(const AiBrief *from, AiBrief *to)
{
    AiStrBuf text = { 0 }; /* freed below */
    AiBriefError err;
    AiBrief only = *from; /* shallow: only to write it without the sections */
    only.nagents = 0;
    ai_brief_text(&only, &text);
    int rc = text.oom ? -1 : ai_brief_parse(to, text.s, text.len, &err);
    ai_strbuf_free(&text);
    return rc;
}
