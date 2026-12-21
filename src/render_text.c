/* render_text.c — draw the body of a pane: buffer text with line numbers,
 * syntax colours and the visual selection. (render.c draws everything else.) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "editor.h"
#include "grep.h"
#include "linediff.h"
#include "render.h"
#include "search.h"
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
    case TOK_BOLD:    return th->syn_bold;
    case TOK_ITALIC:  return th->syn_italic;
    case TOK_QUOTE:   return th->syn_quote;
    default:          return th->text;
    }
}

/* The part of a line one screen row shows, and how to colour it. */
typedef struct {
    const Line *line;
    size_t row;
    size_t from, to;            /* bytes; from 0 to the end unless it is wrapped */
    size_t coloff;              /* display columns scrolled off to the left */
    size_t tab_width;           /* display width of '\t' */
    int indent;                 /* blank columns before a wrapped part */
    const Selection *sel;       /* each may be NULL */
    const unsigned char *toks;  /* a TokType per byte */
    const unsigned char *hits;  /* 1 = matches the search */
} TextRow;

/* Draw it, padded to `width`. */
static void draw_text(ABuf *ab, const Theme *th, const TextRow *t, int width)
{
    const Line *l = t->line;
    size_t x = (size_t)t->indent;
    int used = t->indent < width ? t->indent : width;
    const char *color = th->text;
    ab_puts(ab, color);
    ab_pad(ab, used);
    for (size_t i = t->from; i < t->to && used < width;) {
        size_t n = 1;
        while (i + n < l->len && utf8_cont(l->s[i + n]))
            n++;
        unsigned char c = (unsigned char)l->s[i];
        const char *want = selected(t->sel, t->row, i) ? th->visual
                           : t->hits && t->hits[i]     ? th->search
                           : t->toks                   ? token_color(th, t->toks[i])
                                                       : th->text;
        if (want != color)
            ab_puts(ab, color = want);
        size_t cells = c == '\t' ? t->tab_width - x % t->tab_width : 1;
        for (size_t k = 0; k < cells && used < width; k++, x++) {
            if (x < t->coloff)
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
    if (used < width && t->to == l->len && selected(t->sel, t->row, l->len) &&
        (t->sel->linewise || t->row < t->sel->end.row || l->len == 0)) {
        ab_puts(ab, th->visual); /* show that the line break is selected */
        ab_append(ab, " ", 1);
        used++;
    }
    ab_puts(ab, th->text);
    ab_pad(ab, width - used);
}

void render_buffer_row(const SoapEditor *ed, ABuf *ab, size_t pane, const View *t,
                       WrapPos *at, int w)
{
    const Theme *th = ed->theme;
    const Buffer *b = t->buf;
    if (!b) {
        ab_put_field(ab, th->text, "", w);
        return;
    }
    size_t row = at->row;
    int gw = editor_gutter_w(ed, b);
    if (gw > w)
        gw = w;
    if (row >= b->nlines) {
        ab_put_field(ab, th->eof_tilde, gw > 1 ? " ~" : "", w);
        return;
    }
    const Workspace *ws = layout_ws(&ed->layout);
    int focused = pane == ws->active && !editor_sidebar_focused(ed);
    char num[32];
    if (b->query) /* the result in question, also while the focus is elsewhere */
        snprintf(num, sizeof num, "%s", row == t->cur.row ? "▸" : " ");
    else if (at->start || gw < 3) /* the line goes on, or this window has no numbers */
        snprintf(num, sizeof num, "%*s", gw, "");
    else {
        size_t disp = (focused && ed->opts.relnum && row != t->cur.row)
                          ? (row > t->cur.row ? row - t->cur.row : t->cur.row - row)
                          : row + 1;
        int pad = gw - 2;
        if (pad > 20)
            pad = 20;
        snprintf(num, sizeof num, " %*zu ", pad, disp);
    }
    ab_puts(ab, (focused || b->kind == BUF_OUTPUT) && row == t->cur.row ? th->line_nr_cur : th->line_nr);
    int mark = row < b->nmarks ? b->marks[row] : LINE_SAME;
    int put = ab_put_clipped(ab, num, mark && gw > 1 ? gw - 1 : gw);
    if (b->query)
        ab_pad(ab, gw - put);
    if (mark && gw > 1) { /* changed since the commit: in the gap before the text */
        ab_puts(ab, mark == LINE_ADDED ? th->syn_add : mark == LINE_CHANGED ? th->syn_changed
                                                                            : th->syn_del);
        ab_puts(ab, mark == LINE_GONE_BELOW ? "▁" : mark == LINE_GONE_ABOVE ? "▔" : "▎");
    }

    Selection sel;
    int has_sel = pane == ws->active && editor_lit(ed, &sel.start, &sel.end, &sel.linewise);

    const Line *l = &b->lines[row];
    unsigned char *toks = NULL; /* per-byte token types; freed below */
    if (b->syntax && row < b->hl_valid && l->len && (toks = malloc(l->len)))
        syntax_tokenize_line(b->syntax, l->s, l->len, l->in_comment, toks);
    const char *pat = editor_search_pattern(ed);
    /* 1 = matches; freed below */
    unsigned char *hits = (pat || b->query) && l->len ? calloc(1, l->len) : NULL;
    if (hits && pat)
        search_mark_line(l, pat, hits);
    if (hits && b->query)
        grep_mark_row(b->query, l->s, l->len, hits);
    int width = w - gw, wraps = editor_wraps_buf(ed, b);
    TextRow part = { .line = l, .row = row, .from = at->start, .to = l->len,
                     .coloff = t->coloff, .tab_width = editor_tab_width(ed, b),
                     .sel = has_sel ? &sel : NULL, .toks = toks,
                     .hits = hits };
    if (wraps) {
        part.to = wrap_next(l, at->start, width);
        part.indent = wrap_indent(l, at->start, width);
    }
    draw_text(ab, th, &part, width);
    *at = part.to < l->len ? (WrapPos){ row, part.to } : (WrapPos){ row + 1, 0 };
    free(hits);
    free(toks);
}
