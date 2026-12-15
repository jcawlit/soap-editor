/* git.c — parse `git status` and find lines in diffs. See git.h. */
#include "git.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- git status --porcelain=v2 -z ------------------------------------------------ */

static int list_add(GitList *l, GitEntry e)
{
    if (l->n == l->cap) {
        size_t cap = l->cap ? l->cap * 2 : 32;
        GitEntry *p = realloc(l->items, cap * sizeof *p);
        if (!p)
            return -1;
        l->items = p;
        l->cap = cap;
    }
    l->items[l->n++] = e;
    return 0;
}

static int entry_cmp(const void *a, const void *b)
{
    return strcmp(((const GitEntry *)a)->path, ((const GitEntry *)b)->path);
}

/* "branch.head main", "branch.ab +1 -2", ... (the text after "# ") */
static void parse_header(GitStatus *s, const char *h, char *oid, size_t oid_cap)
{
    if (strncmp(h, "branch.oid ", 11) == 0) {
        snprintf(oid, oid_cap, "%s", h + 11);
        s->unborn = strcmp(h + 11, "(initial)") == 0;
    } else if (strncmp(h, "branch.head ", 12) == 0) {
        if (strcmp(h + 12, "(detached)") == 0)
            snprintf(s->branch, sizeof s->branch, "(%.7s)", oid);
        else
            snprintf(s->branch, sizeof s->branch, "%s", h + 12);
    } else if (strncmp(h, "branch.ab ", 10) == 0) {
        if (sscanf(h + 10, "+%d -%d", &s->ahead, &s->behind) != 2)
            s->ahead = s->behind = 0;
    }
}

/* The path in a "1", "2" or "u" record: what follows `spaces` fields. */
static const char *skip_fields(const char *rec, int spaces)
{
    while (rec && spaces--) {
        rec = strchr(rec, ' ');
        rec = rec ? rec + 1 : NULL;
    }
    return rec;
}

/* One record; `next` is the one after it (a rename's old name) or NULL.
 * Returns how many records were used, or -1 when out of memory. */
static int parse_record(GitStatus *s, const char *rec, const char *next, char *oid, size_t cap)
{
    int kind = rec[0], used = 1;
    if (kind == '\0' || rec[1] != ' ')
        return 1;
    if (kind == '#') {
        parse_header(s, rec + 2, oid, cap);
        return 1;
    }
    if (kind == '?' || kind == '!') {
        GitEntry e = { rec + 2, NULL, (char)kind, (char)kind, 0 };
        return list_add(kind == '?' ? &s->changes : &s->ignored, e) < 0 ? -1 : 1;
    }
    int fields = kind == '1' ? 8 : kind == '2' ? 9 : kind == 'u' ? 10 : 0;
    GitEntry e = { fields ? skip_fields(rec, fields) : NULL, NULL, 0, 0, kind == 'u' };
    if (kind == '2') {
        e.orig = next;
        used = 2;
    }
    if (!e.path || !rec[2] || !rec[3])
        return used; /* a record type we do not know: skip it */
    e.x = rec[2];
    e.y = rec[3];
    return list_add(&s->changes, e) < 0 ? -1 : used;
}

int git_parse_status(GitStatus *s, char *text, size_t len)
{
    char oid[80] = "";
    *s = (GitStatus){ .text = text };
    size_t i = 0;
    while (i < len) {
        const char *rec = text + i, *end = memchr(rec, '\0', len - i);
        if (!end)
            break; /* cut short: ignore the partial record */
        size_t after = i + (size_t)(end - rec) + 1;
        const char *next = after < len && memchr(text + after, '\0', len - after)
                               ? text + after : NULL;
        int used = parse_record(s, rec, next, oid, sizeof oid);
        if (used < 0) {
            git_status_free(s);
            return -1;
        }
        i = after;
        if (used == 2)
            i = next ? i + strlen(next) + 1 : len;
    }
    if (s->changes.n)
        qsort(s->changes.items, s->changes.n, sizeof(GitEntry), entry_cmp);
    if (s->ignored.n)
        qsort(s->ignored.items, s->ignored.n, sizeof(GitEntry), entry_cmp);
    return 0;
}

