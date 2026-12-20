/* render_tips.c — the :tips popup, in the middle of the windows. */
#include <stdio.h>
#include <string.h>

#include "tips.h"

/* An indented line is "    keys   what they do": the keys stand out. */
static int draw_line(ABuf *ab, const Theme *th, const char *s, int w)
{
    char keys[128];
    const char *gap = strncmp(s, "    ", 4) == 0 ? strstr(s + 4, "   ") : s;
    if (!gap) /* nothing beside the keys */
        gap = s + strlen(s);
    snprintf(keys, sizeof keys, "%.*s", (int)(gap - s), s);
    ab_puts(ab, th->syn_heading);
    int used = ab_put_clipped(ab, keys, w);
    ab_puts(ab, th->text);
    return used + ab_put_clipped(ab, gap, w - used);
}

void render_tips_row(const SoapEditor *ed, ABuf *ab, int r, int body_rows, int screen_row)
{
    const Theme *th = ed->theme;
    const char *const *body;
    size_t n;
    const char *title = tip_at(ed->tips.at, &body, &n);
    /* title, blank, the lines, blank, keys, bottom edge */
    int h = (int)n + 5, top = body_rows > h ? (body_rows - h) / 2 : 0;
    int w = ed->screen_cols - 4 < TIPS_WIDTH + 2 ? ed->screen_cols - 4 : TIPS_WIDTH + 2;
    int left = (ed->screen_cols - w - 2) / 2 + 1, at = r - top, used = 0;
    char text[160];
    if (!title || at < 0 || at >= h)
        return;
    ab_move(ab, screen_row, left);
    if (at == 0) {
        snprintf(text, sizeof text, "  %s", title);
        ab_puts(ab, th->tab_active);
        used = ab_put_clipped(ab, text, w + 2);
        snprintf(text, sizeof text, "%zu/%zu ", ed->tips.at + 1, tips_count());
        int count = (int)strlen(text);
        if (used + count < w + 2) {
            ab_pad(ab, w + 2 - used - count);
            used = w + 2 - count + ab_put_clipped(ab, text, count);
        }
        ab_pad(ab, w + 2 - used);
        return;
    }
    ab_puts(ab, th->border_active);
    ab_puts(ab, at == h - 1 ? "└" : "│");
    if (at == h - 1) {
        for (int i = 0; i < w; i++)
            ab_puts(ab, "─");
        ab_puts(ab, "┘");
        return;
    }
    ab_puts(ab, th->text);
    ab_pad(ab, 1);
    if (at >= 2 && at < 2 + (int)n)
        used = draw_line(ab, th, body[at - 2], w - 1);
    if (at == h - 2) {
        ab_puts(ab, th->syn_quote);
        used = ab_put_clipped(ab, "n next   p back   Enter keep it open in a window   q close",
                              w - 1);
    }
    ab_puts(ab, th->text);
    ab_pad(ab, w - 1 - used);
    ab_puts(ab, th->border_active);
    ab_puts(ab, "│");
}
