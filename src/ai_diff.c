/* ai_diff.c — hunks and unified diffs. See ai_diff.h. */
#include "ai_diff.h"

#include <stdlib.h>
#include <string.h>

#include "linediff.h"

int ai_text_whole(AiStrBuf *text)
{
    int missing = text->len && text->s[text->len - 1] != '\n';
    if (missing)
        ai_strbuf_add(text, "\n", 1);
    return missing;
}

/* ---- finding hunks -------------------------------------------------------------------- */

static void push(AiHunks *hs, AiHunk h)
{
    if (hs->n == hs->cap) {
        size_t cap = hs->cap ? hs->cap * 2 : 16;
        AiHunk *p = realloc(hs->h, cap * sizeof *p);
        if (!p) {
            hs->oom = 1;
            return;
        }
        hs->h = p;
        hs->cap = cap;
    }
    hs->h[hs->n++] = h;
}

static void take_run(void *ctx, LineRun r)
{
    push(ctx, (AiHunk){ r.old_at, r.gone, r.new_at, r.fresh });
}

static size_t count_lines(const AiStrBuf *text)
{
    size_t n = 0;
    for (size_t i = 0; i < text->len; i++)
        n += text->s[i] == '\n';
    return n;
}

int ai_diff_hunks(const AiStrBuf *from, const AiStrBuf *to, AiHunks *out)
{
    AiHunks runs = { 0 }; /* last first; freed below */
    *out = (AiHunks){ 0 };
    int rc = linediff_runs(ai_strbuf_str(from), from->len, ai_strbuf_str(to), to->len, take_run,
                           &runs);
    size_t total = count_lines(from);
    for (size_t i = runs.n; rc == 0 && i-- > 0;) {
        AiHunk r = runs.h[i], *last = out->n ? &out->h[out->n - 1] : NULL;
        if (!r.old_n && !r.new_n)
            continue;
        /* `last` ends in context already: do they touch? */
        size_t lead = r.old_at < AI_DIFF_CONTEXT ? r.old_at : AI_DIFF_CONTEXT;
        size_t tail = total - r.old_at - r.old_n;
        tail = tail < AI_DIFF_CONTEXT ? tail : AI_DIFF_CONTEXT;
        if (last && last->old_at + last->old_n >= r.old_at - lead) {
            last->old_n = r.old_at + r.old_n + tail - last->old_at;
            last->new_n = r.new_at + r.new_n + tail - last->new_at;
        } else {
            push(out, (AiHunk){ r.old_at - lead, r.old_n + lead + tail, r.new_at - lead,
                                r.new_n + lead + tail });
        }
    }
    rc = rc < 0 || runs.oom || out->oom ? -1 : 0;
    ai_hunks_free(&runs);
    if (rc < 0)
        ai_hunks_free(out);
    return rc;
}

void ai_hunks_free(AiHunks *hs)
{
    free(hs->h);
    *hs = (AiHunks){ 0 };
}

/* ---- applying them ------------------------------------------------------------------------ */

const char *ai_text_lines(const AiStrBuf *text, size_t at, size_t n, size_t *len)
{
    const char *s = ai_strbuf_str(text), *end = s + text->len, *from = NULL;
    for (size_t row = 0;; row++) {
        if (row == at)
            from = s;
        if (from && row == at + n)
            break;
        const char *nl = s < end ? memchr(s, '\n', (size_t)(end - s)) : NULL;
        if (!nl) {
            s = end;
            break;
        }
        s = nl + 1;
    }
    from = from ? from : end;
    *len = (size_t)(s - from);
    return from;
}

void ai_diff_apply(const AiStrBuf *from, const AiStrBuf *to, const AiHunk *h, size_t n,
                   AiStrBuf *out)
{
    size_t row = 0, len;
    for (size_t i = 0; i < n; i++) {
        const char *s = ai_text_lines(from, row, h[i].old_at - row, &len);
        ai_strbuf_add(out, s, len);
        s = ai_text_lines(to, h[i].new_at, h[i].new_n, &len);
        ai_strbuf_add(out, s, len);
        row = h[i].old_at + h[i].old_n;
    }
    const char *rest = ai_text_lines(from, row, 0, &len);
    ai_strbuf_add(out, rest, (size_t)(ai_strbuf_str(from) + from->len - rest));
}

void ai_diff_apply_one(const AiStrBuf *from, const AiStrBuf *to, AiHunk h, AiStrBuf *out)
{
    AiStrBuf a = { 0 }, b = { 0 }; /* both freed below */
    ai_strbuf_add(&a, ai_strbuf_str(from), from->len);
    ai_strbuf_add(&b, ai_strbuf_str(to), to->len);
    ai_text_whole(&a);
    ai_text_whole(&b);
    ai_diff_apply(&a, &b, &h, 1, out);
    const AiStrBuf *end = h.old_at + h.old_n >= count_lines(&a) ? to : from;
    if (out->len && end->len && end->s[end->len - 1] != '\n')
        out->s[--out->len] = '\0';
    out->oom |= a.oom || b.oom;
    ai_strbuf_free(&a);
    ai_strbuf_free(&b);
}

