/* ai_brief.c — the Mission Brief as text, and the questions about its scope.
 * See ai_brief.h. */
#include "ai_brief.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "ai_ignore.h"
#include "ai_policy.h"

typedef enum { HEAD, STEPS, MAP } Section;

void ai_brief_init(AiBrief *b)
{
    memset(b, 0, sizeof *b);
    b->steps_max = AI_BRIEF_STEPS;
    b->tokens_max = AI_BRIEF_TOKENS;
}

void ai_brief_free(AiBrief *b)
{
    AiStrBuf *all[] = { &b->title, &b->model, &b->base, &b->write, &b->run };
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++)
        ai_strbuf_free(all[i]);
    for (size_t i = 0; i < b->nsteps; i++)
        ai_strbuf_free(&b->steps[i].text);
    for (size_t i = 0; i < b->nmap; i++) {
        ai_strbuf_free(&b->map[i].path);
        ai_strbuf_free(&b->map[i].summary);
    }
    ai_brief_init(b);
}

/* ---- small pieces ------------------------------------------------------------------- */

static const char *skip_blanks(const char *s, const char *end)
{
    while (s < end && (*s == ' ' || *s == '\t'))
        s++;
    return s;
}

static const char *trim_end(const char *s, const char *end)
{
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r'))
        end--;
    return end;
}

static int fail(AiBriefError *err, int line, const char *msg)
{
    err->line = line;
    snprintf(err->msg, sizeof err->msg, "%s", msg);
    return -1;
}

/* "a, b ,c" into lines: "a\nb\nc\n". Empty entries are left out. */
static int put_list(AiStrBuf *list, const char *s, const char *end, int paths, const char **why)
{
    size_t n = 0;
    ai_strbuf_clear(list);
    while (s < end) {
        const char *comma = memchr(s, ',', (size_t)(end - s)), *stop = comma ? comma : end;
        const char *from = skip_blanks(s, stop), *to = trim_end(from, stop);
        if (to > from && paths && (*why = ai_policy_spelling(from, (size_t)(to - from))))
            return -1;
        if (to > from && ++n > AI_BRIEF_LIST_MAX) {
            *why = "the list is too long";
            return -1;
        }
        if (to > from) {
            ai_strbuf_add(list, from, (size_t)(to - from));
            ai_strbuf_add(list, "\n", 1);
        }
        s = comma ? comma + 1 : end;
    }
    return 0;
}

/* "20 steps, 60k tok" */
static int put_budget(AiBrief *b, const char *s, const char *end)
{
    while (s < end) {
        s = skip_blanks(s, end);
        char *after;
        long n = strtol(s, &after, 10);
        if (after == s || n <= 0 || n > 100000000)
            return -1;
        s = after;
        if (s < end && (*s == 'k' || *s == 'K')) {
            n *= 1000;
            s++;
        }
        s = skip_blanks(s, end);
        size_t word = strcspn(s, ", \t");
        if (word > (size_t)(end - s))
            word = (size_t)(end - s);
        if ((word == 5 && !strncasecmp(s, "steps", 5)) || (word == 4 && !strncasecmp(s, "step", 4)))
            b->steps_max = n > 1000 ? 1000 : n;
        else if ((word == 3 && !strncasecmp(s, "tok", 3)) || (word == 6 && !strncasecmp(s, "tokens", 6)))
            b->tokens_max = n < 1000 ? 1000 : n;
        else
            return -1;
        s = skip_blanks(s + word, end);
        if (s < end && *s++ != ',')
            return -1;
    }
    return 0;
}

/* ---- reading -------------------------------------------------------------------------- */

