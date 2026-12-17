/* ai_brief_update.c — update_brief: the model changes the Brief. See
 * ai_brief.h. */
#include <stdio.h>
#include <string.h>

#include "ai_brief.h"

typedef struct {
    const AiJson *j;
    long obj;
    AiBrief *b;
    AiStrBuf *changed, *why;
} Update;

static void changed(Update *u, const char *what)
{
    ai_strbuf_printf(u->changed, "%s%s", u->changed->len ? ", " : "", what);
}

static int refuse(Update *u, const char *field, const char *msg)
{
    ai_strbuf_printf(u->why, "%s: %s", field, msg);
    return -1;
}

/* A string, or an array of strings, as "a, b". 1 = there, 0 = not, -1 = bad. */
static int text_of(Update *u, const char *field, AiStrBuf *out)
{
    long t = ai_json_get(u->j, u->obj, field);
    if (t == AI_JSON_NONE || ai_json_is(u->j, t, AI_JSON_NULL))
        return 0;
    if (ai_json_string(u->j, t, out) == 0)
        return 1;
    if (!ai_json_is(u->j, t, AI_JSON_ARRAY))
        return refuse(u, field, "a string or an array of strings");
    for (size_t i = 0;; i++) {
        long e = ai_json_at(u->j, t, i);
        if (e == AI_JSON_NONE)
            return 1;
        size_t at = out->len;
        ai_strbuf_puts(out, i ? ", " : "");
        if (ai_json_string(u->j, e, out) < 0)
            return refuse(u, field, "a string or an array of strings");
        if (memchr(out->s + at + (i ? 2 : 0), ',', out->len - at - (i ? 2 : 0)))
            return refuse(u, field, "an entry has a comma in it");
    }
}

/* title, write, run, budget: as in the text. */
static int header(Update *u, const char *field)
{
    AiStrBuf v = { 0 }; /* freed below */
    AiBriefError err;
    int rc = text_of(u, field, &v);
    if (rc == 1 && !strcmp(field, "title")) {
        if (!v.len || memchr(v.s, '\n', v.len))
            rc = refuse(u, field, "one line, not empty");
        ai_strbuf_free(&u->b->title);
        ai_strbuf_add(&u->b->title, ai_strbuf_str(&v), v.len);
    } else if (rc == 1 && ai_brief_set(u->b, field, ai_strbuf_str(&v), &err) < 0) {
        rc = refuse(u, field, err.msg);
    }
    if (rc == 1)
        changed(u, field);
    ai_strbuf_free(&v);
    return rc < 0 ? -1 : 0;
}

/* Each element of an array, as a line for ai_brief_add() after `prefix`. */
static int lines(Update *u, const char *field, const char *prefix, int append)
{
    long t = ai_json_get(u->j, u->obj, field);
    if (t == AI_JSON_NONE)
        return 0;
    if (!ai_json_is(u->j, t, AI_JSON_ARRAY))
        return refuse(u, field, "an array of strings");
    AiBrief *b = u->b;
    if (!append && *prefix == '[') {
        for (size_t i = 0; i < b->nsteps; i++)
            ai_strbuf_free(&b->steps[i].text);
        b->nsteps = 0;
    } else if (!append) {
        for (size_t i = 0; i < b->nmap; i++) {
            ai_strbuf_free(&b->map[i].path);
            ai_strbuf_free(&b->map[i].summary);
        }
        b->nmap = 0;
    }
    for (size_t i = 0;; i++) {
        long e = ai_json_at(u->j, t, i);
        if (e == AI_JSON_NONE)
            break;
        AiStrBuf line = { 0 }; /* freed below */
        AiBriefError err;
        ai_strbuf_puts(&line, prefix);
        int rc = ai_json_string(u->j, e, &line) < 0 ? refuse(u, field, "an array of strings")
                 : ai_brief_add(b, ai_strbuf_str(&line), &err) < 0 ? refuse(u, field, err.msg)
                                                                    : 0;
        ai_strbuf_free(&line);
        if (rc < 0)
            return -1;
    }
    changed(u, field);
    return 0;
}

