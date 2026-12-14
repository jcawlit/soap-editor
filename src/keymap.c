/* keymap.c — every keybinding in soap: the action table, key dispatch, and
 * loading ~/.config/soap/keys.conf on top of the built-in keys. */
#include "keymap.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "actions.h"
#include "editor.h"
#include "editor_term.h"
#include "term.h"

#define N KM_BIT(KM_NORMAL)
#define V KM_BIT(KM_VISUAL)
#define T KM_BIT(KM_TREE)
#define TM KM_BIT(KM_TERM)
#define I KM_BIT(KM_INSERT)

/* One row per remappable action. The name is what keys.conf uses; the keys
 * are the built-in defaults (syntax: see keyconf.h / README). */
static const KeyActionDef actions[] = {
    /* name             function                modes  keys        help */
    { "left",           act_left,               N | V, "h Left",   "Move left" },
    { "down",           act_down,               N | V, "j Down",   "Move down" },
    { "up",             act_up,                 N | V, "k Up",     "Move up" },
    { "right",          act_right,              N | V, "l Right",  "Move right" },
    { "word_next",      act_word_next,          N | V, "w",        "Next word" },
    { "word_prev",      act_word_prev,          N | V, "b",        "Previous word" },
    { "line_start",     act_line_start,         N | V, "0 Home",   "Line start" },
    { "line_end",       act_line_end,           N | V, "$ End",    "Line end" },
    { "top",            act_top,                N | V, "gg",       "First line" },
    { "bottom",         act_bottom,             N | V, "G",        "Last line" },
    { "half_page_down", act_half_down,          N | V, "C-d PgDn", "Half page down" },
    { "half_page_up",   act_half_up,            N | V, "C-u PgUp", "Half page up" },
    { "insert",         act_insert,             N,     "i",        "Insert before cursor" },
    { "append",         act_append,             N,     "a",        "Insert after cursor" },
    { "insert_start",   act_insert_start,       N,     "I",        "Insert at first non-blank" },
    { "append_end",     act_append_end,         N,     "A",        "Insert at end of line" },
    { "open_below",     act_open_below,         N,     "o",        "Open line below" },
    { "open_above",     act_open_above,         N,     "O",        "Open line above" },
    { "delete_char",    act_delete_char,        N,     "x Del",    "Delete character" },
    { "delete_line",    act_delete_line,        N,     "dd",       "Delete line" },
    { "yank_line",      act_yank_line,          N,     "yy",       "Yank line" },
    { "paste",          act_paste,              N,     "p",        "Paste" },
    { "undo",           act_undo,               N,     "u",        "Undo" },
    { "redo",           act_redo,               N,     "C-r",      "Redo" },
    { "visual",         act_visual,             N,     "v",        "Visual mode" },
    { "visual_line",    act_visual_line,        N,     "V",        "Visual line mode" },
    { "search",         act_search_prompt,      N,     "/",        "Search forward" },
    { "search_next",    act_search_next,        N,     "n",        "Next match" },
    { "search_prev",    act_search_prev,        N,     "N",        "Previous match" },
    { "man_lookup",     act_lookup_man,         N,     "K",        "man page for the word under cursor" },
    { "goto_definition", act_goto_def,          N,     "gd",       "Go to C definition" },
    { "follow",         act_follow,             N,     "Enter",    "Jump from :funcs / *output* line" },
    { "close_tool",     act_close_tool,         N,     "q",        "Close a read-only window (wiki: go back)" },
    { "reindent_lines", act_reindent_lines,     N,     "==",       "Reindent line (5== for 5 lines)" },
    { "terminal",       act_open_terminal,      N | T, "C-t",      "Open a terminal in a split" },
    { "command",        act_command_prompt,     N | T, ":",        "Command line" },
    { "focus_left",     act_focus_left,         N | T | TM, "C-h", "Focus the window to the left (sidebar too)" },
    { "focus_down",     act_focus_down,         N | T | TM, "C-j", "Focus the window below" },
    { "focus_up",       act_focus_up,           N | T | TM, "C-k", "Focus the window above" },
    { "focus_right",    act_focus_right,        N | T | TM, "C-l", "Focus the window to the right" },
    { "move_left",      act_move_left,          N | TM, "M-h",     "Move the window left (Alt+h)" },
    { "move_down",      act_move_down,          N | TM, "M-j",     "Move the window down (Alt+j)" },
    { "move_up",        act_move_up,            N | TM, "M-k",     "Move the window up (Alt+k)" },
    { "move_right",     act_move_right,         N | TM, "M-l",     "Move the window right (Alt+l)" },
    { "wider",          act_wider,              N,     ">",        "Make the window wider" },
    { "narrower",       act_narrower,           N,     "<",        "Make the window narrower" },
    { "taller",         act_taller,             N,     "+",        "Make the window taller" },
    { "shorter",        act_shorter,            N,     "-",        "Make the window shorter" },
    { "equalize",       act_equalize,           N,     "g=",       "Make all windows the same size" },
    { "toggle_sidebar", act_toggle_sidebar,     N | T, "C-b",      "Toggle sidebar" },
    { "window_next",    act_window_next,        N | T, "",         "Next window (no key by default)" },
    { "window_prev",    act_window_prev,        N | T, "",         "Previous window (no key by default)" },
    { "workspace_next", act_ws_next,            N | T, "Tab gt",   "Next workspace" },
    { "workspace_prev", act_ws_prev,            N | T, "S-Tab gT", "Previous workspace" },
    { "quit_hint",      act_quit_hint,          N | T, "C-c",      "How to quit" },
    { "yank",           act_visual_yank,        V,     "y",        "Yank selection" },
    { "delete",         act_visual_delete,      V,     "d x",      "Delete selection" },
    { "cancel",         act_to_normal,          V,     "Esc v V",  "Back to NORMAL" },
    { "reindent",       act_visual_reindent,    V,     "=",        "Reindent selected lines" },
    { "escape",         act_insert_escape,      I,     "Esc",      "Back to NORMAL (e.g. Esc jj)" },
    { "backspace",      act_insert_backspace,   I,     "BS C-h",   "Delete before cursor" },
    { "delete_forward", act_insert_delete,      I,     "Del",      "Delete under cursor" },
    { "newline",        act_insert_newline,     I,     "Enter C-j", "New line (keeps indent)" },
    { "indent",         act_insert_tab,         I,     "Tab",      "Indent with spaces" },
    { "go_left",        act_left,               I,     "Left",     "Cursor left" },
    { "go_down",        act_down,               I,     "Down",     "Cursor down" },
    { "go_up",          act_up,                 I,     "Up",       "Cursor up" },
    { "go_right",       act_right,              I,     "Right",    "Cursor right" },
    { "go_line_start",  act_line_start,         I,     "Home",     "Line start" },
    { "go_line_end",    act_line_end,           I,     "End",      "Line end" },
    { "tree_down",      act_tree_down,          T,     "j Down",   "Selection down" },
    { "tree_up",        act_tree_up,            T,     "k Up",     "Selection up" },
    { "tree_open",      act_tree_open,          T,     "Enter",    "Open file / toggle folder" },
    { "toggle_hidden",  act_tree_toggle_hidden, T,     ".",        "Show/hide dotfiles" },
    { "leave_tree",     act_focus_right,        T,     "Esc",      "Back to the editor" },
    { "term_leave",     act_term_leave,         TM,    "C-\\",    "Terminal: back to NORMAL" },
};

