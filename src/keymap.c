/* keymap.c — key dispatch: counts, sequences, operators, keys that wait for
 * a character, and the fixed prompt keys. The table of remappable actions
 * is in keymap_table.c; keys.conf loading in keymap_conf.c. */
#include "keymap.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "actions.h"
#include "editor.h"
#include "editor_root.h"
#include "editor_changes.h"
#include "editor_find.h"
#include "editor_term.h"
#include "jumps.h"
#include "operator.h"
#include "repeat.h"
#include "results.h"
#include "review.h"
#include "needs.h"
#include "popup.h"
#include "tips.h"
#include "term.h"

/* The ':'/'/' prompt keys are fixed (not in keys.conf). */
static const KeyBinding prompt_keys[] = {
    { {KEY_ESC},       act_prompt_cancel,    "Cancel" },
    { {KEY_ENTER},     act_prompt_submit,    "Run" },
    { {KEY_LF},        act_prompt_submit,    "Run" },
    { {KEY_BACKSPACE}, act_prompt_backspace, "Delete character" },
    { {CTRL_KEY('h')}, act_prompt_backspace, "Delete character" },
    { {KEY_TAB},       act_prompt_complete,  "Complete a command, file or page name" },
    { {KEY_SHIFT_TAB}, act_prompt_complete_back, "Previous completion" },
    { {KEY_UP},        act_prompt_older,     "Earlier command / search (filtered by what is typed)" },
    { {KEY_DOWN},      act_prompt_newer,     "Later command / search" },
};

/* The file finder's, also fixed; keys it lacks come from prompt_keys. */
static const KeyBinding find_keys[] = {
    { {KEY_ENTER},     act_find_open,        "Open in this window" },
    { {KEY_LF},        act_find_next,        "Next file" },
    { {CTRL_KEY('v')}, act_find_vsplit,      "Open to the right" },
    { {CTRL_KEY('s')}, act_find_hsplit,      "Open below" },
    { {KEY_DOWN},      act_find_next,        "Next file" },
    { {KEY_UP},        act_find_prev,        "Previous file" },
    { {KEY_TAB},       act_find_next,        "Next file" },
    { {KEY_SHIFT_TAB}, act_find_prev,        "Previous file" },
    { {CTRL_KEY('n')}, act_find_next,        "Next file" },
    { {CTRL_KEY('p')}, act_find_prev,        "Previous file" },
    { {CTRL_KEY('k')}, act_find_prev,        "Previous file" },
};

/* ---- dispatch ------------------------------------------------------------------- */

static int remappable_mode(Mode m)
{
    switch (m) {
    case MODE_NORMAL: return KM_NORMAL;
    case MODE_VISUAL:
    case MODE_VLINE:  return KM_VISUAL;
    case MODE_TREE:   return KM_TREE;
    case MODE_TERM:   return KM_TERM;
    case MODE_INSERT: return KM_INSERT;
    default:          return -1;
    }
}

/* 2 = exact match, 1 = typed keys are a prefix of the binding, 0 = no match. */
static int match(const int *bound, const int *keys, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (i >= SOAP_KEYSEQ_MAX || bound[i] != keys[i])
            return 0;
    return (n == SOAP_KEYSEQ_MAX || bound[n] == 0) ? 2 : 1;
}

static KeyAction find(const SoapEditor *ed, Mode mode, const int *keys, size_t n, int *prefix)
{
    int km = remappable_mode(mode);
    *prefix = 0;
    if (km >= 0) {
        for (size_t i = 0; i < ed->keys.nbinds[km]; i++) {
            const KeyBind *b = &ed->keys.binds[km][i];
            int m = match(b->keys, keys, n);
            if (m == 2)
                return keymap_schema()->actions[b->action].fn;
            *prefix |= m == 1;
        }
        return NULL;
    }
    for (size_t i = 0; mode == MODE_FIND && i < sizeof find_keys / sizeof find_keys[0]; i++)
        if (match(find_keys[i].keys, keys, n) == 2)
            return find_keys[i].fn;
    for (size_t i = 0; i < sizeof prompt_keys / sizeof prompt_keys[0]; i++)
        if (match(prompt_keys[i].keys, keys, n) == 2)
            return prompt_keys[i].fn;
    return NULL;
}

KeyAction keymap_lookup(const SoapEditor *ed, Mode mode, const int *keys, size_t n)
{
    int prefix;
    return find(ed, mode, keys, n, &prefix);
}

/* ---- counts: 10dd, 5j, 10G ------------------------------------------------------- */

/* Actions a count simply repeats. Others either read ed->count themselves
 * (dd, yy, x, gg, G, ==) or ignore it. */
static int repeats(KeyAction fn)
{
    static const KeyAction list[] = {
        act_left, act_down, act_up, act_right, act_word_next, act_word_prev, act_half_down,
        act_half_up, act_search_next, act_search_prev, act_undo, act_redo, act_paste,
        act_word_end, act_paste_before, act_paste_deleted, act_paste_deleted_before, act_change_next, act_change_prev,
        act_wider, act_narrower, act_taller, act_shorter,
    };
    for (size_t i = 0; i < sizeof list / sizeof list[0]; i++)
        if (list[i] == fn)
            return 1;
    return 0;
}

