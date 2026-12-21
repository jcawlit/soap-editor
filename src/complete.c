/* complete.c — Tab completion in the ':' prompt. See complete.h. */
#include "complete.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "commands.h"
#include "editor_paths.h"
#include "editor.h"
#include "wiki.h"

#define COMPLETE_MAX 2000 /* candidates kept; a huge directory is cut off */

/* ---- pure helpers ---------------------------------------------------------- */

size_t complete_common_prefix(char *const *items, size_t n)
{
    if (n == 0)
        return 0;
    size_t len = strlen(items[0]);
    for (size_t i = 1; i < n; i++) {
        size_t k = 0;
        while (k < len && items[i][k] == items[0][k])
            k++;
        len = k;
    }
    return len;
}

int complete_takes_path(const char *cmd, size_t len)
{
    static const char *const path_cmds[] = { "e", "vs", "hs", "tabnew", "run", "create",
                                             "rename", "delete", "cd", "tabterm", "vibe" };
    for (size_t i = 0; i < sizeof path_cmds / sizeof path_cmds[0]; i++)
        if (strlen(path_cmds[i]) == len && strncmp(cmd, path_cmds[i], len) == 0)
            return 1;
    return 0;
}

const char *complete_label(const char *item)
{
    size_t len = strlen(item);
    if (len > 1 && item[len - 1] == '/')
        len--; /* "src/" keeps its own slash */
    const char *p = item + len;
    while (p > item && p[-1] != '/')
        p--;
    return p;
}

static int by_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static void sort_items(char **items, size_t n)
{
    if (n > 1)
        qsort(items, n, sizeof *items, by_name);
}

/* Append a copy of s[0..len) + tail to the list. */
static int push(char ***items, size_t *n, const char *s, size_t len, const char *tail)
{
    if (*n >= COMPLETE_MAX)
        return 0;
    char **grown = realloc(*items, (*n + 1) * sizeof **items);
    if (!grown)
        return -1;
    *items = grown;
    size_t total = len + strlen(tail) + 1;
    char *copy = malloc(total);
    if (!copy)
        return -1;
    snprintf(copy, total, "%.*s%s", (int)len, s, tail);
    grown[(*n)++] = copy;
    return 0;
}

static void free_items(char **items, size_t n)
{
    for (size_t i = 0; i < n; i++)
        free(items[i]);
    free(items);
}

/* ---- candidate lists ------------------------------------------------------- */

int complete_files(const char *from, const char *partial, char ***out, size_t *n)
{
    *out = NULL;
    *n = 0;
    const char *slash = strrchr(partial, '/'), *home = getenv("HOME");
    size_t dlen = slash ? (size_t)(slash - partial) + 1 : 0;
    char dir[4096];
    if (home && partial[0] == '~' && partial[1] == '/')
        snprintf(dir, sizeof dir, "%s%.*s", home, (int)dlen - 1, partial + 1);
    else if (partial[0] == '/')
        snprintf(dir, sizeof dir, "%.*s", (int)dlen, partial);
    else
        snprintf(dir, sizeof dir, "%s/%.*s", from ? from : ".", (int)dlen, partial);
    const char *base = partial + dlen;
    size_t blen = strlen(base);
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    int rc = 0;
    for (struct dirent *e; rc == 0 && (e = readdir(d));) {
        const char *name = e->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..") || (name[0] == '.' && base[0] != '.') ||
            strncmp(name, base, blen) != 0)
            continue;
        char path[4096 + 256], full[4096 + 256];
        struct stat st;
        snprintf(path, sizeof path, "%s/%s", dir, name);
        int is_dir = stat(path, &st) == 0 && S_ISDIR(st.st_mode);
        snprintf(full, sizeof full, "%.*s%s", (int)dlen, partial, name);
        rc = push(out, n, full, strlen(full), is_dir ? "/" : "");
    }
    closedir(d);
    if (rc < 0) {
        free_items(*out, *n);
        *out = NULL;
        *n = 0;
        return -1;
    }
    sort_items(*out, *n);
    return 0;
}

static int complete_commands(const char *prefix, char ***out, size_t *n)
{
    size_t count, plen = strlen(prefix);
    const Command *t = commands_table(&count);
    for (size_t i = 0; i < count; i++)
        if (strncmp(t[i].name, prefix, plen) == 0 && push(out, n, t[i].name, strlen(t[i].name), "") < 0)
            return -1;
    sort_items(*out, *n);
    return 0;
}

static int complete_wiki(const char *prefix, char ***out, size_t *n)
{
    size_t plen = strlen(prefix);
    for (size_t i = 0; i < wiki_npages; i++) {
        const char *name = wiki_pages[i].name;
        if (strncmp(name, prefix, plen) == 0 && push(out, n, name, strlen(name), "") < 0)
            return -1;
    }
    sort_items(*out, *n);
    return 0;
}

static int complete_theme(const char *prefix, char ***out, size_t *n)
{
    size_t plen = strlen(prefix);
    for (size_t i = 0;; i++) {
        const Theme *t = theme_at(i);
        if (!t)
            break;
        if (strncmp(t->name, prefix, plen) == 0 && push(out, n, t->name, strlen(t->name), "") < 0)
            return -1;
    }
    sort_items(*out, *n);
    return 0;
}