static int header(AiBrief *b, const char *s, const char *end, int line, AiBriefError *err)
{
    const char *eq = memchr(s, '=', (size_t)(end - s));
    if (!eq)
        return fail(err, line, "expected key = value, ## Steps or ## Codebase Map");
    const char *key_end = trim_end(s, eq), *v = skip_blanks(eq + 1, end);
    for (const char *h = v; h < end; h++) /* a comment: blank, then # */
        if (*h == '#' && (h == v || h[-1] == ' ' || h[-1] == '\t')) {
            end = h;
            break;
        }
    end = trim_end(v, end);
    size_t k = (size_t)(key_end - s);
    const char *why = NULL;
#define KEY(name) (k == sizeof name - 1 && !strncmp(s, name, k))
    if (KEY("write") || KEY("run")) {
        if (put_list(KEY("write") ? &b->write : &b->run, v, end, KEY("write"), &why) < 0)
            return fail(err, line, why);
    } else if (KEY("model") || KEY("base")) {
        AiStrBuf *to = KEY("model") ? &b->model : &b->base;
        ai_strbuf_clear(to);
        ai_strbuf_add(to, v, (size_t)(end - v));
        if (KEY("base") && to->len && strcmp(to->s, "HEAD") && strcmp(to->s, "auto"))
            return fail(err, line, "base is HEAD or auto");
    } else if (KEY("budget")) {
        if (put_budget(b, v, end) < 0)
            return fail(err, line, "budget is like: 20 steps, 60k tok");
    } else if (KEY("role") || KEY("after") || KEY("mode") || KEY("steps")) {
        return fail(err, line, "this key is for several agents, which come later");
    } else {
        return fail(err, line, "unknown key: model, base, write, run or budget");
    }
#undef KEY
    return 0;
}

static int step(AiBrief *b, const char *s, const char *end, int line, AiBriefError *err)
{
    if (end - s < 3 || s[0] != '[' || s[2] != ']' || !strchr(" >x!", s[1]))
        return fail(err, line, "a step starts with [ ], [>], [x] or [!]");
    if (b->nsteps == AI_BRIEF_STEPS_MAX)
        return fail(err, line, "too many steps");
    const char *t = skip_blanks(s + 3, end), *num = t;
    while (t < end && *t >= '0' && *t <= '9')
        t++;
    if (t > num && t < end && (*t == '.' || *t == ')'))
        t = skip_blanks(t + 1, end);
    else
        t = num;
    if (t == end)
        return fail(err, line, "the step says nothing");
    AiStep *st = &b->steps[b->nsteps++];
    st->state = s[1];
    ai_strbuf_add(&st->text, t, (size_t)(end - t));
    return 0;
}

static int map_entry(AiBrief *b, const char *s, const char *end, int line, AiBriefError *err)
{
    if (*s != '-')
        return fail(err, line, "a map entry is like: - src/a.c:12  what is there");
    s = skip_blanks(s + 1, end);
    const char *p_end = s;
    while (p_end < end && *p_end != ' ' && *p_end != '\t')
        p_end++;
    const char *colon = p_end, *summary = skip_blanks(p_end, end);
    long n = 0;
    while (colon > s && colon[-1] >= '0' && colon[-1] <= '9')
        colon--;
    if (colon > s && colon < p_end && colon[-1] == ':') {
        n = strtol(colon, NULL, 10);
        p_end = colon - 1;
    }
    if (p_end == s || ai_policy_spelling(s, (size_t)(p_end - s)))
        return fail(err, line, "a map entry needs a path in the project");
    if (b->nmap == AI_BRIEF_MAP_MAX)
        return fail(err, line, "too many map entries");
    AiMapEntry *m = &b->map[b->nmap++];
    ai_strbuf_add(&m->path, s, (size_t)(p_end - s));
    m->line = n;
    ai_strbuf_add(&m->summary, summary, (size_t)(end - summary));
    return 0;
}

static int section(const char *s, const char *end, Section *to)
{
    s = skip_blanks(s + 2, end);
    size_t n = (size_t)(end - s);
    if (n == 5 && !strncasecmp(s, "steps", 5))
        *to = STEPS;
    else if ((n == 3 && !strncasecmp(s, "map", 3)) || (n == 12 && !strncasecmp(s, "codebase map", 12)))
        *to = MAP;
    else
        return -1;
    return 0;
}

