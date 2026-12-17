/* editor_find.c — the file finder. See editor_find.h. project.c lists the
 * files, fuzzy.c scores the paths, render_find.c draws the list. */
#include "editor_find.h"

#include <stdio.h>
#include <string.h>

#include "actions.h"
#include "editor.h"
#include "fuzzy.h"

#define LIST_ROWS 12

/* ---- matching --------------------------------------------------------------------------- */

static int better(const Finder *f, const FindHit *a, const FindHit *b)
{
    if (a->score != b->score)
        return a->score > b->score;
    return strcmp(f->files.path[a->file], f->files.path[b->file]) < 0;
}

void find_update(SoapEditor *ed)
{
    Finder *f = &ed->find;
    f->nhits = f->total = f->sel = 0;
    for (size_t i = 0; i < f->files.n; i++) {
        FindHit h = { i, fuzzy_score(ed->prompt, f->files.path[i], NULL) };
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
    project_free(&ed->find.files);
    ed->find = (Finder){ 0 };
}

int find_open(SoapEditor *ed, const char *query)
{
    const char *root = ed->tree.root.path;
    find_close(ed);
    project_list(&ed->find.files, root);
    if (!ed->find.files.n) {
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
                     f->files.path[f->hits[f->sel].file]);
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
