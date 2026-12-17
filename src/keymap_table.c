/* keymap_table.c — every remappable action and its default keys. One row
 * per action: its name is what keys.conf uses (see keymap.h). */
#include "keymap.h"

#include "actions.h"
#include "editor_changes.h"
#include "editor_find.h"
#include "editor_grep.h"
#include "results.h"

#define N KM_BIT(KM_NORMAL)
#define V KM_BIT(KM_VISUAL)
#define T KM_BIT(KM_TREE)
#define TM KM_BIT(KM_TERM)
#define I KM_BIT(KM_INSERT)
#define OP KM_OPERATOR
#define LATER KM_LATER /* use it on new rows: see keyconf.h */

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
    { "word_end",       act_word_end,           N | V, "e",        "End of word" },
    { "first_nonblank", act_first_nonblank,     N | V, "^",        "First non-blank character" },
    { "match_pair",     act_match_pair,         N | V, "%",        "Matching ( ) [ ] { }" },
    { "find_char",      act_find,               N | V, "f",        "To the next <char> on the line" },
    { "find_char_back", act_find_back,          N | V, "F",        "To the previous <char> on the line" },
    { "till_char",      act_till,               N | V, "t",        "Just before the next <char>" },
    { "till_char_back", act_till_back,          N | V, "T",        "Just after the previous <char>" },
    { "repeat_find",    act_repeat_find,        N | V, ";",        "Repeat the last f t F T" },
    { "repeat_find_back", act_repeat_find_back, N | V, ",",        "Repeat f t F T the other way" },
    { "jump_back",      act_jump_back,          N,     "C-o",      "Back to where a jump started" },
    { "jump_forward",   act_jump_forward,       N,     "C-p",      "Forward again (C-i is Tab)" },
    { "insert",         act_insert,             N,     "i",        "Insert before cursor" },
    { "append",         act_append,             N,     "a",        "Insert after cursor (AI diff: accept this hunk)" },
    { "insert_start",   act_insert_start,       N,     "I",        "Insert at first non-blank" },
    { "append_end",     act_append_end,         N,     "A",        "Insert at end of line (AI diff: accept the file)" },
    { "open_below",     act_open_below,         N,     "o",        "Open line below" },
    { "open_above",     act_open_above,         N,     "O",        "Open line above" },
    { "delete_char",    act_delete_char,        N,     "x Del",    "Delete character (AI diff: reject this hunk)" },
    { "delete_line",    act_delete_line,        N,     "dd",       "Delete line" },
    { "yank_line",      act_yank_line,          N,     "yy",       "Yank line (also to the clipboard)" },
    { "op_delete",      act_op_delete,          N | OP, "d",       "Delete over a motion: dw d$ diw di(" },
    { "op_change",      act_op_change,          N | OP, "c",       "Change over a motion: cw cc ciw ci\"" },
    { "op_yank",        act_op_yank,            N | OP, "y",       "Yank over a motion: yw y$ yiw" },
    { "delete_to_end",  act_delete_to_end,      N,     "D",        "Delete to end of line" },
    { "change_to_end",  act_change_to_end,      N,     "C",        "Change to end of line" },
    { "replace_char",   act_replace_char,       N,     "r",        "Replace the character with <char> (AI diff: reject and say why)" },
    { "replace_mode",   act_replace_mode,       N,     "R",        "REPLACE: typing overwrites" },
    { "join",           act_join,               N,     "J",        "Join the line below" },
    { "paste",          act_paste,              N,     "p",        "Paste" },
    { "paste_before",   act_paste_before,       N,     "P",        "Paste before the cursor" },
    { "repeat",         act_repeat,             N | LATER, ".", "Repeat the last change" },
    { "undo",           act_undo,               N,     "u",        "Undo" },
    { "redo",           act_redo,               N,     "C-r",      "Redo" },
    { "visual",         act_visual,             N,     "v",        "Visual mode" },
    { "visual_line",    act_visual_line,        N,     "V",        "Visual line mode" },
    { "search",         act_search_prompt,      N,     "/",        "Search forward" },
    { "search_next",    act_search_next,        N,     "n",        "Next match" },
    { "search_prev",    act_search_prev,        N,     "N",        "Previous match" },
    { "clear_search",   act_clear_search,       N | LATER, "Esc", "Stop highlighting search matches" },
    { "change_next",    act_change_next,        N | LATER, "]c",   "Next line changed since the commit (AI diff: next hunk)" },
    { "change_prev",    act_change_prev,        N | LATER, "[c",   "Previous changed line (AI diff: previous hunk)" },
    { "find_file",      act_find_file,          N | T | LATER, "C-f", "Find a file by a few letters of its name" },
    { "man_lookup",     act_lookup_man,         N,     "K",        "man page for the word under cursor" },
    { "goto_definition", act_goto_def,          N,     "gd",       "Go to C definition" },
    { "find_uses",      act_find_uses,          N | LATER, "gr",   "Every use of the word under the cursor, in all files" },
    { "result_next",    act_result_next,        N | T | LATER, "M-n", "Next :grep / gr / :make result (in the list: n)" },
    { "result_prev",    act_result_prev,        N | T | LATER, "M-p", "Previous result (in the list: p)" },
    { "follow",         act_follow,             N,     "Enter",    "Jump from :funcs / *output* line; AI Prompt: send" },
    { "goto_file",      act_goto_file,          N | LATER, "gf",   "From a diff (git's or the AI's): the file, at this line" },
    { "close_tool",     act_close_tool,         N,     "q",        "Close a read-only window (wiki: go back)" },
    { "reindent_lines", act_reindent_lines,     N,     "==",       "Reindent line (5== for 5 lines)" },
    { "terminal",       act_open_terminal,      N | T, "C-t",      "Open a terminal in a split" },
    { "command",        act_command_prompt,     N | V | T, ":",    "Command line (VISUAL: :s works on the selection)" },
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
    { "quit_hint",      act_quit_hint,          N | T, "C-c",      "Stop the AI and its command, or :grep; else: how to quit" },
    { "ai_send",        act_ai_send,            N | LATER, "gas",  "AI: send the Prompt (Enter in it does too)" },
    { "ai_mode",        act_ai_mode,            N | LATER, "gam",  "AI: switch between RUN (edits you review) and SCOPE (the Brief)" },
    { "ai_land",        act_ai_land,            N | LATER, "gal",  "AI: land all its edits in your files" },
    { "ai_drop",        act_ai_drop,            N | LATER, "gax",  "AI: drop all its edits (asks first)" },
    { "ai_mission",     act_ai_mission,         N | LATER, "gm",   "AI: show or hide Mission & Map" },
    { "ai_review_land", act_ai_review_land,     N | LATER, "L",    "AI, in its diff: land all its edits" },
    { "ai_review_drop", act_ai_review_drop,     N | LATER, "X",    "AI, in its diff: drop all its edits (asks first)" },
    { "ai_context",     act_ai_context,         N | LATER, "gac",  "AI: what is pinned: dd drops one, q closes" },
    { "ai_fold",        act_ai_fold,            N | LATER, "za",   "AI Transcript: open / close a tool call" },
    { "yank",           act_visual_yank,        V,     "y",        "Yank selection" },
    { "delete",         act_visual_delete,      V,     "d x",      "Delete selection" },
    { "cancel",         act_to_normal,          V,     "Esc v V",  "Back to NORMAL" },
    { "reindent",       act_visual_reindent,    V,     "=",        "Reindent selected lines" },
    { "change",         act_visual_change,      V,     "c s",      "Change the selection" },
    { "put",            act_visual_put,         V,     "p P",      "Replace the selection with the register" },
    { "block_down",     act_block_down,         V | LATER, "J", "Move the selected lines down" },
    { "block_up",       act_block_up,           V | LATER, "K", "Move the selected lines up" },
    { "block_left",     act_block_left,         V | LATER, "H", "Move the selected lines one indent left" },
    { "block_right",    act_block_right,        V | LATER, "L", "Move the selected lines one indent right" },
    { "escape",         act_insert_escape,      I,     "Esc",      "Back to NORMAL (e.g. Esc jj)" },
    { "backspace",      act_insert_backspace,   I,     "BS C-h",   "Delete before cursor" },
    { "delete_forward", act_insert_delete,      I,     "Del",      "Delete under cursor" },
    { "newline",        act_insert_newline,     I,     "Enter",    "New line (keeps indent); in the AI Prompt it sends" },
    { "line_break",     act_insert_line_break,  I,     "C-j M-Enter", "New line (keeps indent), also in the AI Prompt" },
    { "indent",         act_insert_tab,         I,     "Tab",      "Indent with spaces" },
    { "ai_stop",        act_ai_stop,            I | LATER, "C-c", "AI: stop the answer or command" },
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
    { "tree_create",    act_tree_create,        T,     "a",        "New file (end with / for a folder)" },
    { "tree_rename",    act_tree_rename,        T,     "r",        "Rename / move the selection" },
    { "tree_delete",    act_tree_delete,        T,     "d",        "Delete the selection" },
    { "tree_rescan",    act_tree_rescan,        T,     "R",        "Reread the folders from disk" },
    { "git_changes",    act_git_changes,        T,     "c",        "List only the git changes / all files" },
    { "git_stage",      act_git_stage,          T,     "s",        "git: stage / unstage the selection" },
    { "git_diff",       act_git_diff,           T,     "v",        "git: diff of the selection" },
    { "tree_root",      act_tree_root,          T | LATER, "C",    "This workspace works in the selected folder" },
    { "tree_root_up",   act_tree_root_up,       T | LATER, "-",    "This workspace works one folder up" },
    { "term_leave",     act_term_leave,         TM,    "C-\\",    "Terminal: back to NORMAL" },
};

#undef N
#undef V
#undef T
#undef TM
#undef I
#undef OP
#undef LATER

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