static int title(AiBrief *b, const char *s, const char *end)
{
    if (b->title.len)
        return 0; /* another # line: a comment */
    s = skip_blanks(s + 1, end);
    if ((size_t)(end - s) >= 8 && !strncasecmp(s, "mission:", 8))
        s = skip_blanks(s + 8, end);
    ai_strbuf_add(&b->title, s, (size_t)(end - s));
    return 0;
}

static int one_line(AiBrief *b, Section *in, const char *s, const char *end, int line,
                    AiBriefError *err)
{
    s = skip_blanks(s, end);
    end = trim_end(s, end);
    if (s == end)
        return 0;
    if (end - s >= 2 && s[0] == '#' && s[1] == '#')
        return section(s, end, in) < 0 ? fail(err, line, "sections are ## Steps and ## Codebase Map") : 0;
    if (*s == '[' && end - s > 7 && !strncmp(s, "[agent.", 7))
        return fail(err, line, "[agent.*] is for several agents, which come later");
    if (*in == HEAD)
        return *s == '#' ? title(b, s, end) : header(b, s, end, line, err);
    return *in == STEPS ? step(b, s, end, line, err) : map_entry(b, s, end, line, err);
}

int ai_brief_parse(AiBrief *b, const char *text, size_t len, AiBriefError *err)
{
    Section in = HEAD;
    int line = 1, rc = 0;
    ai_brief_init(b);
    *err = (AiBriefError){ 0 };
    if (len > AI_BRIEF_BYTES)
        return fail(err, 0, "the Brief is too long");
    for (const char *s = text, *end = text + len; rc == 0 && s < end; line++) {
        const char *nl = memchr(s, '\n', (size_t)(end - s)), *stop = nl ? nl : end;
        if (memchr(s, '\0', (size_t)(stop - s)))
            rc = fail(err, line, "the Brief has a NUL byte");
        else
            rc = one_line(b, &in, s, stop, line, err);
        s = nl ? nl + 1 : end;
    }
    int oom = b->title.oom || b->write.oom || b->run.oom || b->model.oom || b->base.oom;
    for (size_t i = 0; i < b->nsteps; i++)
        oom |= b->steps[i].text.oom;
    for (size_t i = 0; i < b->nmap; i++)
        oom |= b->map[i].path.oom || b->map[i].summary.oom;
    if (rc == 0 && oom)
        rc = fail(err, 0, "out of memory");
    if (rc < 0)
        ai_brief_free(b);
    return rc;
}

int ai_brief_set(AiBrief *b, const char *key, const char *value, AiBriefError *err)
{
    char line[AI_PATH_MAX];
    *err = (AiBriefError){ 0 };
    if (strchr(value, '\n') || strchr(key, '=') ||
        (size_t)snprintf(line, sizeof line, "%s = %s", key, value) >= sizeof line)
        return fail(err, 0, "a value is one line, and not that long");
    return header(b, line, line + strlen(line), 0, err);
}

int ai_brief_add(AiBrief *b, const char *line, AiBriefError *err)
{
    const char *end = line + strlen(line);
    *err = (AiBriefError){ 0 };
    if (strchr(line, '\n'))
        return fail(err, 0, "a step or a map entry is one line");
    line = skip_blanks(line, end);
    end = trim_end(line, end);
    return *line == '-' ? map_entry(b, line, end, 0, err) : step(b, line, end, 0, err);
}

/* ---- writing ---------------------------------------------------------------------------- */

void ai_brief_list(const AiStrBuf *list, AiStrBuf *out)
{
    for (size_t i = 0; i < list->len;) {
        const char *nl = memchr(list->s + i, '\n', list->len - i);
        size_t n = nl ? (size_t)(nl - list->s) - i : list->len - i;
        ai_strbuf_puts(out, i ? ", " : "");
        ai_strbuf_add(out, list->s + i, n);
        i += n + 1;
    }
}

