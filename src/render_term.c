/* render_term.c — draw a terminal tab's screen (or its scrollback) in a pane. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "editor_term.h"
#include "editor.h"
#include "render.h"
#include "search.h"
#include "termpane.h"

/* ";38;5;N" or ";38;2;R;G;B" (base 48 for the background). */
static int color(char *s, size_t cap, int base, unsigned int c)
{
    if (c & VT_RGB)
        return snprintf(s, cap, ";%d;2;%u;%u;%u", base, c >> 16 & 255, c >> 8 & 255, c & 255);
    return snprintf(s, cap, ";%d;5;%u", base, c);
}

/* Switch to a cell's look: the theme's text colours, then the cell's own
 * attributes and palette colours (colours are dropped under NO_COLOR). */
static void style(ABuf *ab, const Theme *th, const VtCell *c)
{
    char s[96];
    int n = 0;
    ab_puts(ab, th->text);
    if (c->attr & VT_BOLD)
        n += snprintf(s + n, sizeof s - (size_t)n, ";1");
    if (c->attr & VT_UNDERLINE)
        n += snprintf(s + n, sizeof s - (size_t)n, ";4");
    if (c->attr & VT_REVERSE)
        n += snprintf(s + n, sizeof s - (size_t)n, ";7");
    if (th->color && (c->attr & VT_FG))
        n += color(s + n, sizeof s - (size_t)n, 38, c->fg);
    if (th->color && (c->attr & VT_BG))
        n += color(s + n, sizeof s - (size_t)n, 48, c->bg);
    if (n > 0) {
        ab_append(ab, "\x1b[", 2);
        ab_append(ab, s + 1, (size_t)n - 1);
        ab_append(ab, "m", 1);
    }
}

static int same_look(const VtCell *a, const VtCell *b)
{
    return a->attr == b->attr && (!(a->attr & VT_FG) || a->fg == b->fg) &&
           (!(a->attr & VT_BG) || a->bg == b->bg);
}

void render_term_row(const SoapEditor *ed, ABuf *ab, const TermPane *tp, int r, int w)
{
    const Theme *th = ed->theme;
    int len = 0, used = 0;
    const VtCell *row = r < tp->vt.rows ? vterm_view_row(&tp->vt, tp->back, r, &len) : NULL;
    const VtCell *prev = NULL;
    size_t byte = 0; /* offset in the text copy's line, for v / V selections */
    const char *pat = editor_search_pattern(ed);
    const Line *l = pat ? editor_term_line(ed, tp, r) : NULL;
    unsigned char *hits = l && l->len ? malloc(l->len) : NULL; /* freed below */
    if (hits)
        search_mark_line(l, pat, hits);
    ab_puts(ab, th->text);
    for (; row && used < len && used < w; used++) {
        const VtCell *c = &row[used];
        size_t n = c->ch[0] ? strnlen(c->ch, sizeof c->ch) : 1;
        if (editor_term_selected(ed, tp, r, byte)) {
            ab_puts(ab, th->visual);
            prev = NULL;
        } else if (hits && byte < l->len && hits[byte]) {
            ab_puts(ab, th->search);
            prev = NULL;
        } else if (!prev || !same_look(prev, c)) {
            style(ab, th, c);
            prev = c;
        }
        ab_append(ab, c->ch[0] ? c->ch : " ", n);
        byte += n;
    }
    free(hits);
    ab_puts(ab, th->text);
    ab_pad(ab, w - used);
}
