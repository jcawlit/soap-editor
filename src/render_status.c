/* render_status.c — the bottom two rows: the status bar (mode, file,
 * terminal title or count + cursor position) and the message / prompt line. */
#include "render.h"

#include <stdio.h>
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "complete.h"
#include "editor.h"
#include "keymap.h"
#include "termpane.h"

static const char *mode_label(const SoapEditor *ed, const char **color)
{
    const Theme *th = ed->theme;
    switch (ed->mode) {
    case MODE_INSERT: *color = th->mode_insert; return ed->replacing ? " REPLACE " : " INSERT ";
    case MODE_VISUAL: *color = th->mode_visual; return " VISUAL ";
    case MODE_VLINE:  *color = th->mode_visual; return " V-LINE ";
    case MODE_TREE:   *color = th->mode_tree;   return " TREE ";
    case MODE_TERM:   *color = th->mode_term;   return " TERM ";
    case MODE_TIPS:   *color = th->mode_command; return " TIPS ";
    case MODE_NEEDS:  *color = th->mode_command; return " NEEDS ";
    case MODE_FIND:   *color = th->mode_command; return " FIND ";
    case MODE_AI_APPROVE: *color = th->mode_command; return AI_APPROVE_LABEL;
    case MODE_COMMAND:
    case MODE_SEARCH: *color = th->mode_command; return " COMMAND ";
    default:          *color = th->mode_normal; return " NORMAL ";
    }
}

/* Status bar text for a terminal tab: title, scrollback position, how to leave. */
static void term_status(const SoapEditor *ed, const TermPane *tp, char *left, size_t lcap,
                        char *right, size_t rcap)
{
    char title[64], key[32];
    termpane_title(tp, title, sizeof title);
    snprintf(left, lcap, " %s", title);
    const Buffer *b = editor_buf(ed); /* NORMAL: the text copy */
    if (b && ed->mode != MODE_TERM)
        snprintf(right, rcap, "%s %zu/%zu ", tp->back ? " scrollback" : "", b->cur.row + 1,
                 b->nlines);
    else if (tp->back > 0)
        snprintf(right, rcap, " scrollback -%d ", tp->back);
    else if (ed->mode == MODE_TERM &&
             (keymap_label(ed, KM_TERM, "stop_typing", key, sizeof key) == 0 ||
              keymap_label(ed, KM_TERM, "term_leave", key, sizeof key) == 0))
        snprintf(right, rcap, " %s → NORMAL ", key);
}

/* A count and/or half-typed sequence, e.g. "10d", shown like Vim's showcmd. */
static void pending_keys(const SoapEditor *ed, char *out, size_t cap)
{
    size_t n = 0;
    out[0] = '\0';
    if (ed->mode == MODE_INSERT || ed->mode == MODE_TERM)
        return;
    static const char op_key[] = { 0, 'd', 'c', 'y' }; /* by OpKind */
    char buf[64];
    int w = snprintf(buf, sizeof buf, " ");
    if (ed->op_count)
        w += snprintf(buf + w, sizeof buf - (size_t)w, "%zu", ed->op_count);
    if (ed->op)
        w += snprintf(buf + w, sizeof buf - (size_t)w, "%c", op_key[ed->op]);
    if (ed->count)
        w += snprintf(buf + w, sizeof buf - (size_t)w, "%zu", ed->count);
    if (ed->await && ed->await_key > ' ' && ed->await_key < 127)
        w += snprintf(buf + w, sizeof buf - (size_t)w, "%c", ed->await_key);
    if (w > 1 || ed->npending)
        n = (size_t)snprintf(out, cap, "%s", buf) < cap ? strlen(buf) : 0;
    for (size_t i = 0; i < ed->npending && n + 1 < cap; i++)
        if (ed->pending[i] > ' ' && ed->pending[i] < 127)
            out[n++] = (char)ed->pending[i];
    if (n < cap)
        out[n] = '\0';
}

/* While completing in the ':' prompt, the status bar lists the candidates
 * (the current one highlighted), scrolled so it stays in view. */