static int take_count(SoapEditor *ed, int key)
{
    int counting = ed->mode == MODE_NORMAL || ed->mode == MODE_VISUAL || ed->mode == MODE_VLINE;
    if (!counting || ed->npending || key < '0' || key > '9' || (key == '0' && !ed->count))
        return 0; /* a lone 0 is "line start" */
    if (ed->count < 100000)
        ed->count = ed->count * 10 + (size_t)(key - '0');
    return 1;
}

/* Big moves whose start goes on the jump list (Ctrl+o). gd and Enter on a
 * :grep / :make line record their own (they may switch windows first). */
static int is_jump(const SoapEditor *ed, KeyAction fn)
{
    return fn == act_top || fn == act_bottom || fn == act_search_next ||
           fn == act_search_prev || fn == act_match_pair || fn == act_change_next ||
           fn == act_change_prev ||
           (fn == act_prompt_submit && ed->mode == MODE_SEARCH);
}

static void run_counted(SoapEditor *ed, KeyAction fn)
{
    size_t n = ed->count ? ed->count : 1;
    if (repeats(fn)) {
        ed->count = 0;
        while (n--)
            fn(ed);
    } else {
        fn(ed);
        ed->count = 0;
    }
}

void keymap_run(SoapEditor *ed, KeyAction fn)
{
    Buffer *b = is_jump(ed, fn) && !ed->op ? editor_buf(ed) : NULL;
    Pos before = b ? ed->mode == MODE_SEARCH ? ed->search_from.cur : b->cur : (Pos){ 0, 0 };
    run_counted(ed, fn);
    if (b && editor_buf(ed) == b && b->cur.row != before.row) { /* it really moved */
        Pos after = b->cur;
        b->cur = before;
        jumps_record(ed);
        b->cur = after;
    }
}

/* ---- INSERT sequences: "escape = Esc jj" ------------------------------------------ */

/* The first keys of a sequence are typed as text right away (so a plain "j"
 * never lags). Remember how to take them back if the sequence completes. */
static void type_prefix_key(SoapEditor *ed, int key)
{
    Buffer *b = editor_buf(ed);
    if (!b || key < 32 || key > 126)
        return;
    if (ed->ins_typed == 0) {
        ed->ins_dirty = b->dirty;
        ed->ins_undo_len = b->undo.len;
        ed->ins_snap_pending = ed->snap_pending;
    }
    act_insert_key(ed, key);
    ed->ins_typed++;
}

/* The sequence completed: remove its typed keys, leaving no trace. */
static void untype_prefix(SoapEditor *ed)
{
    Buffer *b = editor_buf(ed);
    if (!b || ed->ins_typed == 0)
        return;
    while (ed->ins_typed) {
        buffer_backspace(b);
        ed->ins_typed--;
    }
    b->dirty = ed->ins_dirty;
    if (b->undo.len > ed->ins_undo_len) { /* the snapshot our typing caused */
        buffer_undo_drop(b);
        ed->snap_pending = ed->ins_snap_pending;
    }
}

/* TERM works the same way: a printable key of a pending sequence ("jj") goes
 * to the program at once, and if the sequence completes it is erased with
 * Backspace (DEL), as at a shell prompt. ins_typed counts the keys sent. */
static void term_type_prefix_key(SoapEditor *ed, int key)
{
    if (key < 32 || key > 126)
        return;
    editor_term_key(ed, key);
    ed->ins_typed++;
}

static void term_untype_prefix(SoapEditor *ed)
{
    for (; ed->ins_typed; ed->ins_typed--)
        editor_term_key(ed, KEY_BACKSPACE);
}

/* ---- dispatch ------------------------------------------------------------------------- */

/* r x, f x, di( ...: the key is a character for the action that waits. */
static void give_char(SoapEditor *ed, int key)
{
    void (*fn)(SoapEditor *, int) = ed->await;
    ed->await = NULL;
    ed->count = 0;
    if (key == KEY_ESC || key == CTRL_KEY('c')) {
        operator_cancel(ed);
        return;
    }
    fn(ed, key);
    if (ed->op && ed->op_motion) /* df x: the motion is done, now the delete */
        operator_finish(ed);
}

static void fallback(SoapEditor *ed, int key)
{
    if (ed->mode == MODE_INSERT)
        act_insert_key(ed, key);
    else if (editor_prompting(ed))
        act_prompt_key(ed, key);
    else if (ed->mode == MODE_TERM)
        editor_term_key(ed, key);
}

