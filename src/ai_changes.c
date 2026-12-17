/* ai_changes.c — what the AI changed: the worktree against its base. See
 * ai_worktree.h. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ai_fs.h"
#include "ai_git.h"
#include "ai_worktree.h"

#define ADD_AT_ONCE 100 /* files named in one command */

/* ---- the list ------------------------------------------------------------------------- */

AiChange *ai_changes_add(AiChanges *cs, const char *path)
{
    if (cs->n == cs->cap) {
        size_t cap = cs->cap ? cs->cap * 2 : 8;
        AiChange *p = realloc(cs->c, cap * sizeof *p);
        if (!p)
            return NULL;
        cs->c = p;
        cs->cap = cap;
    }
    AiChange c = { .path = strdup(path) };
    if (!c.path)
        return NULL;
    cs->c[cs->n] = c;
    return &cs->c[cs->n++];
}

void ai_changes_free(AiChanges *cs)
{
    for (size_t i = 0; i < cs->n; i++) {
        free(cs->c[i].path);
        ai_strbuf_free(&cs->c[i].base);
        ai_strbuf_free(&cs->c[i].now);
    }
    free(cs->c);
    *cs = (AiChanges){ 0 };
}

/* ---- files ------------------------------------------------------------------------------- */

/* The file where the AI works: 1 = it is text, now in *out; 0 = it is there,
 * but no text; -1 = it is not there. */
static int read_now(const AiWorktree *w, const char *path, AiStrBuf *out)
{
    char full[2 * AI_PATH_MAX];
    struct stat st;
    if ((size_t)snprintf(full, sizeof full, "%s/%s", w->path, path) >= sizeof full ||
        lstat(full, &st) < 0)
        return -1;
    if (S_ISREG(st.st_mode) && st.st_size <= (off_t)AI_CHANGE_BYTES &&
        ai_fs_read_at(AT_FDCWD, full, out) == 0)
        return 1;
    ai_strbuf_clear(out);
    return 0;
}

int ai_change_holds(const AiWorktree *w, const AiChange *c)
{
    AiStrBuf now = { 0 }; /* freed below */
    int is = read_now(w, c->path, &now);
    int same = c->opaque ? 1 : c->gone ? is < 0 : is == 1 && now.len == c->now.len &&
               memcmp(ai_strbuf_str(&now), ai_strbuf_str(&c->now), now.len) == 0;
    ai_strbuf_free(&now);
    return same;
}

/* ---- git's side ----------------------------------------------------------------------------- */

/* node_modules, which ai_worktree_open() linked: git ignores a folder of that
 * name, but not a link. */
static int is_our_link(const AiWorktree *w, const char *path)
{
    char full[2 * AI_PATH_MAX], to[2 * AI_PATH_MAX], want[2 * AI_PATH_MAX];
    snprintf(full, sizeof full, "%s/%s", w->path, path);
    snprintf(want, sizeof want, "%s/%s", w->top, path);
    ssize_t n = readlink(full, to, sizeof to - 1);
    if (n < 0)
        return 0;
    to[n] = '\0';
    return strcmp(to, want) == 0;
}

/* `git diff` does not see a new file until the index has its name. */
static int name_new_files(const AiWorktree *w, AiStrBuf *why)
{
    AiGit g = { .cwd = w->path };
    AiStrBuf list = { 0 }; /* freed below */
    const char *args[ADD_AT_ONCE + 5] = { "add", "--intent-to-add", "--" };
    size_t n = 3;
    int rc = ai_git_line(&g, &list, why, "ls-files", "--others", "--exclude-standard", "-z", NULL);
    for (size_t i = 0; rc == 0 && i < list.len;) {
        const char *path = list.s + i;
        i += strlen(path) + 1;
        if (path[strlen(path) - 1] != '/' && !is_our_link(w, path)) /* a / is another repository */
            args[n++] = path;
        if (n > 3 && (n == ADD_AT_ONCE + 3 || i >= list.len)) {
            args[n] = NULL;
            rc = ai_git(&g, args, NULL, why);
            n = 3;
        }
    }
    ai_strbuf_free(&list);
    return rc == 0 ? 0 : -1;
}

/* Which files differ: "12\t3\tpath", each with a NUL behind; "-" if binary. */
static int list_files(const AiWorktree *w, AiChanges *out, AiStrBuf *why)
{
    AiGit g = { .cwd = w->path };
    AiStrBuf list = { 0 }; /* freed below */
    int rc = ai_git_line(&g, &list, why, "diff", "--numstat", "-z", "--no-renames",
                         "--no-ext-diff", "--no-textconv", ai_strbuf_str(&w->base), "--", NULL);
    for (size_t i = 0; rc == 0 && i < list.len; i += strlen(list.s + i) + 1) {
        const char *tab = strchr(list.s + i, '\t');
        tab = tab ? strchr(tab + 1, '\t') : NULL;
        AiChange *c = tab ? ai_changes_add(out, tab + 1) : NULL;
        if (c)
            c->opaque = list.s[i] == '-';
        else
            list.oom = 1;
    }
    rc = rc == 0 && !list.oom ? 0 : -1;
    if (rc < 0 && !why->len)
        ai_strbuf_puts(why, "out of memory");
    ai_strbuf_free(&list);
    return rc;
}

/* A name with a line break, which --batch cannot be asked about. */
static int is_odd(const AiChange *c) { return strchr(c->path, '\n') != NULL; }