static void put_tokens(long n, AiStrBuf *out)
{
    if (n % 1000 == 0)
        ai_strbuf_printf(out, "%ldk tok", n / 1000);
    else
        ai_strbuf_printf(out, "%ld tok", n);
}

void ai_brief_text(const AiBrief *b, AiStrBuf *out)
{
    ai_strbuf_printf(out, "# Mission: %s\n", ai_strbuf_str(&b->title));
    if (b->model.len)
        ai_strbuf_printf(out, "model  = %s\n", b->model.s);
    if (b->base.len)
        ai_strbuf_printf(out, "base   = %s\n", b->base.s);
    ai_strbuf_puts(out, "write  = ");
    ai_brief_list(&b->write, out);
    ai_strbuf_puts(out, "\nrun    = ");
    ai_brief_list(&b->run, out);
    ai_strbuf_printf(out, "\nbudget = %ld steps, ", b->steps_max);
    put_tokens(b->tokens_max, out);
    ai_strbuf_puts(out, "\n\n## Steps\n");
    for (size_t i = 0; i < b->nsteps; i++)
        ai_strbuf_printf(out, "[%c] %zu. %s\n", b->steps[i].state, i + 1, b->steps[i].text.s);
    ai_strbuf_puts(out, "\n## Codebase Map\n");
    for (size_t i = 0; i < b->nmap; i++) {
        const AiMapEntry *m = &b->map[i];
        ai_strbuf_printf(out, "- %s", m->path.s);
        if (m->line)
            ai_strbuf_printf(out, ":%ld", m->line);
        if (m->summary.len)
            ai_strbuf_printf(out, "  %s", m->summary.s);
        ai_strbuf_puts(out, "\n");
    }
}

/* ---- the scope ------------------------------------------------------------------------------ */

int ai_brief_may_write(const AiBrief *b, const char *rel)
{
    if (!b->write.len)
        return 1;
    for (size_t i = 0; i < b->write.len;) {
        const char *nl = memchr(b->write.s + i, '\n', b->write.len - i);
        char glob[AI_PATH_MAX];
        size_t n = (size_t)(nl - b->write.s) - i;
        snprintf(glob, sizeof glob, "%.*s", (int)n, b->write.s + i);
        if (ai_glob_path(glob, rel))
            return 1;
        i += n + 1;
    }
    return 0;
}

/* Does `entry` ("make test") start the words? */
static int starts(const char *entry, size_t n, const char *const *words)
{
    const char *s = entry, *end = entry + n;
    for (size_t w = 0;; w++) {
        s = skip_blanks(s, end);
        if (s == end)
            return w > 0;
        size_t len = strcspn(s, " \t");
        if (len > (size_t)(end - s))
            len = (size_t)(end - s);
        if (!words[w] || strlen(words[w]) != len || strncmp(words[w], s, len))
            return 0;
        s += len;
    }
}

int ai_brief_may_run(const AiBrief *b, const char *const *words)
{
    for (size_t i = 0; words[0] && i < b->run.len;) {
        const char *nl = memchr(b->run.s + i, '\n', b->run.len - i);
        size_t n = (size_t)(nl - b->run.s) - i;
        if (starts(b->run.s + i, n, words))
            return 1;
        i += n + 1;
    }
    return 0;
}

int ai_brief_add_run(AiBrief *b, const char *cmd)
{
    size_t n = 0;
    for (size_t i = 0; i < b->run.len; i++)
        n += b->run.s[i] == '\n';
    if (n >= AI_BRIEF_LIST_MAX || strchr(cmd, ',') || strchr(cmd, '\n') || !*cmd)
        return -1;
    if (!ai_strbuf_has_line(&b->run, cmd, strlen(cmd))) {
        ai_strbuf_puts(&b->run, cmd);
        ai_strbuf_puts(&b->run, "\n");
    }
    return b->run.oom ? -1 : 0;
}
