/* ai_roster.c — Mission & Map, the left side of the Flight Deck:
 *
 *   MISSION & MAP   [RUN 4/25]
 *   Fix the regex search
 *
 *   Write: src/ai_search.c
 *   Run:   make, make test
 *   Tok:   8.4k (87% cached)
 *
 *   Steps:
 *    [x] 1. Add POSIX regex
 *    [>] 2. Update the schema
 *
 *   Map:
 *    - src/ai_search.c:22  match_line()
 *
 *   Explored / Touched:
 *    M src/ai_search.c
 *    R src/ai_tools.c:210
 *    T make test
 *
 * With several agents, the Squad comes first, a line or two for each, and
 * the Mission below it is the focused one's:
 *
 *   SQUAD (2 at work)   16.0k
 *    1 · lead
 *   ▸2 ▶ search      8.4k  step 2/3
 *    3 ○ audit       waits for search
 *
 * Its text is made anew whenever what it shows changes; its lines are all
 * there is to say where Enter goes. See ai_ui.h. */
#include <stdio.h>
#include <string.h>

#include "actions.h"
#include "ai.h"
#include "ai_ui.h"
#include "editor.h"

#define TRAIL_MAX 12   /* entries in Explored / Touched */
#define CMD_SHOWN 60   /* characters of a command there */

/* ---- Explored / Touched -------------------------------------------------------------------- */

/* Take out the entry that starts with key, followed by ':' or its end. */
static void forget(AiStrBuf *trail, const char *key, size_t n)
{
    for (size_t i = 0; i < trail->len;) {
        const char *nl = memchr(trail->s + i, '\n', trail->len - i);
        size_t end = nl ? (size_t)(nl - trail->s) + 1 : trail->len, len = end - i - (nl != NULL);
        if (len >= n && !memcmp(trail->s + i, key, n) && (len == n || trail->s[i + n] == ':')) {
            memmove(trail->s + i, trail->s + end, trail->len - end);
            trail->len -= end - i;
            trail->s[trail->len] = '\0';
            return;
        }
        i = end;
    }
}

void ai_mission_trail(SoapEditor *ed, char kind, const char *text, size_t len, size_t line)
{
    AiSession *ai = ed->ai;
    AiStrBuf key = { 0 }, now = { 0 }; /* freed below */
    ai_strbuf_printf(&key, "%c ", kind);
    ai_strbuf_add_line(&key, text, len, kind == 'T' ? CMD_SHOWN : 200);
    forget(&ai->trail, ai_strbuf_str(&key), key.len);
    ai_strbuf_add(&now, ai_strbuf_str(&key), key.len);
    if (line)
        ai_strbuf_printf(&now, ":%zu", line);
    ai_strbuf_puts(&now, "\n");
    ai_strbuf_add(&now, ai_strbuf_str(&ai->trail), ai->trail.len);
    size_t keep = 0, n = 0;
    while (keep < now.len && n < TRAIL_MAX) { /* the newest only */
        const char *nl = memchr(now.s + keep, '\n', now.len - keep);
        keep = nl ? (size_t)(nl - now.s) + 1 : now.len;
        n++;
    }
    if (!now.oom && !key.oom) {
        ai_strbuf_clear(&ai->trail);
        ai_strbuf_add(&ai->trail, now.s, keep);
    }
    ai_strbuf_free(&key);
    ai_strbuf_free(&now);
}

/* ---- the text ---------------------------------------------------------------------------- */

/* "Write: a" and the others below it, or `none`. */
static void put_lines(AiStrBuf *out, const char *label, const AiStrBuf *list, const char *none)
{
    ai_strbuf_puts(out, label);
    if (!list->len) {
        ai_strbuf_printf(out, "%s\n", none);
        return;
    }
    for (size_t i = 0; i < list->len;) {
        const char *nl = memchr(list->s + i, '\n', list->len - i);
        size_t n = nl ? (size_t)(nl - list->s) - i : list->len - i;
        ai_strbuf_printf(out, "%s%.*s\n", i ? "       " : "", (int)n, list->s + i);
        i += n + 1;
    }
}

static void put_tokens(const AiSession *ai, AiStrBuf *out)
{
    long tok = ai_tokens(ai);
    if (tok <= 0)
        return;
    if (tok < 1000)
        ai_strbuf_printf(out, "Tok:   %ld", tok);
    else
        ai_strbuf_printf(out, "Tok:   %ld.%ldk", tok / 1000, tok % 1000 / 100);
    if (ai->cached > 0 && ai->in > 0)
        ai_strbuf_printf(out, " (%ld%% cached)", 100 * ai->cached / ai->in);
    ai_strbuf_puts(out, "\n");
}