/* Map entries that are there twice: the first stays. */
static void dedupe_map(AiBrief *b)
{
    for (size_t i = 0; i < b->nmap; i++)
        for (size_t k = i + 1; k < b->nmap;) {
            AiMapEntry *x = &b->map[i], *y = &b->map[k];
            if (x->line != y->line || strcmp(ai_strbuf_str(&x->path), ai_strbuf_str(&y->path))) {
                k++;
                continue;
            }
            ai_strbuf_free(&y->path);
            ai_strbuf_free(&y->summary);
            memmove(y, y + 1, (b->nmap - k - 1) * sizeof *y);
            b->nmap--;
        }
}

static int set_state(Update *u, const char *field, char state)
{
    long t = ai_json_get(u->j, u->obj, field);
    if (t == AI_JSON_NONE)
        return 0;
    long n = ai_json_is(u->j, t, AI_JSON_NUMBER) ? ai_json_long(u->j, t, 0) : 0;
    if (n < 1 || (size_t)n > u->b->nsteps)
        return refuse(u, field, "the number of a step, from 1");
    for (size_t i = 0; state == AI_STEP_ACTIVE && i < u->b->nsteps; i++)
        if (u->b->steps[i].state == AI_STEP_ACTIVE) /* one at a time */
            u->b->steps[i].state = AI_STEP_TODO;
    u->b->steps[n - 1].state = state;
    changed(u, field);
    return 0;
}

/* A copy, through the text: what cannot be written cannot be kept either. */
static int copy(const AiBrief *from, AiBrief *to)
{
    AiStrBuf text = { 0 }; /* freed below */
    AiBriefError err;
    ai_brief_text(from, &text);
    int rc = text.oom ? -1 : ai_brief_parse(to, text.s, text.len, &err);
    ai_strbuf_free(&text);
    return rc;
}

int ai_brief_update(AiBrief *b, const AiJson *j, long obj, int launched, AiStrBuf *changes,
                    AiStrBuf *why)
{
    static const char *const scope[] = { "title", "write", "run", "budget", "steps" };
    AiBrief next;
    Update u = { j, obj, &next, changes, why };
    for (size_t i = 0; launched && i < sizeof scope / sizeof scope[0]; i++)
        if (ai_json_get(j, obj, scope[i]) != AI_JSON_NONE) {
            ai_strbuf_printf(why, "the mission runs: only step_active, step_done, step_failed "
                                  "and map can change. %s is the user's to change", scope[i]);
            return -1;
        }
    if (copy(b, &next) < 0) {
        ai_strbuf_puts(why, "the Brief cannot be read: ask the user to correct it");
        return -1;
    }
    int rc = 0;
    for (size_t i = 0; rc == 0 && i < 4; i++)
        rc = header(&u, scope[i]);
    if (rc == 0)
        rc = lines(&u, "steps", "[ ] ", 0);
    if (rc == 0)
        rc = lines(&u, "map", "- ", launched);
    dedupe_map(&next);
    if (rc == 0)
        rc = set_state(&u, "step_done", AI_STEP_DONE);
    if (rc == 0)
        rc = set_state(&u, "step_failed", AI_STEP_FAILED);
    if (rc == 0)
        rc = set_state(&u, "step_active", AI_STEP_ACTIVE);
    if (rc == 0 && !changes->len) {
        ai_strbuf_puts(why, "nothing to change: give title, write, run, budget, steps, map or "
                            "step_active/step_done/step_failed");
        rc = -1;
    }
    if (rc == 0) {
        ai_brief_free(b);
        *b = next;
    } else {
        ai_brief_free(&next);
        ai_strbuf_clear(changes);
    }
    return rc;
}
