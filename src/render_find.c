/* render_find.c — the file finder's list, over the bottom of the windows. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fuzzy.h"
#include "render.h"

static void draw_title(const SoapEditor *ed, ABuf *ab, int w)
{
    char title[128];
    snprintf(title, sizeof title, " Find a file   %zu of %zu   ", ed->find.total, ed->find.files.n);
    ab_puts(ab, ed->theme->tab_active);
    int used = ab_put_clipped(ab, title, w);
    used += ab_put_clipped(ab, "Enter open  Ctrl+v right  Ctrl+s below  Esc cancel", w - used);
    ab_pad(ab, w - used);
}

/* Row r of the list; row 0 is its title. */
void render_find_row(const SoapEditor *ed, ABuf *ab, int r, int rows, int w)
{
    const Theme *th = ed->theme;
    const Finder *f = &ed->find;
    if (r == 0) {
        draw_title(ed, ab, w);
        return;
    }
    size_t shown = rows > 1 ? (size_t)rows - 1 : 1;
    size_t top = f->sel >= shown ? f->sel - shown + 1 : 0, i = top + (size_t)r - 1;
    if (i >= f->nhits) {
        ab_put_field(ab, th->sidebar, r == 1 ? "   No file matches" : "", w);
        return;
    }
    const char *path = f->files.path[f->hits[i].file];
    const char *color = i == f->sel ? th->tree_sel : th->sidebar;
    const char *lit = i == f->sel ? th->find_match_sel : th->find_match;
    size_t len = strlen(path);
    unsigned char *hits = malloc(len + 1); /* freed below */
    if (hits)
        fuzzy_score(ed->prompt, path, hits);
    ab_puts(ab, color);
    int used = ab_put_clipped(ab, i == f->sel ? " ▸ " : "   ", w);
    for (size_t k = 0; k < len;) { /* matched letters stand out */
        size_t n = 1;
        while (k + n < len && (utf8_cont(path[k + n]) || (hits && hits[k + n] == hits[k])))
            n++;
        char part[256];
        n = n < sizeof part ? n : sizeof part - 1;
        snprintf(part, sizeof part, "%.*s", (int)n, path + k);
        ab_puts(ab, hits && hits[k] ? lit : color);
        used += ab_put_clipped(ab, part, w - used);
        k += n;
    }
    free(hits);
    ab_puts(ab, color);
    ab_pad(ab, w - used);
}