static void read_odd(const AiWorktree *w, AiChange *c)
{
    AiGit g = { .cwd = w->path };
    AiStrBuf name = { 0 }; /* freed below */
    ai_strbuf_printf(&name, "%s:%s", ai_strbuf_str(&w->base), c->path);
    c->is_new = ai_git_line(&g, NULL, NULL, "cat-file", "-e", ai_strbuf_str(&name), NULL) != 0;
    c->opaque = 1;
    ai_strbuf_free(&name);
}

/* Ask `git cat-file` about "<base>:path" for every file that is wanted. */
static int cat_files(const AiWorktree *w, const AiChanges *cs, const char *how, int texts,
                     AiStrBuf *out, AiStrBuf *why)
{
    AiStrBuf ask = { 0 }; /* freed below */
    for (size_t i = 0; i < cs->n; i++)
        if (!is_odd(&cs->c[i]) && (!texts || !(cs->c[i].opaque || cs->c[i].is_new)))
            ai_strbuf_printf(&ask, "%s:%s\n", ai_strbuf_str(&w->base), cs->c[i].path);
    AiGit g = { .cwd = w->path, .input = &ask };
    const char *const args[] = { "cat-file", how, NULL };
    int rc = !ask.len ? 0 : ask.oom || ai_git(&g, args, out, why) != 0 ? -1 : 0;
    ai_strbuf_free(&ask);
    return rc;
}

/* Is it in the base, and text of a fair size? "<sha> blob 120" or
 * "... missing", a line for each file. */
static void read_kinds(const AiWorktree *w, AiChanges *cs, const char *s)
{
    for (size_t i = 0; i < cs->n; i++) {
        size_t n = strcspn(s, "\n");
        AiChange *c = &cs->c[i];
        if (is_odd(c)) {
            read_odd(w, c);
            continue;
        }
        c->is_new = n >= 8 && strncmp(s + n - 8, " missing", 8) == 0;
        const char *size = memchr(s, ' ', n);
        if (!c->is_new && (!size || strncmp(size, " blob ", 6) != 0 ||
                           strtoull(size + 6, NULL, 10) > AI_CHANGE_BYTES))
            c->opaque = 1;
        s += n + (s[n] == '\n');
    }
}

/* The same with the text of each behind its line, and a line break. */
static void read_bases(AiChanges *cs, const AiStrBuf *all)
{
    size_t at = 0;
    for (size_t i = 0; i < cs->n; i++) {
        AiChange *c = &cs->c[i];
        if (c->opaque || c->is_new)
            continue;
        const char *s = ai_strbuf_str(all) + at;
        const char *nl = memchr(s, '\n', all->len - at);
        const char *size = nl ? memchr(s, ' ', (size_t)(nl - s)) : NULL;
        size_t n = size && strncmp(size, " blob ", 6) == 0 ? strtoull(size + 6, NULL, 10) : 0;
        size_t from = nl ? (size_t)(nl - ai_strbuf_str(all)) + 1 : all->len;
        if (!size || n > all->len - from) {
            c->opaque = 1;
            return;
        }
        ai_strbuf_add(&c->base, all->s + from, n);
        c->opaque |= n && memchr(all->s + from, '\0', n) != NULL;
        at = from + n + (from + n < all->len);
    }
}

/* A file that git checks out with \r\n has \n in the commit: get it as it
 * would be checked out, or every line would seem to have changed. */
static void match_line_ends(const AiWorktree *w, AiChange *c)
{
    if (c->opaque || c->is_new || !strstr(ai_strbuf_str(&c->now), "\r\n") ||
        strstr(ai_strbuf_str(&c->base), "\r\n"))
        return;
    AiGit g = { .cwd = w->path };
    AiStrBuf name = { 0 }, base = { 0 }; /* name: freed below; base: c may take it */
    ai_strbuf_printf(&name, "%s:%s", ai_strbuf_str(&w->base), c->path);
    const char *const args[] = { "cat-file", "--filters", ai_strbuf_str(&name), NULL };
    if (!name.oom && ai_git(&g, args, &base, NULL) == 0) {
        ai_strbuf_free(&c->base);
        c->base = base;
    } else {
        ai_strbuf_free(&base);
    }
    ai_strbuf_free(&name);
}

int ai_changes_read(AiWorktree *w, AiChanges *out, AiStrBuf *why)
{
    *out = (AiChanges){ 0 };
    if (w->kind == AI_WT_NONE)
        return 0;
    if (w->kind == AI_WT_SNAPSHOT)
        return ai_snapshot_changes(w, out);
    AiStrBuf kinds = { 0 }, bases = { 0 }; /* both freed below */
    int rc = name_new_files(w, why) == 0 && list_files(w, out, why) == 0 &&
             cat_files(w, out, "--batch-check", 0, &kinds, why) == 0 ? 0 : -1;
    if (rc == 0) {
        read_kinds(w, out, ai_strbuf_str(&kinds));
        rc = cat_files(w, out, "--batch", 1, &bases, why);
    }
    if (rc == 0)
        read_bases(out, &bases);
    for (size_t i = 0; rc == 0 && i < out->n; i++) {
        AiChange *c = &out->c[i];
        int is = read_now(w, c->path, &c->now);
        c->gone = is < 0;
        c->opaque |= is == 0;
        match_line_ends(w, c);
        if (c->opaque) {
            ai_strbuf_clear(&c->base);
            ai_strbuf_clear(&c->now);
        }
        rc = c->base.oom || c->now.oom ? -1 : 0;
    }
    if (rc < 0 && !why->len)
        ai_strbuf_puts(why, "out of memory");
    ai_strbuf_free(&kinds);
    ai_strbuf_free(&bases);
    if (rc < 0)
        ai_changes_free(out);
    return rc;
}