static void dispatch(SoapEditor *ed, int key)
{
    if (ed->npending == 0 && !editor_prompting(ed))
        ed->msg[0] = '\0'; /* a fresh keystroke clears the last message */
    if (ed->await) {
        give_char(ed, key);
        return;
    }
    if (take_count(ed, key))
        return;
    if (ed->op && ed->npending == 0 && (key == 'i' || key == 'a')) {
        operator_object(ed, key); /* diw, ca( ... */
        return;
    }
    if (ed->npending >= SOAP_KEYSEQ_MAX)
        ed->npending = 0;
    ed->pending[ed->npending++] = key;

    int prefix, insert = ed->mode == MODE_INSERT, term = ed->mode == MODE_TERM;
    KeyAction fn = find(ed, ed->mode, ed->pending, ed->npending, &prefix);
    if (fn) {
        if (insert)
            untype_prefix(ed);
        else if (term)
            term_untype_prefix(ed);
        ed->npending = 0;
        if (ed->op)
            operator_motion(ed, fn);
        else if (!results_view_action(ed, fn) &&
                 !review_view_action(ed, fn))
            keymap_run(ed, fn);
        return;
    }
    if (prefix) {
        if (insert)
            type_prefix_key(ed, key);
        else if (term)
            term_type_prefix_key(ed, key);
        return; /* wait for the rest of the sequence */
    }
    size_t typed = ed->npending;
    ed->npending = 0;
    ed->ins_typed = 0; /* earlier keys stay typed */
    ed->count = 0;
    if (ed->op) { /* d then a key that is no motion: cancel, like Esc */
        operator_cancel(ed);
        return;
    }
    int visual = ed->mode == MODE_VISUAL || ed->mode == MODE_VLINE;
    if (typed == 1 && visual && (key == 'i' || key == 'a')) {
        operator_object(ed, key); /* viw, va( */
        return;
    }
    if (typed == 1 && KEY_IS_ALT(key) && ed->mode != MODE_TERM) {
        dispatch(ed, KEY_ESC); /* unbound Alt+c acts as Esc then c, as before */
        dispatch(ed, key - KEY_ALT_BASE);
    } else if (typed == 1) {
        fallback(ed, key);
    }
    else if (insert || term)
        dispatch(ed, key); /* "jk" with "jj" bound: k is typed on its own */
}

static void macro_record_key(SoapEditor *ed, int key)
{
    if (!ed->macro.rec || ed->macro.replaying)
        return;
    int idx = ed->macro.rec - 'a';
    if (idx < 0 || idx >= 26 || ed->macro.len[idx] >= 4096)
        return;
    if (ed->macro.len[idx] == ed->macro.cap[idx]) {
        size_t cap = ed->macro.cap[idx] ? ed->macro.cap[idx] * 2 : 64;
        int *p = realloc(ed->macro.buf[idx], cap * sizeof *p);
        if (!p)
            return;
        ed->macro.buf[idx] = p;
        ed->macro.cap[idx] = cap;
    }
    ed->macro.buf[idx][ed->macro.len[idx]++] = key;
}

void keymap_handle(SoapEditor *ed, int key)
{
    if (popup_open(ed)) {
        focus_track(ed);
        if (ed->mode == MODE_TIPS)
            tips_key(ed, key);
        else
            needs_key(ed, key);
        focus_track(ed); /* it may have gone to another window */
        editor_term_sync(ed);
        editor_root_sync(ed);
        return;
    }
    macro_record_key(ed, key);
    focus_track(ed);
    repeat_before_key(ed, key);
    dispatch(ed, key);
    repeat_after_key(ed);
    focus_track(ed);
    editor_term_sync(ed); /* focus may have moved onto / off a terminal tab */
    editor_root_sync(ed); /* ...or to a workspace that works in another folder */
}

int keymap_key_for(const SoapEditor *ed, int km, const char *action, char *out, size_t cap)
{
    for (size_t i = 0; i < ed->keys.nbinds[km]; i++) {
        const KeyBind *b = &ed->keys.binds[km][i];
        if (strcmp(keymap_schema()->actions[b->action].name, action) == 0)
            return keyconf_format_key(b->keys, out, cap);
    }
    return -1;
}

int keymap_label(const SoapEditor *ed, int km, const char *action, char *out, size_t cap)
{
    char key[32];
    if (keymap_key_for(ed, km, action, key, sizeof key) < 0)
        return -1;
    int alt = strncmp(key, "M-", 2) == 0;
    snprintf(out, cap, "%s%s", alt ? "Alt+" : "", key + (alt ? 2 : 0));
    return 0;
}

/* Every key bound to `action` in mode km, joined by `sep`, e.g. "Esc jj". */
int keymap_keys_for(const SoapEditor *ed, int km, const char *action, const char *sep,
                    char *out, size_t cap)
{
    size_t n = 0;
    char one[64];
    for (size_t i = 0; i < ed->keys.nbinds[km]; i++) {
        const KeyBind *b = &ed->keys.binds[km][i];
        if (strcmp(keymap_schema()->actions[b->action].name, action) != 0 ||
            keyconf_format_key(b->keys, one, sizeof one) < 0)
            continue;
        int w = snprintf(out + n, cap - n, "%s%s", n ? sep : "", one);
        if (w < 0 || (size_t)w >= cap - n)
            return -1;
        n += (size_t)w;
    }
    return n ? 0 : -1;
}