AiHunk ai_hunk_reversed(AiHunk h) { return (AiHunk){ h.new_at, h.new_n, h.old_at, h.old_n }; }

/* ---- writing ------------------------------------------------------------------------------- */

static void put_lines(AiStrBuf *out, char sign, const AiStrBuf *text, size_t at, size_t n)
{
    size_t len;
    const char *s = ai_text_lines(text, at, n, &len);
    while (len) {
        size_t line = (size_t)((const char *)memchr(s, '\n', len) - s) + 1;
        ai_strbuf_add(out, &sign, 1);
        ai_strbuf_add(out, s, line);
        s += line;
        len -= line;
    }
}

typedef struct {
    const AiStrBuf *from, *to;
    AiHunk h;          /* being written, or wanted */
    const AiHunks *runs;
} Writer;

/* The changes inside one hunk: the runs again, each as - then +. */
static void put_hunk(const Writer *w, AiStrBuf *out)
{
    size_t old = w->h.old_at, end = old + w->h.old_n;
    /* (a range of no lines is written as the line before it) */
    ai_strbuf_printf(out, "@@ -%zu,%zu +%zu,%zu @@\n", old + (w->h.old_n > 0), w->h.old_n,
                     w->h.new_at + (w->h.new_n > 0), w->h.new_n);
    for (size_t i = w->runs->n; i-- > 0;) {
        AiHunk r = w->runs->h[i];
        if (r.old_at < w->h.old_at || r.old_at + r.old_n > end || (!r.old_n && !r.new_n) ||
            r.new_at < w->h.new_at || r.new_at + r.new_n > w->h.new_at + w->h.new_n)
            continue;
        put_lines(out, ' ', w->from, old, r.old_at - old);
        put_lines(out, '-', w->from, r.old_at, r.old_n);
        put_lines(out, '+', w->to, r.new_at, r.new_n);
        old = r.old_at + r.old_n;
    }
    put_lines(out, ' ', w->from, old, end - old);
}

void ai_diff_text(const char *path, int is_new, const AiStrBuf *from, const AiStrBuf *to,
                  const AiHunks *hs, AiStrBuf *out)
{
    AiHunks runs = { 0 }; /* freed below */
    if (linediff_runs(ai_strbuf_str(from), from->len, ai_strbuf_str(to), to->len, take_run,
                      &runs) < 0 || runs.oom)
        out->oom = 1;
    if (is_new)
        ai_strbuf_printf(out, "--- /dev/null\n+++ b/%s\n", path);
    else
        ai_strbuf_printf(out, "--- a/%s\n+++ b/%s\n", path, path);
    for (size_t i = 0; i < hs->n && !out->oom; i++)
        put_hunk(&(Writer){ .from = from, .to = to, .h = hs->h[i], .runs = &runs }, out);
    ai_hunks_free(&runs);
}

/* ---- reading --------------------------------------------------------------------------------- */

/* The next line without its \n, or NULL at the end. */
static const char *next_line(AiDiffReader *r, size_t *len)
{
    if (r->at >= r->len)
        return NULL;
    const char *s = r->s + r->at, *nl = memchr(s, '\n', r->len - r->at);
    *len = nl ? (size_t)(nl - s) : r->len - r->at;
    r->at += *len + 1;
    r->row++;
    return s;
}

static int number(const char **s, const char *end, size_t *n)
{
    const char *from = *s;
    for (*n = 0; *s < end && **s >= '0' && **s <= '9' && *n < 100000000; ++*s)
        *n = *n * 10 + (size_t)(**s - '0');
    return *s > from;
}

/* "-12,3": a range, which starts at 0 here. */
static int range(const char **s, const char *end, char sign, size_t *at, size_t *n)
{
    *n = 1;
    if (*s >= end || *(*s)++ != sign || !number(s, end, at))
        return 0;
    if (*s < end && **s == ',' && (++*s, !number(s, end, n)))
        return 0;
    if (*n && !*at)
        return 0;
    *at -= *n > 0;
    return *s < end && *(*s)++ == ' ';
}

static int header(const char *s, size_t len, AiHunk *h)
{
    const char *end = s + len;
    if (len < 4 || memcmp(s, "@@ ", 3) != 0)
        return 0;
    s += 3;
    return range(&s, end, '-', &h->old_at, &h->old_n) &&
           range(&s, end, '+', &h->new_at, &h->new_n) && end - s >= 2 && memcmp(s, "@@", 2) == 0;
}

