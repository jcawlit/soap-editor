/* actions_search.c — n, N and the '/' prompt: matches are shown while you
 * type, and Esc goes back to where you were. */
#include "actions.h"

#include "editor.h"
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
    b->cur = at;
    if (r == SEARCH_WRAPPED)
        editor_msg(ed, "search hit %s, continuing at %s", forward ? "BOTTOM" : "TOP",
                   forward ? "TOP" : "BOTTOM");
    else
        editor_msg(ed, "/%s", ed->last_search);
}

void act_search_next(SoapEditor *ed) { search(ed, 1); }
void act_search_prev(SoapEditor *ed) { search(ed, 0); }

void act_search_prompt(SoapEditor *ed)
{
    const Buffer *b = editor_buf(ed);
    const View *v = layout_view(&ed->layout);
    if (!b)
        return;
    ed->search_from.cur = b->cur;
    ed->search_from.rowoff = v->rowoff;
    ed->search_from.coloff = v->coloff;
    ed->search_from.partoff = v->partoff;
    act_open_prompt(ed, MODE_SEARCH);
}

/* Back to where / was pressed. */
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
    if (b && ed->prompt_len && search_next(b, ed->prompt, b->cur, 1, &at) != SEARCH_NOT_FOUND)
        b->cur = at;
}

/* Esc in NORMAL: stop highlighting the matches (n turns it on again). */
void act_clear_search(SoapEditor *ed) { ed->search_on = 0; }
