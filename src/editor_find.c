/* editor_find.c — the file finder. See editor_find.h. project.c lists the
 * files, fuzzy.c scores the paths, render_find.c draws the list. */
#include "editor_find.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "editor.h"
#include "fuzzy.h"
#include "vibe.h"

#define LIST_ROWS 12

/* ---- matching --------------------------------------------------------------------------- */

static int better(const FindHit *a, const FindHit *b)
{
    if (a->score != b->score)
        return a->score > b->score;
    return a->file < b->file; /* the list is sorted: by name, or docs by age */
}

void find_update(SoapEditor *ed)
{
    Finder *f = &ed->find;
    f->nhits = f->total = f->sel = 0;
    for (size_t i = 0; i < f->files.n; i++) {
        int by_age = f->docs && !ed->prompt[0]; /* nothing typed: as they are listed */
        FindHit h = { i, by_age ? 0 : fuzzy_score(ed->prompt, f->files.path[i], NULL) };
        if (h.score < 0)
            continue;
        f->total++;
        size_t at = f->nhits; /* keep the best few, in order */
        while (at > 0 && better(&h, &f->hits[at - 1]))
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
    project_free(&ed->find.files);
    ed->find = (Finder){ 0 };
}

/* Keep only the Markdown files, the one changed last first. */
static void only_docs(ProjectFiles *files, const char *root)
{
    size_t n = 0;
    long long *at = calloc(files->n ? files->n : 1, sizeof *at); /* freed below */
    for (size_t i = 0; i < files->n; i++) {
        char *name = files->path[i], full[4096];
        if (!at || !doc_name(name) ||
            snprintf(full, sizeof full, "%s/%s", root, name) >= (int)sizeof full) {
            free(name);
            continue;
        }
        long long t = doc_changed(full);
        size_t to = n++;
        for (; to > 0 && at[to - 1] < t; to--) {
            files->path[to] = files->path[to - 1];
            at[to] = at[to - 1];
        }
        files->path[to] = name;
        at[to] = t;
    }
    files->n = n;
    free(at);
}

static int open_list(SoapEditor *ed, const char *query, int docs)
{
    const char *root = ed->tree.root.path;
    find_close(ed);
    project_list(&ed->find.files, root);
    if (docs)
        only_docs(&ed->find.files, root);
    if (!ed->find.files.n) {
        find_close(ed);
        editor_msg(ed, "No %s in %s", docs ? "Markdown files" : "files", root);
        return -1;
    }
    ed->find.docs = docs;
    act_open_prompt(ed, MODE_FIND);
    snprintf(ed->prompt, sizeof ed->prompt, "%s", query);
    ed->prompt_len = strlen(ed->prompt);
    find_update(ed);
    return 0;
}

int find_open(SoapEditor *ed, const char *query) { return open_list(ed, query, 0); }
int find_open_docs(SoapEditor *ed) { return open_list(ed, "", 1); }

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
                     f->files.path[f->hits[f->sel].file]);
    int docs = f->docs;
    View *v = layout_view(&ed->layout);
    if (v && ed->prompt_return == MODE_TERM)
        v->typing = 1; /* coming back to the terminal, you type on */
    find_close(ed);
    editor_set_mode(ed, MODE_NORMAL);
    if (docs && !split)
        vibe_focus_docs(ed);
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
