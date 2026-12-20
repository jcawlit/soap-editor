/* tips.c — :tips: finding the tips in the wiki page, and the popup's keys. */
#include "tips.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "commands.h"
#include "editor.h"
#include "term.h"
#include "wiki.h"

static int is_title(const char *line) { return strncmp(line, "## ", 3) == 0; }

/* The page's row where tip i starts; -1 if there is none. */
static long tip_row(size_t i)
{
    const WikiPage *p = wiki_find("tips");
    for (long r = 0; p && p->lines[r]; r++)
        if (is_title(p->lines[r]) && i-- == 0)
            return r;
    return -1;
}

size_t tips_count(void)
{
    size_t n = 0;
    while (tip_row(n) >= 0)
        n++;
    return n;
}

const char *tip_at(size_t i, const char *const **body, size_t *n)
{
    long row = tip_row(i);
    if (row < 0)
        return NULL;
    const char *const *l = wiki_find("tips")->lines + row;
    const char *title = *l++ + 3;
    while (*l && !**l)
        l++;
    *body = l;
    for (*n = 0; l[*n] && !is_title(l[*n]);)
        ++*n;
    while (*n && !*l[*n - 1])
        --*n;
    return title;
}

/* Does `line` contain `word`, in any case? */
static int contains(const char *line, const char *word)
{
    for (; *line; line++) {
        size_t k = 0;
        while (word[k] && tolower((unsigned char)line[k]) == tolower((unsigned char)word[k]))
            k++;
        if (!word[k])
            return 1;
    }
    return 0;
}

/* The tip about `word`: in a title, else in the text. tips_count() = none. */
static size_t tip_about(const char *word)
{
    size_t count = tips_count(), n;
    const char *const *body;
    for (size_t i = 0; i < count; i++)
        if (contains(tip_at(i, &body, &n), word))
            return i;
    for (size_t i = 0; i < count; i++) {
        tip_at(i, &body, &n);
        for (size_t k = 0; k < n; k++)
            if (contains(body[k], word))
                return i;
    }
    return count;
}

/* :tips [word]. Without one: the tip after the last one seen; the first time
 * some tip, so that every day starts with another. */
int cmd_tips(SoapEditor *ed, const CmdArgs *a)
{
    size_t count = tips_count(), at;
    if (!count)
        return -1;
    if (a->args[0]) {
        at = tip_about(a->args);
        if (at == count) {
            editor_error(ed, "No tip about \"%s\"  ·  :wiki %s searches the whole help", a->args,
                         a->args);
            return -1;
        }
    } else {
        at = ed->tips.seen ? ed->tips.at + 1 : (size_t)time(NULL);
    }
    ed->tips.at = at % count;
    ed->tips.seen = 1;
    popup_show(ed, MODE_TIPS);
    return 0;
}

void tips_popup(const SoapEditor *ed, Popup *p)
{
    const char *const *body;
    size_t n;
    const char *title = tip_at(ed->tips.at, &body, &n);
    snprintf(p->title, sizeof p->title, "%s", title ? title : "");
    snprintf(p->corner, sizeof p->corner, "%zu/%zu", ed->tips.at + 1, tips_count());
    p->footer = "n next   p back   Enter keep it open in a window   q close";
    for (size_t i = 0; title && i < n; i++)
        popup_add(p, POPUP_TEXT, body[i]);
}

/* Enter: the tip in a window, to keep in sight while trying it. */
static void keep_open(SoapEditor *ed)
{
    long row = tip_row(ed->tips.at);
    popup_close(ed);
    if (wiki_show(ed, "tips", row < 0 ? 0 : (size_t)row, 0) < 0)
        return;
    View *v = layout_view(&ed->layout);
    v->rowoff = v->buf->cur.row; /* the tip at the top, not its title at the bottom */
    v->partoff = 0;
}

void tips_key(SoapEditor *ed, int key)
{
    size_t count = tips_count();
    switch (key) {
    case 'n': case 'j': case 'l': case ' ': case KEY_RIGHT: case KEY_DOWN:
        ed->tips.at = (ed->tips.at + 1) % count;
        break;
    case 'p': case 'k': case 'h': case KEY_LEFT: case KEY_UP:
        ed->tips.at = (ed->tips.at + count - 1) % count;
        break;
    case KEY_ENTER:
        keep_open(ed);
        break;
    case 'q': case KEY_ESC: case CTRL_KEY('c'):
        popup_close(ed);
        break;
    default:
        break;
    }
}
