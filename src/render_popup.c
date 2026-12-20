/* render_popup.c — the box that :tips and :needs show their lines in. */
#include "popup.h"

#include <stdio.h>
#include <string.h>

#include "editor.h"

void popup_show(SoapEditor *ed, Mode m)
{
    ed->popup_back = ed->mode;
    editor_set_mode(ed, m);
}

void popup_close(SoapEditor *ed) { editor_set_mode(ed, ed->popup_back); }

void popup_add(Popup *p, PopupStyle style, const char *text)
{
    if (p->n == POPUP_LINES)
        return;
    snprintf(p->line[p->n].text, sizeof p->line[p->n].text, "%s", text);
    p->line[p->n++].style = style;
}

/* An indented line is "    keys   what they do": the keys stand out. */
static int draw_text(ABuf *ab, const Theme *th, const char *s, int w)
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

static void draw_title(ABuf *ab, const Theme *th, const Popup *p, int w)
{
    char text[128];
    snprintf(text, sizeof text, "  %s", p->title);
    ab_puts(ab, th->tab_active);
    int used = ab_put_clipped(ab, text, w);
    snprintf(text, sizeof text, "%s ", p->corner);
    int corner = (int)utf8_columns(text);
    if (p->corner[0] && used + corner < w) {
        ab_pad(ab, w - used - corner);
        used = w - corner + ab_put_clipped(ab, text, corner);
    }
    ab_pad(ab, w - used);
}

void render_popup_row(const SoapEditor *ed, ABuf *ab, const Popup *p, int r, int body_rows,
                      int screen_row)
{
    const Theme *th = ed->theme;
    /* title, blank, the lines, blank, keys, bottom edge */
    int h = (int)p->n + 5, top = body_rows > h ? (body_rows - h) / 2 : 0;
    int w = ed->screen_cols - 4 < POPUP_WIDTH + 2 ? ed->screen_cols - 4 : POPUP_WIDTH + 2;
    int at = r - top, used = 0;
    if (at < 0 || at >= h)
        return;
    ab_move(ab, screen_row, (ed->screen_cols - w - 2) / 2 + 1);
    if (at == 0) {
        draw_title(ab, th, p, w + 2);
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
    if (at >= 2 && at < 2 + (int)p->n) {
        const char *s = p->line[at - 2].text;
        PopupStyle style = p->line[at - 2].style;
        if (style != POPUP_TEXT)
            ab_puts(ab, style == POPUP_SELECTED ? th->tree_sel : th->syn_quote);
        used = style == POPUP_TEXT ? draw_text(ab, th, s, w - 1) : ab_put_clipped(ab, s, w - 1);
        if (style == POPUP_SELECTED) { /* lit across the whole box */
            ab_pad(ab, w - 1 - used);
            used = w - 1;
        }
    } else if (at == h - 2) {
        ab_puts(ab, th->syn_quote);
        used = ab_put_clipped(ab, p->footer, w - 1);
    }
    ab_puts(ab, th->text);
    ab_pad(ab, w - 1 - used);
    ab_puts(ab, th->border_active);
    ab_puts(ab, "│");
}
