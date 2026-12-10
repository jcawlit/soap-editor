/* keymap.c — every keybinding in trim: the action table, key dispatch, and
 * loading ~/.config/trim/keys.conf on top of the built-in keys. */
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
    { "close_tool",     act_close_tool,         N,     "q",        "Close a read-only tab" },
    { "command",        act_command_prompt,     N | T, ":",        "Command line" },
    { "focus_left",     act_focus_left,         N | T, "C-h",      "Focus left (pane / sidebar)" },
    { "focus_right",    act_focus_right,        N | T, "C-l",      "Focus right (pane)" },
    { "toggle_sidebar", act_toggle_sidebar,     N | T, "C-b",      "Toggle sidebar" },
    { "tab_next",       act_tab_next,           N | T, "Tab",      "Next file tab" },
    { "tab_prev",       act_tab_prev,           N | T, "S-Tab",    "Previous file tab" },
    { "workspace_next", act_ws_next,            N | T, "gt",       "Next workspace" },
    { "workspace_prev", act_ws_prev,            N | T, "gT",       "Previous workspace" },
    { "quit_hint",      act_quit_hint,          N | T, "C-c",      "How to quit" },
    { "yank",           act_visual_yank,        V,     "y",        "Yank selection" },
    { "delete",         act_visual_delete,      V,     "d x",      "Delete selection" },
    { "cancel",         act_to_normal,          V,     "Esc v V",  "Back to NORMAL" },
    { "tree_down",      act_tree_down,          T,     "j Down",   "Selection down" },
    { "tree_up",        act_tree_up,            T,     "k Up",     "Selection up" },
    { "tree_open",      act_tree_open,          T,     "Enter",    "Open file / toggle folder" },
    { "toggle_hidden",  act_tree_toggle_hidden, T,     ".",        "Show/hide dotfiles" },
    { "leave_tree",     act_focus_right,        T,     "Esc",      "Back to the editor" },
    { "term_leave",     act_term_leave,         TM,    "C-\\",    "Terminal tab: back to NORMAL" },
};

#undef N
#undef V
#undef T
#undef TM

/* Lockout protection: configs that break these are rejected. */
static const KeyRequirement required[] = {
    { KM_NORMAL, { "command", NULL } },
    { KM_TREE,   { "command", "focus_right", "leave_tree", NULL } },
    { KM_VISUAL, { "cancel", "yank", "delete", NULL } },
    { KM_TERM,   { "term_leave", NULL } },
};

static const KeySchema schema = {
    actions, sizeof actions / sizeof actions[0], required, sizeof required / sizeof required[0],
};

const KeySchema *keymap_schema(void) { return &schema; }

/* INSERT and the ':'/'/' prompt are fixed in v0.1 (not in keys.conf). */
static const KeyBinding insert_keys[] = {
    { {KEY_ESC},       act_insert_escape,    "Back to NORMAL" },
    { {KEY_BACKSPACE}, act_insert_backspace, "Delete before cursor" },
    { {CTRL_KEY('h')}, act_insert_backspace, "Delete before cursor" },
    { {KEY_DELETE},    act_insert_delete,    "Delete under cursor" },
    { {KEY_ENTER},     act_insert_newline,   "New line (keeps indent)" },
    { {KEY_LF},        act_insert_newline,   "New line (keeps indent)" },
    { {KEY_TAB},       act_insert_tab,       "Indent with spaces" },
    { {KEY_LEFT},      act_left,             "Left" },
    { {KEY_DOWN},      act_down,             "Down" },
    { {KEY_UP},        act_up,               "Up" },
    { {KEY_RIGHT},     act_right,            "Right" },
    { {KEY_HOME},      act_line_start,       "Line start" },
    { {KEY_END},       act_line_end,         "Line end" },
};

static const KeyBinding prompt_keys[] = {
    { {KEY_ESC},       act_prompt_cancel,    "Cancel" },
    { {KEY_ENTER},     act_prompt_submit,    "Run" },
    { {KEY_LF},        act_prompt_submit,    "Run" },
    { {KEY_BACKSPACE}, act_prompt_backspace, "Delete character" },
    { {CTRL_KEY('h')}, act_prompt_backspace, "Delete character" },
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
    default:          return -1;
    }
}

/* 2 = exact match, 1 = typed keys are a prefix of the binding, 0 = no match. */
static int match(const int *bound, const int *keys, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (i >= TRIM_KEYSEQ_MAX || bound[i] != keys[i])
            return 0;
    return (n == TRIM_KEYSEQ_MAX || bound[n] == 0) ? 2 : 1;
}

static KeyAction find(const TrimEditor *ed, Mode mode, const int *keys, size_t n, int *prefix)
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
    const KeyBinding *rows = mode == MODE_INSERT ? insert_keys : prompt_keys;
    size_t count = mode == MODE_INSERT ? sizeof insert_keys / sizeof insert_keys[0]
                                       : sizeof prompt_keys / sizeof prompt_keys[0];
    for (size_t i = 0; i < count; i++)
        if (match(rows[i].keys, keys, n) == 2)
            return rows[i].fn;
    return NULL;
}

KeyAction keymap_lookup(const TrimEditor *ed, Mode mode, const int *keys, size_t n)
{
    int prefix;
    return find(ed, mode, keys, n, &prefix);
}

