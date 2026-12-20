/* editor_register.c — what p and gp paste. Yanks and deletes are kept apart:
 * p pastes the last yank (or what another program copied since), gp the last
 * delete, so a dd on the way never costs you what you yanked. See editor.h. */
#include "editor.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "editor_refresh.h"
#include "editor_term.h"

#define FLASH_MS 160 /* how long yanked text stays lit */

static void put(Register *r, char *text, size_t len, int linewise)
{
    free(r->text);
    *r = (Register){ text, len, linewise };
}

void editor_set_register(SoapEditor *ed, char *text, size_t len, int linewise)
{
    put(&ed->reg, text, len, linewise);
    ed->del_newer = 0;
}

void editor_deleted(SoapEditor *ed, char *text, size_t len, int linewise)
{
    put(&ed->del, text, len, linewise);
    ed->del_newer = 1;
}

void editor_yanked(SoapEditor *ed, char *text, size_t len, int linewise, Pos from, Pos to)
{
    const Buffer *b = editor_buf(ed);
    if (b && b->kind == BUF_TERM)
        editor_term_unwrap(ed, from.row, text, &len);
    editor_set_register(ed, text, len, linewise);
    if (ed->clip_copy)
        ed->clip_copy(ed, text, len);
    ed->flash.buf = b;
    ed->flash.edits = b ? b->edits : 0;
    ed->flash.from = from;
    ed->flash.to = to;
    ed->flash.linewise = linewise;
    ed->flash.until = now_ms() + FLASH_MS;
}

int editor_flash_timeout(const SoapEditor *ed, long long now)
{
    if (!ed->flash.buf)
        return -1;
    long long left = ed->flash.until - now;
    return left <= 0 ? 0 : left > INT_MAX ? INT_MAX : (int)left;
}

int editor_flash_tick(SoapEditor *ed, long long now)
{
    if (editor_flash_timeout(ed, now) != 0)
        return 0;
    ed->flash.buf = NULL;
    return 1;
}

int editor_lit(const SoapEditor *ed, Pos *start, Pos *end, int *linewise)
{
    const Buffer *b = editor_buf(ed);
    *linewise = editor_visual_linewise(ed);
    if (editor_visual_bounds(ed, start, end))
        return 1;
    if (!b || ed->flash.buf != b || ed->flash.edits != b->edits)
        return 0;
    *linewise = ed->flash.linewise;
    *start = ed->flash.from;
    *end = ed->flash.to; /* exclusive: the last byte before it */
    if (!*linewise && end->col)
        end->col--;
    else if (!*linewise && end->row)
        *end = (Pos){ end->row - 1, SIZE_MAX };
    return 1;
}

/* Did another program copy something since our last yank? Then that is what p
 * means. Whole lines (a line break at the end) are pasted as lines. */
static void take_clipboard(SoapEditor *ed)
{
    char *text = NULL;
    size_t len = 0, n = 0;
    if (!ed->clip_read || ed->clip_read(ed, &text, &len) < 0)
        return;
    for (size_t i = 0; i < len; i++) /* Windows line breaks */
        if (text[i] != '\r' || i + 1 == len || text[i + 1] != '\n')
            text[n++] = text[i];
    int lines = n > 1 && text[n - 1] == '\n';
    n -= (size_t)lines;
    text[n] = '\0';
    int ours = ed->reg.text && ed->reg.len == n && memcmp(ed->reg.text, text, n) == 0;
    if (ours || !n || memchr(text, '\0', n))
        free(text);
    else
        put(&ed->reg, text, n, lines);
}

const Register *editor_paste_source(SoapEditor *ed, int deleted)
{
    if (!deleted)
        take_clipboard(ed);
    const Register *r = deleted || !ed->reg.text ? &ed->del : &ed->reg;
    if (!r->text) {
        editor_error(ed, deleted ? "Nothing deleted yet" : "Nothing to paste");
        return NULL;
    }
    if (r == &ed->reg && ed->del_newer)
        editor_msg(ed, "Pasted your last yank  ·  gp pastes what you deleted");
    return r;
}