static int draw_completions(const SoapEditor *ed, ABuf *ab, int screen_row)
{
    const Theme *th = ed->theme;
    const Completion *c = &ed->comp;
    int cols = ed->screen_cols;
    if (ed->mode != MODE_COMMAND || (c->n < 2 && !c->noted))
        return 0;
    ab_move(ab, screen_row, 1);
    if (c->n < 2) {
        ab_put_field(ab, th->msg_error, ed->msg, cols);
        return 1;
    }
    size_t first = 0; /* scroll right until the current item fits */
    for (;;) {
        int w = first ? 2 : 0;
        for (size_t i = first; i <= c->idx && i < c->n; i++)
            w += (int)strlen(complete_label(c->items[i])) + 2;
        if (w <= cols - 2 || first >= c->idx)
            break;
        first++;
    }
    int used = 0;
    ab_puts(ab, th->status);
    if (first)
        used += ab_put_clipped(ab, "< ", cols);
    for (size_t i = first; i < c->n && used < cols - 2; i++) {
        const char *label = complete_label(c->items[i]);
        if (used + (int)strlen(label) + 1 > cols - 2) {
            used += ab_put_clipped(ab, " >", cols - used);
            break;
        }
        ab_puts(ab, c->cycling && i == c->idx ? th->visual : th->status);
        used += ab_put_clipped(ab, " ", cols - used);
        used += ab_put_clipped(ab, label, cols - used);
        used += ab_put_clipped(ab, " ", cols - used);
        ab_puts(ab, th->status);
    }
    ab_pad(ab, cols - used);
    return 1;
}

/* The AI asks to run a command: all of it, or its start and "…". */
static void draw_command(const SoapEditor *ed, ABuf *ab, int screen_row)
{
    const char *color, *label = mode_label(ed, &color);
    int cols = ed->screen_cols, fits = ai_approve_fits(ed);
    ab_move(ab, screen_row, 1);
    ab_puts(ab, color);
    int used = ab_put_clipped(ab, label, cols);
    ab_puts(ab, ed->theme->status);
    used += ab_put_clipped(ab, " ", cols - used);
    used += ab_put_clipped(ab, ai_strbuf_str(&ed->ai->run.shown), cols - used - !fits);
    if (!fits)
        used += ab_put_clipped(ab, "…", cols - used);
    ab_pad(ab, cols - used);
}

void render_status(const SoapEditor *ed, ABuf *ab, int screen_row)
{
    if (ed->mode == MODE_AI_APPROVE) {
        draw_command(ed, ab, screen_row);
        return;
    }
    if (draw_completions(ed, ab, screen_row))
        return;
    const Theme *th = ed->theme;
    const Buffer *b = editor_buf(ed);
    int cols = ed->screen_cols;
    const char *color;
    const char *label = mode_label(ed, &color);
    char left[512], right[64] = "";
    snprintf(left, sizeof left, " %s%s", b ? editor_display_path(ed, b->path) : "[no file]",
             b && buffer_unsaved(b) ? " [+]" : "");
    const View *t = layout_view(&ed->layout);
    if (t && t->term)
        term_status(ed, t->term, left, sizeof left, right, sizeof right);
    else if (b) {
        size_t x = buffer_display_col(buffer_line(b, b->cur.row), b->cur.col, SOAP_TAB_WIDTH);
        char typed[32];
        pending_keys(ed, typed, sizeof typed);
        snprintf(right, sizeof right, "%s %zu:%zu ", typed, b->cur.row + 1, x + 1);
    }
    ab_move(ab, screen_row, 1);
    ab_puts(ab, color);
    int used = ab_put_clipped(ab, label, cols);
    int rw = (int)strlen(right), aw;
    char ai[320]; /* AI mode's part goes first when there is no room for all */
    ai_ui_status(ed, ai, sizeof ai);
    aw = utf8_columns(ai);
    if (used + utf8_columns(left) + 1 + aw + rw > cols)
        aw = 0;
    ab_puts(ab, th->status);
    used += ab_put_clipped(ab, left, cols - used - rw - aw);
    ab_pad(ab, cols - used - rw - aw);
    if (aw) {
        ab_put_clipped(ab, ai, aw);
        used = cols - rw;
    }
    if (cols - used >= rw)
        ab_puts(ab, right);
}

void render_message(const SoapEditor *ed, ABuf *ab, int screen_row)
{
    const Theme *th = ed->theme;
    ab_move(ab, screen_row, 1);
    if (editor_prompting(ed)) {
        ab_puts(ab, th->text);
        ab_append(ab, ed->mode == MODE_COMMAND ? ":" : ed->mode == MODE_FIND ? ">" : "/", 1);
        ab_pad(ab, ed->screen_cols - 1 - ab_put_clipped(ab, ed->prompt, ed->screen_cols - 1));
        return;
    }
    if (ed->mode == MODE_AI_APPROVE) {
        char keys[512];
        ai_approve_keys(ed, keys, sizeof keys);
        ab_put_field(ab, th->msg, keys, ed->screen_cols);
        return;
    }
    ab_put_field(ab, ed->msg_error ? th->msg_error : th->msg, ed->msg, ed->screen_cols);
}