#undef N
#undef V
#undef T
#undef TM
#undef I

/* Lockout protection: configs that break these are rejected. */
static const KeyRequirement required[] = {
    { KM_NORMAL, { "command", NULL } },
    { KM_INSERT, { "escape", NULL } },
    { KM_TREE,   { "command", "focus_right", "leave_tree", NULL } },
    { KM_VISUAL, { "cancel", "yank", "delete", NULL } },
    { KM_TERM,   { "term_leave", NULL } },
};

static const KeySchema schema = {
    actions, sizeof actions / sizeof actions[0], required, sizeof required / sizeof required[0],
};

const KeySchema *keymap_schema(void) { return &schema; }

/* The ':'/'/' prompt keys are fixed (not in keys.conf). */
static const KeyBinding prompt_keys[] = {
    { {KEY_ESC},       act_prompt_cancel,    "Cancel" },
    { {KEY_ENTER},     act_prompt_submit,    "Run" },
    { {KEY_LF},        act_prompt_submit,    "Run" },
    { {KEY_BACKSPACE}, act_prompt_backspace, "Delete character" },
    { {CTRL_KEY('h')}, act_prompt_backspace, "Delete character" },
    { {KEY_TAB},       act_prompt_complete,  "Complete a command, file or page name" },
    { {KEY_SHIFT_TAB}, act_prompt_complete_back, "Previous completion" },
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
                return actions[b->action].fn;
            *prefix |= m == 1;
        }
        return NULL;
    }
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

static void run(SoapEditor *ed, KeyAction fn)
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

static void fallback(SoapEditor *ed, int key)
{
    if (ed->mode == MODE_INSERT)
        act_insert_key(ed, key);
    else if (ed->mode == MODE_COMMAND || ed->mode == MODE_SEARCH)
        act_prompt_key(ed, key);
    else if (ed->mode == MODE_TERM)
        editor_term_key(ed, key);
}

static void dispatch(SoapEditor *ed, int key)
{
    if (ed->npending == 0 && ed->mode != MODE_COMMAND && ed->mode != MODE_SEARCH)
        ed->msg[0] = '\0'; /* a fresh keystroke clears the last message */
    if (take_count(ed, key))
        return;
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
        run(ed, fn);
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
    if (typed == 1 && KEY_IS_ALT(key) && ed->mode != MODE_TERM) {
        dispatch(ed, KEY_ESC); /* unbound Alt+c acts as Esc then c, as before */
        dispatch(ed, key - KEY_ALT_BASE);
    } else if (typed == 1) {
        fallback(ed, key);
    }
    else if (insert || term)
        dispatch(ed, key); /* "jk" with "jj" bound: k is typed on its own */
}

void keymap_handle(SoapEditor *ed, int key)
{
    dispatch(ed, key);
    editor_term_sync(ed); /* focus may have moved onto / off a terminal tab */
}

int keymap_key_for(const SoapEditor *ed, int km, const char *action, char *out, size_t cap)
{
    for (size_t i = 0; i < ed->keys.nbinds[km]; i++) {
        const KeyBind *b = &ed->keys.binds[km][i];
        if (strcmp(actions[b->action].name, action) == 0)
            return keyconf_format_key(b->keys, out, cap);
    }
    return -1;
}

/* Every key bound to `action` in mode km, joined by `sep`, e.g. "Esc jj". */
int keymap_keys_for(const SoapEditor *ed, int km, const char *action, const char *sep,
                    char *out, size_t cap)
{
    size_t n = 0;
    char one[64];
    for (size_t i = 0; i < ed->keys.nbinds[km]; i++) {
        const KeyBind *b = &ed->keys.binds[km][i];
        if (strcmp(actions[b->action].name, action) != 0 ||
            keyconf_format_key(b->keys, one, sizeof one) < 0)
            continue;
        int w = snprintf(out + n, cap - n, "%s%s", n ? sep : "", one);
        if (w < 0 || (size_t)w >= cap - n)
            return -1;
        n += (size_t)w;
    }
    return n ? 0 : -1;
}
