/* repeat.c — ".": record the keys of a change and type them again. See
 * repeat.h. A paste inside a change is kept as KEY_PASTE, its length and
 * its bytes. */
#include "repeat.h"

#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "editor.h"
#include "keymap.h"
#include "term.h"

/* NORMAL, with no count, operator or sequence half typed. */
static int at_rest(const SoapEditor *ed)
{
    return ed->mode == MODE_NORMAL && !ed->count && !ed->op && !ed->await && !ed->npending;
}

static void push(SoapEditor *ed, int key)
{
    if (ed->repeat.nrec == ed->repeat.cap) {
        size_t cap = ed->repeat.cap ? ed->repeat.cap * 2 : 64;
        int *p = realloc(ed->repeat.rec, cap * sizeof *p);
        if (!p) {
            ed->repeat.off = 1;
            return;
        }
        ed->repeat.rec = p;
        ed->repeat.cap = cap;
    }
    ed->repeat.rec[ed->repeat.nrec++] = key;
}

void repeat_before_key(SoapEditor *ed, int key)
{
    if (ed->repeat.replaying)
        return;
    if (at_rest(ed)) { /* a new command starts */
        const Buffer *b = editor_buf(ed);
        ed->repeat.nrec = 0;
        ed->repeat.buf = b;
        ed->repeat.edits = b ? b->edits : 0;
        ed->repeat.off = !b || b->kind != BUF_FILE;
    }
    if (!ed->repeat.off)
        push(ed, key);
}

void repeat_paste(SoapEditor *ed, const char *text, size_t len)
{
    if (ed->repeat.replaying || ed->repeat.off || ed->mode != MODE_INSERT)
        return;
    push(ed, KEY_PASTE);
    push(ed, (int)len);
    for (size_t i = 0; i < len; i++)
        push(ed, (unsigned char)text[i]);
}

void repeat_after_key(SoapEditor *ed)
{
    if (ed->repeat.replaying || ed->repeat.off)
        return;
    int editing = ed->mode == MODE_NORMAL || ed->mode == MODE_INSERT ||
                  ed->mode == MODE_VISUAL || ed->mode == MODE_VLINE;
    if (!editing) { /* a prompt, the sidebar or a terminal: not a change to repeat */
        ed->repeat.off = 1;
        return;
    }
    const Buffer *b = editor_buf(ed);
    if (!b || !at_rest(ed) || b != ed->repeat.buf || b->edits == ed->repeat.edits)
        return;
    int *old = ed->repeat.keys; /* swap: the old keys' memory records next */
    size_t old_cap = ed->repeat.n;
    ed->repeat.keys = ed->repeat.rec;
    ed->repeat.n = ed->repeat.nrec;
    ed->repeat.rec = old;
    ed->repeat.cap = old_cap;
    ed->repeat.nrec = 0;
}

static void replay_paste(SoapEditor *ed, const int *keys, size_t len)
{
    char *text = malloc(len + 1); /* freed below */
    for (size_t i = 0; text && i < len; i++)
        text[i] = (char)keys[i];
    if (text)
        act_paste_text(ed, text, len);
    free(text);
}

/* ".": a count replaces the one the change was typed with (3. after 5x). */
void act_repeat(SoapEditor *ed)
{
    const int *k = ed->repeat.keys;
    size_t n = ed->repeat.n, i = 0, count = ed->count;
    ed->repeat.off = 1; /* "." itself is not the change to repeat */
    if (ed->repeat.replaying)
        return;
    if (!n) {
        editor_msg(ed, "Nothing to repeat yet");
        return;
    }
    if (!editor_edit_buf(ed))
        return;
    if (count && k[0] != '0')
        while (i < n && k[i] >= '0' && k[i] <= '9')
            i++;
    ed->repeat.replaying = 1;
    ed->count = count;
    for (; i < n; i++) {
        if (k[i] == KEY_PASTE && i + 1 < n) {
            size_t len = (size_t)k[i + 1];
            replay_paste(ed, k + i + 2, len);
            i += 1 + len;
        } else {
            keymap_handle(ed, k[i]);
        }
    }
    ed->repeat.replaying = 0;
    ed->count = 0;
}
