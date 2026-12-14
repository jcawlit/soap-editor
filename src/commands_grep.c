/* commands_grep.c — :grep text: search every file under the sidebar's root.
 *
 * Built in (no grep needed) and literal, like '/'. Results go to the
 * *output* window as "path:line:col: text", so Enter on one jumps there,
 * exactly like :make errors. Skipped: dot folders (.git), build/,
 * node_modules/, binary files (a NUL byte) and files over 4 MiB.
 */
#include "commands.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "editor.h"
#include "runner.h"

#define GREP_FILE_MAX (4u << 20)
#define GREP_HITS_MAX 5000

typedef struct {
    const char *pat;
    size_t plen;
    char *out;           /* the result text, growing */
    size_t len, cap;
    size_t hits, files;
    int oom;
} Grep;

static void add(Grep *g, const char *s, size_t n)
{
    if (g->oom)
        return;
    if (g->len + n + 1 > g->cap) {
        size_t cap = g->cap ? g->cap : 4096;
        while (g->len + n + 1 > cap)
            cap *= 2;
        char *p = realloc(g->out, cap);
        if (!p) {
            g->oom = 1;
            return;
        }
        g->out = p;
        g->cap = cap;
    }
    memcpy(g->out + g->len, s, n);
    g->len += n;
    g->out[g->len] = '\0';
}

/* Whole small file, or NULL if it is big, binary or unreadable. */
static char *slurp(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    char *s = malloc(GREP_FILE_MAX + 1); /* the caller frees it */
    size_t n = s ? fread(s, 1, GREP_FILE_MAX + 1, f) : 0;
    fclose(f);
    if (!s || n > GREP_FILE_MAX || memchr(s, '\0', n)) {
        free(s);
        return NULL;
    }
    *len = n;
    return s;
}

static void grep_file(Grep *g, const char *path, const char *shown)
{
    size_t len, row = 1;
    char *text = slurp(path, &len);
    if (!text)
        return;
    size_t before = g->hits;
    for (size_t i = 0; i < len && g->hits < GREP_HITS_MAX; row++) {
        const char *nl = memchr(text + i, '\n', len - i);
        size_t end = nl ? (size_t)(nl - text) : len;
        for (size_t c = i; c + g->plen <= end; c++) {
            if (memcmp(text + c, g->pat, g->plen) != 0)
                continue;
            char head[4200];
            int h = snprintf(head, sizeof head, "%s:%zu:%zu: ", shown, row, c - i + 1);
            add(g, head, (size_t)h < sizeof head ? (size_t)h : sizeof head - 1);
            size_t show = end - i > 300 ? 300 : end - i; /* very long lines are cut */
            add(g, text + i, show);
            add(g, "\n", 1);
            g->hits++;
            break; /* one result per line */
        }
        i = end + 1;
    }
    g->files += g->hits > before;
    free(text);
}

static int skip_dir(const char *name)
{
    return name[0] == '.' || strcmp(name, "build") == 0 || strcmp(name, "node_modules") == 0;
}

/* `dir` is absolute; `rel` is how results show it ("" at the root). */
static void walk(Grep *g, const char *dir, const char *rel, int depth)
{
    DIR *d = opendir(dir);
    if (!d || depth > 32) {
        if (d)
            closedir(d);
        return;
    }
    char **names = NULL; /* sorted, so results come out in a stable order */
    size_t n = 0, cap = 0;
    for (struct dirent *e; (e = readdir(d));) {
        if (e->d_name[0] == '.')
            continue;
        if (n == cap) {
            cap = cap ? cap * 2 : 32;
            char **p = realloc(names, cap * sizeof *p);
            if (!p)
                break;
            names = p;
        }
        if ((names[n] = strdup(e->d_name)))
            n++;
    }
    closedir(d);
    for (size_t i = 1; i < n; i++) /* insertion sort: folders are small */
        for (size_t k = i; k > 0 && strcmp(names[k - 1], names[k]) > 0; k--) {
            char *t = names[k];
            names[k] = names[k - 1];
            names[k - 1] = t;
        }
    for (size_t i = 0; i < n; i++) {
        char full[4096], shown[4096];
        struct stat st;
        snprintf(full, sizeof full, "%s/%s", dir, names[i]);
        snprintf(shown, sizeof shown, "%s%s%s", rel, *rel ? "/" : "", names[i]);
        if (g->hits < GREP_HITS_MAX && lstat(full, &st) == 0) {
            if (S_ISDIR(st.st_mode) && !skip_dir(names[i]))
                walk(g, full, shown, depth + 1);
            else if (S_ISREG(st.st_mode))
                grep_file(g, full, shown);
        }
        free(names[i]);
    }
    free(names);
}

int cmd_grep(SoapEditor *ed, const CmdArgs *a)
{
    char pat[SOAP_PROMPT_MAX];
    size_t n = strlen(a->args);
    while (n && a->args[n - 1] == ' ')
        n--;
    if (n == 0) {
        editor_error(ed, "Usage: :grep text  (searches every file under the sidebar folder)");
        return -1;
    }
    snprintf(pat, sizeof pat, "%.*s", (int)n, a->args);
    Grep g = { .pat = pat, .plen = strlen(pat) };
    char head[SOAP_PROMPT_MAX + 32];
    int h = snprintf(head, sizeof head, "grep %s\n", pat);
    add(&g, head, (size_t)h);
    walk(&g, ed->tree.root.path, "", 0);
    char foot[96];
    h = snprintf(foot, sizeof foot, "[%zu match%s in %zu file%s%s]", g.hits,
                 g.hits == 1 ? "" : "es", g.files, g.files == 1 ? "" : "s",
                 g.hits >= GREP_HITS_MAX ? ", stopped early" : "");
    add(&g, foot, (size_t)h);
    if (g.oom) {
        free(g.out);
        editor_error(ed, "Out of memory");
        return -1;
    }
    Buffer *b = editor_scratch(ed, BUF_OUTPUT, "*output* [grep]", g.out, g.len,
                               ed->tree.root.path);
    free(g.out);
    if (!b)
        return -1;
    b->cur = (Pos){ g.hits ? 1 : 0, 0 };
    layout_sync(&ed->layout);
    editor_set_mode(ed, MODE_NORMAL);
    if (g.hits)
        editor_msg(ed, "%zu match%s  ·  Enter jumps, Ctrl+o comes back, q closes", g.hits,
                   g.hits == 1 ? "" : "es");
    else
        editor_error(ed, "No match for %s", pat);
    return 0;
}