void git_status_free(GitStatus *s)
{
    free(s->changes.items);
    free(s->ignored.items);
    free(s->text);
    *s = (GitStatus){ 0 };
}

/* ---- the state of one path ---------------------------------------------------------- */

GitMark git_entry_mark(const GitEntry *e)
{
    return e->conflict ? GIT_CONFLICT : e->x == '!' ? GIT_IGNORED : e->x == '?' ? GIT_UNTRACKED
           : e->y != '.' ? GIT_MODIFIED : GIT_STAGED;
}

/* The strongest mark among the entries that start with path[0..n); with
 * `exact`, only those that are exactly it. Binary search: lists are sorted. */
static GitMark range_mark(const GitList *l, const char *path, size_t n, int exact)
{
    size_t lo = 0, hi = l->n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (strncmp(l->items[mid].path, path, n) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    GitMark best = GIT_CLEAN;
    for (; lo < l->n && strncmp(l->items[lo].path, path, n) == 0; lo++) {
        if (exact && l->items[lo].path[n] != '\0')
            break; /* longer names sort after the exact one */
        GitMark m = git_entry_mark(&l->items[lo]);
        best = m > best ? m : best;
    }
    return best;
}

static GitMark stronger(GitMark a, GitMark b) { return a > b ? a : b; }

GitMark git_mark(const GitStatus *s, const char *path, int is_dir)
{
    size_t n = strlen(path);
    char dir[4096];
    GitMark best = stronger(range_mark(&s->changes, path, n, 1),
                            range_mark(&s->ignored, path, n, 1));
    for (size_t i = 0; i < n; i++) /* inside an untracked or ignored folder? */
        if (path[i] == '/')
            best = stronger(best, stronger(range_mark(&s->changes, path, i + 1, 1),
                                           range_mark(&s->ignored, path, i + 1, 1)));
    if (is_dir && n + 2 <= sizeof dir) {
        snprintf(dir, sizeof dir, "%s/", path);
        best = stronger(best, stronger(range_mark(&s->changes, dir, n + 1, 0),
                                       range_mark(&s->ignored, dir, n + 1, 1)));
    }
    return best;
}

/* ---- diffs ---------------------------------------------------------------------------- */

static int starts(const Line *l, const char *with)
{
    return strncmp(l->s, with, strlen(with)) == 0;
}

/* Every line of a hunk starts with ' ', '+', '-' or '\', so "diff --git" at
 * the start of a line is always a file header. */
int git_diff_target(const Buffer *b, size_t row, char *path, size_t cap, size_t *line)
{
    size_t r = row < b->nlines ? row : b->nlines - 1, at = 0;
    int found = 0, in_hunk = 0;
    row = r;
    while (r > 0 && !starts(&b->lines[r], "diff --git "))
        r--;
    for (size_t first = r; r < b->nlines; r++) {
        const Line *l = &b->lines[r];
        if (r > first && starts(l, "diff --git "))
            break;
        if (starts(l, "@@ ")) {
            const char *plus = strstr(l->s, " +");
            at = plus ? strtoul(plus + 2, NULL, 10) : 0;
            in_hunk = 1;
            if (r >= row)
                break; /* on the header, or above the first hunk */
        } else if (in_hunk) {
            if (r == row)
                break;
            at += l->s[0] == ' ' || l->s[0] == '+';
        } else if (starts(l, "+++ b/")) {
            size_t n = strcspn(l->s + 6, "\t"); /* git ends names with spaces in a tab */
            found = n && n < cap;
            if (found)
                snprintf(path, cap, "%.*s", (int)n, l->s + 6);
        }
    }
    *line = at ? at : 1;
    return found;
}