static void dispatch(TrimEditor *ed, int key)
{
    if (ed->npending == 0 && ed->mode != MODE_COMMAND && ed->mode != MODE_SEARCH)
        ed->msg[0] = '\0'; /* a fresh keystroke clears the last message */
    if (ed->npending >= TRIM_KEYSEQ_MAX)
        ed->npending = 0;
    ed->pending[ed->npending++] = key;

    int prefix;
    KeyAction fn = find(ed, ed->mode, ed->pending, ed->npending, &prefix);
    if (fn) {
        ed->npending = 0;
        fn(ed);
        return;
    }
    if (prefix)
        return; /* wait for the rest of the sequence */
    size_t typed = ed->npending;
    ed->npending = 0;
    if (typed != 1)
        return;
    if (ed->mode == MODE_INSERT)
        act_insert_key(ed, key);
    else if (ed->mode == MODE_COMMAND || ed->mode == MODE_SEARCH)
        act_prompt_key(ed, key);
    else if (ed->mode == MODE_TERM)
        editor_term_key(ed, key);
}

void keymap_handle(TrimEditor *ed, int key)
{
    dispatch(ed, key);
    editor_term_sync(ed); /* focus may have moved onto / off a terminal tab */
}

int keymap_key_for(const TrimEditor *ed, int km, const char *action, char *out, size_t cap)
{
    for (size_t i = 0; i < ed->keys.nbinds[km]; i++) {
        const KeyBind *b = &ed->keys.binds[km][i];
        if (strcmp(actions[b->action].name, action) == 0)
            return keyconf_format_key(b->keys, out, cap);
    }
    return -1;
}

/* ---- keys.conf ---------------------------------------------------------------------- */

int keymap_init(TrimEditor *ed)
{
    KeyConfError err;
    return keyconf_load(&schema, NULL, &ed->keys, &err);
}

int keymap_apply_text(TrimEditor *ed, const char *text, KeyConfError *err)
{
    KeyConf *next = malloc(sizeof *next); /* temporary; freed below */
    if (!next) {
        *err = (KeyConfError){ 0, "out of memory" };
        return -1;
    }
    int rc = keyconf_load(&schema, text, next, err);
    if (rc == 0)
        ed->keys = *next; /* swap in only once fully validated */
    free(next);
    return rc;
}

void keymap_report_error(TrimEditor *ed, const KeyConfError *err)
{
    if (err->line > 0)
        editor_error(ed, "keys.conf line %d: %s (previous keys kept)", err->line, err->msg);
    else
        editor_error(ed, "keys.conf: %s (previous keys kept)", err->msg);
}

int keymap_config_path(char *out, size_t cap)
{
    const char *home = getenv("HOME");
    if (!home || !*home) {
        errno = ENOENT;
        return -1;
    }
    int n = snprintf(out, cap, "%s/.config/trim/keys.conf", home);
    if (n < 0 || (size_t)n >= cap) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return 0;
}

/* Read a whole (small) file. Returns malloc'd text the caller frees. */
static char *read_text(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return NULL;
    size_t len = 0, cap = 4096;
    char *s = malloc(cap);
    int err = s ? 0 : ENOMEM;
    while (!err) {
        len += fread(s + len, 1, cap - len - 1, f);
        if (len < cap - 1)
            break;                          /* end of file (or a read error) */
        char *p = cap < (1u << 20) ? realloc(s, cap * 2) : NULL;
        if (!p)
            err = cap < (1u << 20) ? ENOMEM : EFBIG;
        else
            s = p, cap *= 2;
    }
    if (!err && ferror(f))
        err = EIO;
    fclose(f);
    if (err) {
        free(s);
        errno = err;
        return NULL;
    }
    s[len] = '\0';
    return s;
}

int keymap_load_user_config(TrimEditor *ed)
{
    char path[1024];
    KeyConfError err;
    if (keymap_config_path(path, sizeof path) < 0)
        return 0;
    char *text = read_text(path);
    if (!text) {
        if (errno == ENOENT)
            return 0; /* no keys.conf: built-in keys */
        editor_error(ed, "Cannot read %s: %s", path, strerror(errno));
        return -1;
    }
    int rc = keymap_apply_text(ed, text, &err);
    free(text);
    if (rc < 0)
        keymap_report_error(ed, &err);
    return rc;
}

/* mkdir -p for the directory part of `path`. */
static int make_parent_dirs(const char *path)
{
    char dir[1024];
    if ((size_t)snprintf(dir, sizeof dir, "%s", path) >= sizeof dir)
        return -1;
    for (char *p = dir + 1; *p; p++) {
        if (*p != '/')
            continue;
        *p = '\0';
        if (mkdir(dir, 0755) < 0 && errno != EEXIST)
            return -1;
        *p = '/';
    }
    return 0;
}

int keymap_write_defaults(const char *path, const KeyConfNote *notes, size_t nnotes)
{
    KeyConf *defaults = malloc(sizeof *defaults); /* temporary; freed below */
    KeyConfError err;
    char *text = NULL;
    int rc = -1;
    if (defaults && keyconf_load(&schema, NULL, defaults, &err) == 0)
        text = keyconf_serialize(&schema, defaults, notes, nnotes);
    free(defaults);
    if (!text) {
        errno = ENOMEM;
        return -1;
    }
    FILE *f = make_parent_dirs(path) == 0 ? fopen(path, "w") : NULL;
    if (f) {
        size_t len = strlen(text);
        rc = fwrite(text, 1, len, f) == len ? 0 : -1;
        if (fclose(f) != 0)
            rc = -1;
    }
    free(text);
    return rc;
}
