/* render_text.c — draw the body of a pane: buffer text with line numbers,
 * syntax colours and the visual selection. (render.c draws everything else.) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "editor.h"
#include "render.h"
#include "syntax.h"

typedef struct {
    Pos start, end;  /* inclusive */
    int linewise;
} Selection;

static int selected(const Selection *s, size_t row, size_t col)
{
    if (!s || row < s->start.row || row > s->end.row)
        return 0;
    if (s->linewise)
        return 1;
    Pos p = { row, col };
    return !pos_before(p, s->start) && !pos_before(s->end, p);
}

static const char *token_color(const Theme *th, int tok)
{
    switch (tok) {
    case TOK_KEYWORD: return th->syn_keyword;
    case TOK_TYPE:    return th->syn_type;
    case TOK_STRING:  return th->syn_string;
    case TOK_NUMBER:  return th->syn_number;
    case TOK_COMMENT: return th->syn_comment;
    case TOK_PREPROC: return th->syn_preproc;
    case TOK_HEADING: return th->syn_heading;
    case TOK_LINK:    return th->syn_link;
    case TOK_CODE:    return th->syn_code;
    case TOK_ADD:     return th->syn_add;
    case TOK_DEL:     return th->syn_del;
    default:          return th->text;
    }
}

/* One line of text from display column `coloff`, padded to `width`.
 * `toks` (may be NULL) holds a TokType per byte. */
static void draw_text(ABuf *ab, const Theme *th, const Line *l, size_t row, size_t coloff,
                      int width, const Selection *sel, const unsigned char *toks)
{
    size_t x = 0;
    int used = 0;
    const char *color = th->text;
    ab_puts(ab, color);
    for (size_t i = 0; i < l->len && used < width;) {
        size_t n = 1;
        while (i + n < l->len && utf8_cont(l->s[i + n]))
            n++;
        unsigned char c = (unsigned char)l->s[i];
        const char *want = selected(sel, row, i) ? th->visual
                           : toks                ? token_color(th, toks[i])
                                                 : th->text;
        if (want != color)
            ab_puts(ab, color = want);
        size_t cells = c == '\t' ? SOAP_TAB_WIDTH - x % SOAP_TAB_WIDTH : 1;
        for (size_t k = 0; k < cells && used < width; k++, x++) {
            if (x < coloff)
                continue;
            if (c == '\t')
                ab_append(ab, " ", 1);
            else if (c < 32 || c == 127)
                ab_append(ab, "?", 1);
            else
                ab_append(ab, l->s + i, n);
            used++;
        }
        i += n;
    }
    if (used < width && selected(sel, row, l->len) &&
        (sel->linewise || row < sel->end.row || l->len == 0)) {
        ab_puts(ab, th->visual); /* show that the line break is selected */
        ab_append(ab, " ", 1);
        used++;
    }
    ab_puts(ab, th->text);
    ab_pad(ab, width - used);
}

void render_buffer_row(const SoapEditor *ed, ABuf *ab, size_t pane, const View *t, int r,
                       int w)
{
    const Theme *th = ed->theme;
    const Buffer *b = t->buf;
    if (!b) {
        ab_put_field(ab, th->text, "", w);
        return;
    }
    size_t row = t->rowoff + (size_t)r;
    int gw = editor_gutter_width(b);
    if (gw > w)
        gw = w;
    if (row >= b->nlines) {
        ab_put_field(ab, th->eof_tilde, " ~", w);
        return;
    }
    char num[32];
    snprintf(num, sizeof num, " %*zu ", gw - 2, row + 1);
    const Workspace *ws = layout_ws(&ed->layout);
    int focused = pane == ws->active && !editor_sidebar_focused(ed);
    ab_puts(ab, focused && row == t->cur.row ? th->line_nr_cur : th->line_nr);
    ab_put_clipped(ab, num, gw);

    Selection sel;
    int has_sel = pane == ws->active && editor_visual_bounds(ed, &sel.start, &sel.end);
    sel.linewise = ed->mode == MODE_VLINE;

    const Line *l = &b->lines[row];
    unsigned char *toks = NULL; /* per-byte token types; freed below */
    if (b->syntax && row < b->hl_valid && l->len && (toks = malloc(l->len)))
        syntax_tokenize_line(b->syntax, l->s, l->len, l->in_comment, toks);
    draw_text(ab, th, l, row, t->coloff, w - gw, has_sel ? &sel : NULL, toks);
    free(toks);
}