static void put_brief(const AiBrief *b, AiStrBuf *out)
{
    put_lines(out, "Write: ", &b->write, "anywhere in the project");
    put_lines(out, "Run:   ", &b->run, "what ai.conf allows");
    if (b->nsteps)
        ai_strbuf_puts(out, "\nSteps:\n");
    for (size_t i = 0; i < b->nsteps; i++)
        ai_strbuf_printf(out, " [%c] %zu. %s\n", b->steps[i].state, i + 1,
                         ai_strbuf_str(&b->steps[i].text));
    if (b->nmap)
        ai_strbuf_puts(out, "\nMap:\n");
    for (size_t i = 0; i < b->nmap; i++) {
        const AiMapEntry *m = &b->map[i];
        ai_strbuf_printf(out, " - %s", ai_strbuf_str(&m->path));
        if (m->line)
            ai_strbuf_printf(out, ":%ld", m->line);
        ai_strbuf_printf(out, "  %s\n", ai_strbuf_str(&m->summary));
    }
}

/* ---- the Squad ------------------------------------------------------------------------- */

static void put_k(AiStrBuf *out, long tok)
{
    if (tok < 1000)
        ai_strbuf_printf(out, "%ld", tok);
    else
        ai_strbuf_printf(out, "%ld.%ldk", tok / 1000, tok % 1000 / 100);
}

/* What agent p does, after its sign. */
static void put_doing(const AiSession *p, AiStrBuf *out)
{
    size_t step = 0;
    while (step < p->brief.nsteps && p->brief.steps[step].state == AI_STEP_DONE)
        step++;
    if (p->state == AI_APPROVE) {
        ai_strbuf_puts(out, "? asks to run a command");
    } else if (p->state != AI_IDLE) {
        ai_strbuf_puts(out, "\xe2\x96\xb6 at work");
        if (p->brief.nsteps)
            ai_strbuf_printf(out, ", step %zu/%zu", step < p->brief.nsteps ? step + 1 : step,
                             p->brief.nsteps);
    } else if (p->after.len && !p->launched && !p->done) {
        ai_strbuf_puts(out, "\xe2\x97\x8b waits for ");
        ai_brief_list(&p->after, out);
    } else {
        ai_strbuf_puts(out, p->done > 0 ? "\xe2\x9c\x93 done" : p->done < 0 ? "\xe2\x9c\x97 failed or stopped"
                                                              : "\xc2\xb7 idle");
    }
}

static void squad_text(const AiSession *ai, AiStrBuf *out)
{
    size_t busy = 0;
    long tok = 0;
    for (size_t k = 0; k < ai->nagents; k++) {
        busy += ai_agent_part(ai, k)->state != AI_IDLE;
        tok += ai_agent_part(ai, k)->mission_tokens;
    }
    ai_strbuf_printf(out, "SQUAD (%zu at work)   ", busy);
    put_k(out, tok);
    ai_strbuf_puts(out, "\n");
    for (size_t k = 0; k < ai->nagents; k++) {
        const AiSession *p = ai_agent_part(ai, k);
        ai_strbuf_printf(out, "%s%zu %-10s ", k == ai->focus ? "\xe2\x96\xb8" : " ", k + 1,
                         p->name[0] ? p->name : "lead");
        if (p->launched) {
            put_k(out, p->mission_tokens);
            ai_strbuf_puts(out, "  ");
        }
        put_doing(p, out);
        ai_strbuf_puts(out, "\n");
    }
    ai_strbuf_printf(out, "1-%zu: focus  ·  Enter on one: the same\n\n#%zu %s   ", ai->nagents,
                     ai->focus + 1, ai->name[0] ? ai->name : "lead");
}

static void mission_text(const AiSession *ai, AiStrBuf *out)
{
    const AiBrief *b = &ai->brief;
    if (ai->nagents > 1)
        squad_text(ai, out);
    else
        ai_strbuf_puts(out, "MISSION & MAP   ");
    ai_strbuf_printf(out, "[%s", ai->mode == AI_SCOPE ? "SCOPE" : "RUN");
    if (ai->launched && ai->mode == AI_RUN)
        ai_strbuf_printf(out, " %ld/%ld", ai->mission_steps, b->steps_max);
    ai_strbuf_puts(out, "]\n");
    int ready = b->title.len || b->nsteps;
    if (ready)
        ai_strbuf_printf(out, "%s\n\n", b->title.len ? ai_strbuf_str(&b->title) : "(no title)");
    else
        ai_strbuf_puts(out, "No Brief yet: ask for a change in SCOPE mode.\n\n");
    if (ready || b->write.len || b->run.len)
        put_brief(b, out);
    put_tokens(ai, out);
    if (ai->trail.len) {
        ai_strbuf_puts(out, "\nExplored / Touched:\n");
        for (size_t i = 0; i < ai->trail.len;) {
            const char *nl = memchr(ai->trail.s + i, '\n', ai->trail.len - i);
            size_t n = nl ? (size_t)(nl - ai->trail.s) - i : ai->trail.len - i;
            ai_strbuf_printf(out, " %.*s\n", (int)n, ai->trail.s + i);
            i += n + 1;
        }
    }
    ai_strbuf_puts(out, "\nEnter: show it  ·  e: the Brief  ·  f: follow");
}

