/* actions_search.c — /, ?, *, #, n and N: matches are shown while you type,
 * and Esc goes back to where you were. */
#include "actions.h"

#include <string.h>

#include "editor.h"
#include "jumps.h"
#include "motion.h"
#include "search.h"

static void search(SoapEditor *ed, int forward)
{
    Buffer *b = editor_buf(ed);
    if (!b)
        return;
    if (!ed->last_search[0]) {
        editor_error(ed, "No previous search");
        return;
    }
    Pos at;
    ed->search_on = 1;
    int r = search_next(b, ed->last_search, b->cur, forward, &at);
    if (r == SEARCH_NOT_FOUND) {
        editor_error(ed, "Pattern not found: %s", ed->last_search);
        return;
    }
    jumps_record(ed);
    b->cur = at;
    if (r == SEARCH_WRAPPED)
        editor_msg(ed, "search hit %s, continuing at %s", forward ? "BOTTOM" : "TOP",
                   forward ? "TOP" : "BOTTOM");
    else
        editor_msg(ed, "%c%s", forward ? '/' : '?', ed->last_search);
}

void act_search_next(SoapEditor *ed) { search(ed, !ed->search_back); }
void act_search_prev(SoapEditor *ed) { search(ed, ed->search_back); }

static void open_search(SoapEditor *ed, int backward)
{
    const Buffer *b = editor_buf(ed);
    const View *v = layout_view(&ed->layout);
    if (!b)
        return;
    ed->search_back = backward;
    ed->search_from.cur = b->cur;
    ed->search_from.rowoff = v->rowoff;
    ed->search_from.coloff = v->coloff;
    ed->search_from.partoff = v->partoff;
    act_open_prompt(ed, MODE_SEARCH);
}

void act_search_prompt(SoapEditor *ed)      { open_search(ed, 0); }
void act_search_back_prompt(SoapEditor *ed) { open_search(ed, 1); }

/* * / #: search for the word under the cursor. */
static void search_word(SoapEditor *ed, int backward)
{
    const Buffer *b = editor_buf(ed);
    if (!b)
        return;
    const Line *l = buffer_line(b, b->cur.row);
    if (l->len == 0)
        return;
    size_t col = b->cur.col < l->len ? b->cur.col : l->len - 1;
    if (motion_char_class(l->s[col]) != CLS_WORD) {
        while (col < l->len && motion_char_class(l->s[col]) != CLS_WORD)
            col++;
        if (col >= l->len) {
            editor_error(ed, "No word under cursor");
            return;
        }
    }
    size_t s = col, e = col;
    while (s > 0 && motion_char_class(l->s[s - 1]) == CLS_WORD)
        s--;
    while (e < l->len && motion_char_class(l->s[e]) == CLS_WORD)
        e++;
    size_t len = e - s;
    if (len >= sizeof ed->last_search)
        len = sizeof ed->last_search - 1;
    memcpy(ed->last_search, l->s + s, len);
    ed->last_search[len] = '\0';
    ed->search_back = backward;
    search(ed, !backward);
}

void act_search_word(SoapEditor *ed)      { search_word(ed, 0); }
void act_search_word_back(SoapEditor *ed) { search_word(ed, 1); }

/* Back to where / or ? was pressed. */
void search_cancel(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    View *v = layout_view(&ed->layout);
    if (!b || !v)
        return;
    b->cur = ed->search_from.cur;
    buffer_clamp(b, 0);
    v->rowoff = ed->search_from.rowoff;
    v->coloff = ed->search_from.coloff;
    v->partoff = ed->search_from.partoff;
}

void search_preview(SoapEditor *ed)
{
    Pos at;
    if (ed->mode != MODE_SEARCH)
        return;
    search_cancel(ed);
    Buffer *b = editor_buf(ed);
    if (b && ed->prompt_len &&
        search_next(b, ed->prompt, b->cur, !ed->search_back, &at) != SEARCH_NOT_FOUND)
        b->cur = at;
}

/* Esc in NORMAL: stop highlighting the matches (n turns it on again). */
void act_clear_search(SoapEditor *ed) { ed->search_on = 0; }