static int complete_set(const char *prefix, char ***out, size_t *n)
{
    static const char *const opts[] = {
        "nu", "nonu", "rnu", "nornu", "wrap", "nowrap", "et", "noet", "ts=2", "ts=4", "ts=8",
    };
    size_t plen = strlen(prefix);
    for (size_t i = 0; i < sizeof opts / sizeof opts[0]; i++)
        if (strncmp(opts[i], prefix, plen) == 0 && push(out, n, opts[i], strlen(opts[i]), "") < 0)
            return -1;
    sort_items(*out, *n);
    return 0;
}

/* Leave only the folders (they end in '/'). */
static void keep_folders(char **items, size_t *n)
{
    size_t kept = 0;
    for (size_t i = 0; i < *n; i++) {
        if (items[i][strlen(items[i]) - 1] == '/')
            items[kept++] = items[i];
        else
            free(items[i]);
    }
    *n = kept;
}

/* What can follow the command cmd[0..len). 0, -1 (out of memory), or 1 if
 * its arguments cannot be completed. */
static int complete_args(SoapEditor *ed, const char *cmd, size_t len, const char *typed,
                         char ***out, size_t *n)
{
    char base[4096]; /* the window's folder, else where soap started */
    if (len == 4 && strncmp(cmd, "wiki", 4) == 0)
        return complete_wiki(typed, out, n);
    if (len == 5 && strncmp(cmd, "theme", 5) == 0)
        return complete_theme(typed, out, n);
    if (len == 3 && strncmp(cmd, "set", 3) == 0)
        return complete_set(typed, out, n);
    if (!complete_takes_path(cmd, len))
        return 1;
    int folders = len == 4 && strncmp(cmd, "vibe", 4) == 0, rc = 0;
    for (int second = 0; second < 2 && rc == 0 && *n == 0; second++) {
        if (!path_base(ed, second, base, sizeof base))
            continue;
        free(*out); /* empty: nothing was found in the first place */
        rc = complete_files(base, typed, out, n);
        if (folders)
            keep_folders(*out, n);
    }
    return rc;
}

/* ---- the prompt ------------------------------------------------------------ */

void complete_reset(SoapEditor *ed)
{
    Completion *c = &ed->comp;
    free_items(c->items, c->n);
    if (c->noted)
        ed->msg[0] = '\0';
    *c = (Completion){ 0 };
}

/* Replace the prompt from `start` on with text[0..len) + tail. */
static void set_word(SoapEditor *ed, size_t start, const char *text, size_t len, const char *tail)
{
    int n = snprintf(ed->prompt + start, sizeof ed->prompt - start, "%.*s%s", (int)len, text, tail);
    size_t end = start + (size_t)(n < 0 ? 0 : n);
    ed->prompt_len = end < sizeof ed->prompt ? end : sizeof ed->prompt - 1;
}

static void note(SoapEditor *ed, const char *text)
{
    snprintf(ed->msg, sizeof ed->msg, "%s", text);
    ed->msg_error = 1;
    ed->comp.noted = 1;
}

void complete_prompt(SoapEditor *ed, int dir)
{
    Completion *c = &ed->comp;
    if (ed->mode != MODE_COMMAND)
        return;
    if (c->cycling && c->n > 1) { /* step through the listed candidates */
        c->idx = dir > 0 ? (c->idx + 1) % c->n : (c->idx + c->n - 1) % c->n;
        set_word(ed, c->start, c->items[c->idx], strlen(c->items[c->idx]), "");
        return;
    }
    complete_reset(ed);
    const char *p = ed->prompt;
    size_t name = strcspn(p, " "), start = 0;
    int is_cmd = p[name] == '\0', rc;
    char **items = NULL;
    size_t n = 0;
    if (is_cmd) {
        rc = complete_commands(p, &items, &n);
    } else {
        size_t len = name && p[name - 1] == '!' ? name - 1 : name; /* :e! */
        start = name + strspn(p + name, " ");
        rc = complete_args(ed, p, len, p + start, &items, &n);
        if (rc > 0) {
            note(ed, "No completion for this command");
            return;
        }
    }
    if (rc < 0 || n == 0) {
        free_items(items, n);
        note(ed, rc < 0 ? "Out of memory" : "No match");
        return;
    }
    size_t typed = strlen(p + start), common = complete_common_prefix(items, n);
    if (n == 1) { /* the only match: fill it in */
        const char *it = items[0];
        size_t len = strlen(it);
        set_word(ed, start, it, len, is_cmd ? " " : "");
        free_items(items, n);
        return;
    }
    *c = (Completion){ .items = items, .n = n, .start = start };
    if (common > typed) { /* fill in what they all share; list them */
        set_word(ed, start, items[0], common, "");
        return;
    }
    c->cycling = 1; /* nothing more to share: Tab steps through them */
    c->idx = dir > 0 ? 0 : n - 1;
    set_word(ed, start, items[c->idx], strlen(items[c->idx]), "");
}