int ai_diff_next(AiDiffReader *r, AiDiffPart *p)
{
    size_t len;
    const char *s;
    while ((s = next_line(r, &len))) {
        if (len > 6 && memcmp(s, "+++ b/", 6) == 0) {
            r->path = s + 6;
            r->path_len = len - 6;
        } else if (len > 2 && memcmp(s, "@@ ", 3) == 0) {
            break;
        } else if (len > 4 && memcmp(s, "--- ", 4) == 0) {
            r->path = NULL;
        } else if (len && s[0] == '\\') {
            if (r->at < r->len && r->s[r->at] == '@')
                continue; /* it is about the hunk that follows */
            *p = (AiDiffPart){ .path = r->path, .path_len = r->path_len, .row = r->row - 1,
                               .rows = 1, .body = s, .note = 1 };
            return r->path ? 1 : -1;
        } else if (len) {
            return -1;
        }
    }
    if (!s)
        return 0;
    *p = (AiDiffPart){ .path = r->path, .path_len = r->path_len, .row = r->row - 1 };
    if (!r->path || !header(s, len, &p->h))
        return -1;
    p->body = r->s + (r->at < r->len ? r->at : r->len);
    /* The numbers say where it ends: a removed line can look like "--- a/x". */
    for (size_t old = 0, fresh = 0; old < p->h.old_n || fresh < p->h.new_n;) {
        s = next_line(r, &len);
        if (!s || !len || !strchr(" -+", s[0]))
            return -1;
        old += s[0] != '+';
        fresh += s[0] != '-';
        if (old > p->h.old_n || fresh > p->h.new_n)
            return -1;
    }
    p->body_len = (size_t)(r->s + (r->at < r->len ? r->at : r->len) - p->body);
    p->rows = r->row - p->row;
    return 1;
}

int ai_diff_at(const char *s, size_t len, size_t row, AiDiffPart *p)
{
    AiDiffReader r = { .s = s, .len = len };
    while (ai_diff_next(&r, p) == 1)
        if (row < p->row + p->rows)
            return 1;
    return 0;
}

/* `other`: the sign of lines that this text does not have. */
static size_t line_of(const AiDiffPart *p, size_t row, size_t line, char other)
{
    size_t i = 0;
    if (row <= p->row) { /* its header: the first change */
        while (i < p->body_len && p->body[i] == ' ') {
            const char *nl = memchr(p->body + i, '\n', p->body_len - i);
            i = nl ? (size_t)(nl - p->body) + 1 : p->body_len;
            line++;
        }
        return line;
    }
    for (size_t k = p->row + 1; k < row && i < p->body_len; k++) {
        const char *nl = memchr(p->body + i, '\n', p->body_len - i);
        line += p->body[i] != other;
        i = nl ? (size_t)(nl - p->body) + 1 : p->body_len;
    }
    return line;
}

size_t ai_diff_old_line(const AiDiffPart *p, size_t row) { return line_of(p, row, p->h.old_at, '+'); }
size_t ai_diff_new_line(const AiDiffPart *p, size_t row) { return line_of(p, row, p->h.new_at, '-'); }

int ai_diff_numbered(const AiStrBuf *from, const AiStrBuf *to, AiStrBuf *out)
{
    AiStrBuf old = { 0 }, fresh = { 0 }, text = { 0 }; /* all freed below */
    AiHunks hs = { 0 }; /* freed below */
    ai_strbuf_add(&old, ai_strbuf_str(from), from->len);
    ai_strbuf_add(&fresh, ai_strbuf_str(to), to->len);
    ai_text_whole(&old);
    ai_text_whole(&fresh);
    int rc = old.oom || fresh.oom ? -1 : ai_diff_hunks(&old, &fresh, &hs);
    if (rc == 0)
        ai_diff_text("x", 0, &old, &fresh, &hs, &text);
    AiDiffReader r = { .s = ai_strbuf_str(&text), .len = text.len };
    for (AiDiffPart p; rc == 0 && ai_diff_next(&r, &p) == 1;) {
        size_t a = p.h.old_at, b = p.h.new_at; /* rows, from 0 */
        ai_strbuf_printf(out, "@@ -%zu,%zu +%zu,%zu @@\n", a + (p.h.old_n > 0), p.h.old_n,
                         b + (p.h.new_n > 0), p.h.new_n);
        for (size_t i = 0; i < p.body_len;) {
            const char *s = p.body + i, *nl = memchr(s, '\n', p.body_len - i);
            size_t n = nl ? (size_t)(nl - s) : p.body_len - i;
            ai_strbuf_printf(out, "%c%4zu | ", s[0], s[0] == '-' ? a + 1 : b + 1);
            ai_strbuf_add(out, s + 1, n - 1);
            ai_strbuf_puts(out, "\n");
            a += s[0] != '+';
            b += s[0] != '-';
            i += n + 1;
        }
    }
    rc = rc < 0 || text.oom || out->oom ? -1 : 0;
    ai_hunks_free(&hs);
    ai_strbuf_free(&old);
    ai_strbuf_free(&fresh);
    ai_strbuf_free(&text);
    return rc;
}
