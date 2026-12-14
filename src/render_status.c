/* render_status.c — the bottom two rows: the status bar (mode, file,
 * terminal title or count + cursor position) and the message / prompt line. */
#include "render.h"

#include <stdio.h>
#include <string.h>

#include "editor.h"
#include "keymap.h"
#include "termpane.h"

static const char *mode_label(const SoapEditor *ed, const char **color)
{
    const Theme *th = ed->theme;
    switch (ed->mode) {
    case MODE_INSERT: *color = th->mode_insert; return " INSERT ";
    case MODE_VISUAL: *color = th->mode_visual; return " VISUAL ";
    case MODE_VLINE:  *color = th->mode_visual; return " V-LINE ";
    case MODE_TREE:   *color = th->mode_tree;   return " TREE ";
    case MODE_TERM:   *color = th->mode_term;   return " TERM ";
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
    if (tp->back > 0)
        snprintf(right, rcap, " scrollback -%d ", tp->back);
    else if (ed->mode == MODE_TERM &&
             keymap_key_for(ed, KM_TERM, "term_leave", key, sizeof key) == 0)
        snprintf(right, rcap, " %s → NORMAL ", key);
}

/* A count and/or half-typed sequence, e.g. "10d", shown like Vim's showcmd. */
static void pending_keys(const SoapEditor *ed, char *out, size_t cap)
{
    size_t n = 0;
    out[0] = '\0';
    if (ed->mode == MODE_INSERT || ed->mode == MODE_TERM)
        return;
    if (ed->count)
        n = (size_t)snprintf(out, cap, " %zu", ed->count);
    else if (ed->npending && cap > 1)
        out[n++] = ' ';
    for (size_t i = 0; i < ed->npending && n + 1 < cap; i++)
        if (ed->pending[i] > ' ' && ed->pending[i] < 127)
            out[n++] = (char)ed->pending[i];
    if (n < cap)
        out[n] = '\0';
}

void render_status(const SoapEditor *ed, ABuf *ab, int screen_row)
{
    const Theme *th = ed->theme;
    const Buffer *b = editor_buf(ed);
    int cols = ed->screen_cols;
    const char *color;
    const char *label = mode_label(ed, &color);
    char left[512], right[64] = "";
    snprintf(left, sizeof left, " %s%s", b ? editor_display_path(ed, b->path) : "[no file]",
             b && b->dirty ? " [+]" : "");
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
    int rw = (int)strlen(right);
    ab_puts(ab, th->status);
    used += ab_put_clipped(ab, left, cols - used - rw);
    ab_pad(ab, cols - used - rw);
    if (cols - used >= rw)
        ab_puts(ab, right);
}

void render_message(const SoapEditor *ed, ABuf *ab, int screen_row)
{
    const Theme *th = ed->theme;
    ab_move(ab, screen_row, 1);
    if (ed->mode == MODE_COMMAND || ed->mode == MODE_SEARCH) {
        ab_puts(ab, th->text);
        ab_append(ab, ed->mode == MODE_COMMAND ? ":" : "/", 1);
        ab_pad(ab, ed->screen_cols - 1 - ab_put_clipped(ab, ed->prompt, ed->screen_cols - 1));
        return;
    }
    ab_put_field(ab, ed->msg_error ? th->msg_error : th->msg, ed->msg, ed->screen_cols);
}
