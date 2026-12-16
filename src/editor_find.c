/* editor_find.c — the file finder. See editor_find.h. fuzzy.c scores the
 * paths, render_find.c draws the list. */
#include "editor_find.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "actions.h"
#include "editor.h"
#include "fuzzy.h"
#include "runner.h"

#define FILES_MAX 100000
#define LIST_ROWS 12

/* ---- the project's files -------------------------------------------------------------- */

static int add_file(Finder *f, const char *path)
{
    if (f->nfiles >= FILES_MAX)
        return -1;
    if (f->nfiles == f->cap) {
        size_t cap = f->cap ? f->cap * 2 : 256;
        char **p = realloc(f->files, cap * sizeof *p);
        if (!p)
            return -1;
        f->files = p;
        f->cap = cap;
    }
    if (!(f->files[f->nfiles] = strdup(path)))
        return -1;
    f->nfiles++;
    return 0;
}

/* What git tracks (less what was deleted), and new files it does not ignore.
 * 0 if it answered. */
static int list_git(Finder *f, const char *root)
{
    char *argv[] = { "git", "-c", "core.fsmonitor=false", "ls-files", "-z", "--cached", "--others",
                     "--exclude-standard", NULL };
    char *out = NULL, full[4096];
    size_t len = 0;
    int code = -1;
    struct stat st;
    if (runner_capture(argv, root, NULL, NULL, NULL, &out, &len, &code) < 0)
        return -1;
    for (size_t i = 0; code == 0 && i < len; i += strlen(out + i) + 1) {
        int n = snprintf(full, sizeof full, "%s/%s", root, out + i);
        if (n > 0 && (size_t)n < sizeof full && stat(full, &st) == 0 && S_ISREG(st.st_mode) &&
            !(f->nfiles && strcmp(f->files[f->nfiles - 1], out + i) == 0) && /* in a conflict */
            add_file(f, out + i) < 0)
            break;
    }
    free(out);
    return code == 0 ? 0 : -1;
}

static int skip_dir(const char *name)
{
    return strcmp(name, ".git") == 0 || strcmp(name, "node_modules") == 0 ||
           strcmp(name, "build") == 0 || strcmp(name, ".cache") == 0;
}

/* No git: walk the folders. `rel` is "" at the root. */
static void list_walk(Finder *f, const char *root, const char *rel, int depth)
{
    char full[4096], path[4096];
    struct stat st;
    snprintf(full, sizeof full, "%s/%s", root, rel);
    DIR *d = depth < 24 ? opendir(full) : NULL;
    if (!d)
        return;
    for (struct dirent *e; (e = readdir(d)) && f->nfiles < FILES_MAX;) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        int n = snprintf(path, sizeof path, "%s%s%s", rel, *rel ? "/" : "", e->d_name);
        int m = snprintf(full, sizeof full, "%s/%s", root, path);
        if (n < 0 || (size_t)n >= sizeof path || m < 0 || (size_t)m >= sizeof full ||
            lstat(full, &st) < 0)
            continue;
        if (S_ISDIR(st.st_mode) && !skip_dir(e->d_name))
            list_walk(f, root, path, depth + 1);
        else if (S_ISREG(st.st_mode) && add_file(f, path) < 0)
            break;
    }
    closedir(d);
}

/* ---- matching --------------------------------------------------------------------------- */

static int better(const Finder *f, const FindHit *a, const FindHit *b)
{
    if (a->score != b->score)
        return a->score > b->score;
    return strcmp(f->files[a->file], f->files[b->file]) < 0;
}

void find_update(SoapEditor *ed)
{
    Finder *f = &ed->find;
    f->nhits = f->total = f->sel = 0;
    for (size_t i = 0; i < f->nfiles; i++) {
        FindHit h = { i, fuzzy_score(ed->prompt, f->files[i], NULL) };
        if (h.score < 0)
            continue;
        f->total++;
        size_t at = f->nhits; /* keep the best few, in order */
        while (at > 0 && better(f, &h, &f->hits[at - 1]))
            at--;
        if (at == FIND_HITS_MAX)
            continue;
        size_t last = f->nhits < FIND_HITS_MAX ? f->nhits++ : FIND_HITS_MAX - 1;
        memmove(&f->hits[at + 1], &f->hits[at], (last - at) * sizeof *f->hits);
        f->hits[at] = h;
    }
}

void find_move(SoapEditor *ed, long delta)
{
    Finder *f = &ed->find;
    if (f->nhits)
        f->sel = (f->sel + f->nhits + (size_t)(delta % (long)f->nhits)) % f->nhits;
}

int find_rows(const SoapEditor *ed, int body_rows)
{
    if (ed->mode != MODE_FIND)
        return 0;
    int most = body_rows * 2 / 3;
    return most < LIST_ROWS + 1 ? most : LIST_ROWS + 1; /* + its title */
}

/* ---- opening and closing ------------------------------------------------------------------ */

void find_close(SoapEditor *ed)
{
    for (size_t i = 0; i < ed->find.nfiles; i++)
        free(ed->find.files[i]);
    free(ed->find.files);
    ed->find = (Finder){ 0 };
}

int find_open(SoapEditor *ed, const char *query)
{
    const char *root = ed->tree.root.path;
    find_close(ed);
    if (list_git(&ed->find, root) < 0) {
        find_close(ed);
        list_walk(&ed->find, root, "", 0);
    }
    if (!ed->find.nfiles) {
        editor_msg(ed, "No files in %s", root);
        return -1;
    }
    act_open_prompt(ed, MODE_FIND);
    snprintf(ed->prompt, sizeof ed->prompt, "%s", query);
    ed->prompt_len = strlen(ed->prompt);
    find_update(ed);
    return 0;
}

void act_find_file(SoapEditor *ed) { find_open(ed, ""); }
void act_find_next(SoapEditor *ed) { find_move(ed, 1); }
void act_find_prev(SoapEditor *ed) { find_move(ed, -1); }

static void open_selected(SoapEditor *ed, int split, SplitDir dir)
{
    const Finder *f = &ed->find;
    char path[4096];
    if (!f->nhits)
        return; /* stay: change what is typed */
    int n = snprintf(path, sizeof path, "%s/%s", ed->tree.root.path,
                     f->files[f->hits[f->sel].file]);
    find_close(ed);
    editor_set_mode(ed, MODE_NORMAL);
    if (n < 0 || (size_t)n >= sizeof path)
        return;
    if (split && layout_split(&ed->layout, dir) < 0)
        editor_error(ed, "%d windows is the most: :q one first", LAYOUT_MAX_PANES);
    else
        editor_open(ed, path, 0); /* on failure the message says why */
}

void act_find_open(SoapEditor *ed)   { open_selected(ed, 0, SPLIT_RIGHT); }
void act_find_vsplit(SoapEditor *ed) { open_selected(ed, 1, SPLIT_RIGHT); }
void act_find_hsplit(SoapEditor *ed) { open_selected(ed, 1, SPLIT_BELOW); }