int ai_ui_mission(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    AiStrBuf text = { 0 }; /* freed below */
    mission_text(ai, &text);
    unsigned long long h = ai_hash(AI_HASH_START, ai_strbuf_str(&text), text.len);
    int changed = !text.oom && h != ai->mission_hash;
    if (changed) {
        ai_ui_set_text(ed, ai->mission, text.s, text.len);
        ai->mission->dirty = 0;
        ai->mission_hash = h;
    }
    ai_strbuf_free(&text);
    return changed;
}

/* ---- keys -------------------------------------------------------------------------------- */

/* "R path:12", "M path", "- path:12  summary": the file and its line. 0, or
 * -1 if the line names none. */
static int target(const Line *l, size_t *from, size_t *len, size_t *line)
{
    size_t i = 0;
    while (i < l->len && l->s[i] == ' ')
        i++;
    if (i + 2 > l->len || !strchr("RM-", l->s[i]) || l->s[i + 1] != ' ')
        return -1;
    size_t start = i + 2, end = start;
    while (end < l->len && !(l->s[end] == ' ' && end + 1 < l->len && l->s[end + 1] == ' '))
        end++;
    size_t colon = end;
    while (colon > start && l->s[colon - 1] >= '0' && l->s[colon - 1] <= '9')
        colon--;
    *line = 1;
    if (colon > start && colon < end && l->s[colon - 1] == ':') {
        *line = 0;
        for (size_t k = colon; k < end && *line < 100000000; k++)
            *line = *line * 10 + (size_t)(l->s[k] - '0');
        end = colon - 1;
    }
    *from = start;
    *len = end - start;
    return *len ? 0 : -1;
}

/* "▸2 ..." or " 2 ...": a line of the Squad; its agent, or -1. */
static int squad_row(const AiSession *ai, const Line *l)
{
    size_t i = l->len >= 3 && !memcmp(l->s, "\xe2\x96\xb8", 3) ? 3 : l->len && l->s[0] == ' ' ? 1 : 0;
    if (ai->nagents < 2 || !i || i + 1 >= l->len || l->s[i + 1] != ' ' || l->s[i] < '1' ||
        l->s[i] > '0' + (int)ai->nagents)
        return -1;
    return l->s[i] - '1';
}

static void focus_on(SoapEditor *ed, size_t k)
{
    if (ai_orch_focus(ed, k) == 0)
        editor_msg(ed, "#%zu %s in focus: the Prompt goes to it", k + 1,
                   ed->ai->name[0] ? ed->ai->name : "lead");
}

int ai_squad_key(SoapEditor *ed, int key)
{
    AiSession *ai = ed->ai;
    if (!ai || layout_buf(&ed->layout) != ai->mission || ed->mode != MODE_NORMAL || ed->count ||
        ed->npending || ed->op || ed->await || key < '1' || key > '0' + AI_AGENTS)
        return 0;
    if ((size_t)(key - '0') > ai->nagents)
        editor_msg(ed, ai->nagents == 1 ? "There is one agent: /spawn starts another"
                                        : "There are %zu agents", ai->nagents);
    else
        focus_on(ed, (size_t)(key - '1'));
    return 1;
}

int ai_mission_key(SoapEditor *ed, void (*fn)(SoapEditor *))
{
    AiSession *ai = ed->ai;
    if (fn == act_find)
        return ai_spot_follow(ed), 1;
    if (fn == act_word_end)
        return ai_show_brief(ed), 1;
    if (fn != act_follow)
        return 0;
    const Buffer *b = ai->mission;
    size_t from, len, line;
    int row = squad_row(ai, buffer_line(b, b->cur.row));
    if (row >= 0) {
        focus_on(ed, (size_t)row);
        return 1;
    }
    if (target(buffer_line(b, b->cur.row), &from, &len, &line) < 0) {
        editor_msg(ed, "Enter on a file shows it in the Spotlight");
        return 1;
    }
    if (ai_spot_show(ed, buffer_line(b, b->cur.row)->s + from, len, line) == 0)
        editor_msg(ed, "In the Spotlight  ·  f follows the AI again");
    return 1;
}
