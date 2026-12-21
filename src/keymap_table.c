/* keymap_table.c — every remappable action and its default keys. One row
 * per action: its name is what keys.conf uses (see keymap.h). */
#include "keymap.h"

#include "actions.h"
#include "editor_changes.h"
#include "editor_find.h"
#include "editor_grep.h"
#include "needs.h"
#include "results.h"
#include "vibe.h"

#define N KM_BIT(KM_NORMAL)
#define V KM_BIT(KM_VISUAL)
#define T KM_BIT(KM_TREE)
#define TM KM_BIT(KM_TERM)
#define I KM_BIT(KM_INSERT)
#define OP KM_OPERATOR
#define LATER KM_LATER /* use it on new rows: see keyconf.h */
#define EVERY (N | V | T | TM | I | LATER)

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
    { "word_end",       act_word_end,           N | V | LATER, "e",        "End of word" },
    { "WORD_next",      act_WORD_next,          N | V | LATER, "W",        "Next whitespace-delimited WORD" },
    { "WORD_prev",      act_WORD_prev,          N | V | LATER, "B",        "Previous whitespace-delimited WORD" },
    { "WORD_end",       act_WORD_end,           N | V | LATER, "E",        "End of WORD" },
    { "para_next",      act_para_next,          N | V | LATER, "}",        "Next paragraph" },
    { "para_prev",      act_para_prev,          N | V | LATER, "{",        "Previous paragraph" },
    { "scroll_center",  act_scroll_center,      N | LATER,     "zz",       "Center cursor line on screen" },
    { "scroll_top",     act_scroll_top,         N | LATER,     "zt",       "Scroll cursor line to top" },
    { "scroll_bottom",  act_scroll_bottom,      N | LATER,     "zb",       "Scroll cursor line to bottom" },
    { "mark_set",       act_mark_set,           N | LATER,     "m",        "Set local mark m<a-z>" },
    { "mark_goto",      act_mark_goto,          N | LATER,     "' `",      "Jump to local mark '<a-z>" },
    { "first_nonblank", act_first_nonblank,     N | V | LATER, "^",        "First non-blank character" },
    { "match_pair",     act_match_pair,         N | V | LATER, "%",        "Matching ( ) [ ] { }" },
    { "find_char",      act_find,               N | V | LATER, "f",        "To the next <char> on the line" },
    { "find_char_back", act_find_back,          N | V | LATER, "F",        "To the previous <char> on the line" },
    { "till_char",      act_till,               N | V | LATER, "t",        "Just before the next <char>" },
    { "till_char_back", act_till_back,          N | V | LATER, "T",        "Just after the previous <char>" },
    { "repeat_find",    act_repeat_find,        N | V | LATER, ";",        "Repeat the last f t F T" },
    { "repeat_find_back", act_repeat_find_back, N | V | LATER, ",",        "Repeat f t F T the other way" },
    { "jump_back",      act_jump_back,          N | LATER,     "C-o",      "Back to where a jump started" },
    { "jump_forward",   act_jump_forward,       N | LATER,     "C-p",      "Forward again (C-i is Tab)" },
    { "insert",         act_insert,             N,     "i",        "Insert before cursor" },
    { "append",         act_append,             N,     "a",        "Insert after cursor (in a review: accept this change)" },
    { "insert_start",   act_insert_start,       N | LATER,     "I",        "Insert at first non-blank" },
    { "append_end",     act_append_end,         N | LATER,     "A",        "Insert at end of line (in a review: accept the file)" },
    { "open_below",     act_open_below,         N,     "o",        "Open line below" },
    { "open_above",     act_open_above,         N,     "O",        "Open line above" },
    { "delete_char",    act_delete_char,        N,     "x Del",    "Delete character (in a review: reject this hunk)" },
    { "sub_char",       act_sub_char,           N | LATER, "s",    "Substitute character(s)" },
    { "sub_line",       act_sub_line,           N | LATER, "S",    "Substitute whole line(s)" },
    { "toggle_case",    act_toggle_case,        N | LATER, "~",    "Toggle letter case" },
    { "inc_number",     act_inc_number,         N | LATER, "C-a",  "Increment number under/after cursor" },
    { "dec_number",     act_dec_number,         N | LATER, "C-x",  "Decrement number under/after cursor" },
    { "indent_line",    act_indent_line,        N | LATER, ">>",   "Indent line(s)" },
    { "dedent_line",    act_dedent_line,        N | LATER, "<<",   "Dedent line(s)" },
    { "macro_play",     act_macro_play,         N | LATER, "@",    "Replay recorded macro @<a-z> or @@" },
    { "delete_line",    act_delete_line,        N,     "dd",       "Delete line" },
    { "yank_line",      act_yank_line,          N,     "yy",       "Yank line (also to the clipboard)" },
    { "op_delete",      act_op_delete,          N | OP | LATER, "d",       "Delete over a motion: dw d$ diw di(" },
    { "op_change",      act_op_change,          N | OP | LATER, "c",       "Change over a motion: cw cc ciw ci\"" },
    { "op_yank",        act_op_yank,            N | OP | LATER, "y",       "Yank over a motion: yw y$ yiw" },
    { "delete_to_end",  act_delete_to_end,      N | LATER,     "D",        "Delete to end of line" },
    { "change_to_end",  act_change_to_end,      N | LATER,     "C",        "Change to end of line" },
    { "replace_char",   act_replace_char,       N | LATER,     "r",        "Replace the character with <char> (AI diff: reject and say why)" },
    { "replace_mode",   act_replace_mode,       N | LATER,     "R",        "REPLACE: typing overwrites" },
    { "join",           act_join,               N | LATER,     "J",        "Join the line below" },
    { "paste",          act_paste,              N,     "p",        "Paste the last yank, or what another program copied since" },
    { "paste_before",   act_paste_before,       N | LATER,     "P",        "Paste before the cursor" },
    { "paste_deleted",  act_paste_deleted,      N | LATER, "gp",   "Paste what you deleted last" },
    { "paste_deleted_before", act_paste_deleted_before, N | LATER, "gP", "Paste it before the cursor" },
    { "repeat",         act_repeat,             N | LATER, ".", "Repeat the last change" },
    { "undo",           act_undo,               N,     "u",        "Undo" },
    { "redo",           act_redo,               N,     "C-r",      "Redo" },
    { "visual",         act_visual,             N,     "v",        "Visual mode" },
    { "visual_line",    act_visual_line,        N,     "V",        "Visual line mode" },
    { "search",         act_search_prompt,      N,     "/",        "Search forward" },
    { "search_back",    act_search_back_prompt, N | LATER, "?",    "Search backward" },
    { "search_word",    act_search_word,        N | LATER, "*",    "Search forward for word under cursor" },
    { "search_word_back", act_search_word_back, N | LATER, "Hash", "Search backward for word under cursor" },
    { "search_next",    act_search_next,        N,     "n",        "Next match" },
    { "search_prev",    act_search_prev,        N,     "N",        "Previous match" },
    { "clear_search",   act_clear_search,       N | LATER, "Esc", "Stop highlighting search matches" },
    { "change_next",    act_change_next,        N | LATER, "]c",   "Next line changed since the commit (in a review: next change)" },
    { "change_prev",    act_change_prev,        N | LATER, "[c",   "Previous changed line (in a review: previous change)" },
    { "find_file",      act_find_file,          N | T | LATER, "C-f", "Find a file by a few letters of its name" },
    { "man_lookup",     act_lookup_man,         N,     "K",        "man page for the word under cursor" },
    { "goto_definition", act_goto_def,          N,     "gd",       "Go to C definition" },
    { "find_uses",      act_find_uses,          N | LATER, "gr",   "Every use of the word under the cursor, in all files" },
    { "result_next",    act_result_next,        N | T | LATER, "M-n", "Next :grep / gr / :make result (in the list: n)" },
    { "result_prev",    act_result_prev,        N | T | LATER, "M-p", "Previous result (in the list: p)" },
    { "follow",         act_follow,             N,     "Enter",    "Jump from :funcs / *output* line; AI Prompt: send" },
    { "goto_file",      act_goto_file,          N | LATER, "gf",   "From a diff (git's or the AI's): the file, at this line" },
    { "close_tool",     act_close_tool,         N,     "q",        "Close read-only window (wiki: back), or record macro q<a-z>" },
    { "send_to_agent",  act_send_to_agent,      N | V | LATER, "gs", "Send @file:line(s) to this workspace's agent terminal" },
    { "send_snippet",   act_send_snippet,       N | V | LATER, "gS", "Send @file:line(s) + code block to the agent terminal" },
    { "reindent_lines", act_reindent_lines,     N | LATER,     "==",       "Reindent line (5== for 5 lines)" },
    { "comment_lines",  act_comment_lines,      N | LATER, "gcc",  "Comment the line out / back in (5gcc for 5 lines)" },
    { "terminal",       act_open_terminal,      N | T | LATER, "C-t",      "Open a terminal in a split" },
    { "command",        act_command_prompt,     N | V | T, ":",    "Command line (VISUAL: :s works on the selection)" },
    { "focus_left",     act_focus_left,         N | T | TM, "C-h", "Focus the window to the left (sidebar too)" },
    { "focus_down",     act_focus_down,         N | T | TM | LATER, "C-j", "Focus the window below" },
    { "focus_up",       act_focus_up,           N | T | TM | LATER, "C-k", "Focus the window above" },
    { "focus_right",    act_focus_right,        N | T | TM, "C-l", "Focus the window to the right" },
    /* the same four from every mode (Ctrl+h / Ctrl+j mean something else while typing) */
    { "window_left",    act_focus_left,         EVERY, "M-h",      "Go to the window on the left (sidebar too), from any mode" },
    { "window_down",    act_focus_down,         EVERY, "M-j",      "Go to the window below" },
    { "window_up",      act_focus_up,           EVERY, "M-k",      "Go to the window above" },
    { "window_right",   act_focus_right,        EVERY, "M-l",      "Go to the window on the right" },
    { "window_last",    act_window_last,        EVERY, "M-o",      "Back to the window you were in before, in any workspace" },
    { "zoom",           act_zoom,               EVERY, "M-z",      "This window alone on the screen / all of them again" },
    { "review",         act_review,             EVERY, "M-r",      "What the agent changed: look through it, accept or reject" },
    { "needs",          act_needs,              EVERY, "M-w",      "What needs me? Every workspace: waiting, finished, at work" },
    { "workspace_1",    act_ws_1,               EVERY, "M-1",      "Go to workspace 1" },
    { "workspace_2",    act_ws_2,               EVERY, "M-2",      "Go to workspace 2" },
    { "workspace_3",    act_ws_3,               EVERY, "M-3",      "Go to workspace 3" },
    { "workspace_4",    act_ws_4,               EVERY, "M-4",      "Go to workspace 4" },
    { "workspace_5",    act_ws_5,               EVERY, "M-5",      "Go to workspace 5" },
    { "workspace_6",    act_ws_6,               EVERY, "M-6",      "Go to workspace 6" },
    { "workspace_7",    act_ws_7,               EVERY, "M-7",      "Go to workspace 7" },
    { "workspace_8",    act_ws_8,               EVERY, "M-8",      "Go to workspace 8" },
    { "workspace_9",    act_ws_9,               EVERY, "M-9",      "Go to workspace 9" },
    { "workspace_left", act_ws_prev,            EVERY, "M-u",      "Previous workspace, from any mode" },
    { "workspace_right", act_ws_next,           EVERY, "M-i",      "Next workspace, from any mode" },
    { "workspace_new",  act_ws_new,             EVERY, "M-t",      "New workspace, from any mode" },
    { "agent_toggle",   act_agent_toggle,       EVERY, "M-g",      "Toggle focus between agent terminal and code pane" },
    { "stop_typing",    act_stop_typing,        EVERY, "M-e",      "Stop typing (NORMAL: scroll, search, yank); in a terminal again to type on" },
    { "command_line",   act_command_prompt,     EVERY, "M-;",      "Command line, from any mode" },
    { "docs",           act_docs,               EVERY, "M-m",      "Pick a Markdown file, newest first (:vibe shows it in the docs window)" },
    { "move_left",      act_move_left,          N | V | TM | I | LATER, "M-H", "Move the window left (Alt+Shift+h)" },
    { "move_down",      act_move_down,          N | V | TM | I | LATER, "M-J", "Move the window down (Alt+Shift+j)" },
    { "move_up",        act_move_up,            N | V | TM | I | LATER, "M-K", "Move the window up (Alt+Shift+k)" },
    { "move_right",     act_move_right,         N | V | TM | I | LATER, "M-L", "Move the window right (Alt+Shift+l)" },
    { "wider",          act_wider,              EVERY, "M->",      "Make the window wider" },
    { "narrower",       act_narrower,           EVERY, "M-<",      "Make the window narrower" },
    { "taller",         act_taller,             EVERY, "M-+",      "Make the window taller" },
    { "shorter",        act_shorter,            EVERY, "M--",      "Make the window shorter" },
    { "equalize",       act_equalize,           N | LATER,     "g=",       "Make all windows the same size" },
    { "toggle_sidebar", act_toggle_sidebar,     N | T, "C-b",      "Toggle sidebar" },
    { "window_next",    act_window_next,        N | T, "",         "Next window (no key by default)" },
    { "window_prev",    act_window_prev,        N | T, "",         "Previous window (no key by default)" },
    { "workspace_next", act_ws_next,            N | T, "Tab gt",   "Next workspace" },
    { "workspace_prev", act_ws_prev,            N | T, "S-Tab gT", "Previous workspace" },
    { "quit_hint",      act_quit_hint,          N | T, "C-c",      "Stop :grep; else: how to quit" },
    { "review_accept_all", act_review_accept_all, N | LATER, "L",  "In a review: accept everything" },
    { "review_reject_all", act_review_reject_all, N | LATER, "X",  "In a review: reject everything" },
    { "yank",           act_visual_yank,        V,     "y",        "Yank selection" },
    { "delete",         act_visual_delete,      V,     "d x",      "Delete selection" },
    { "cancel",         act_to_normal,          V,     "Esc v V",  "Back to NORMAL" },
    { "reindent",       act_visual_reindent,    V | LATER,     "=",        "Reindent selected lines" },
    { "comment",        act_visual_comment,     V | LATER, "gc",   "Comment the selected lines out / back in" },
    { "change",         act_visual_change,      V | LATER,     "c s",      "Change the selection" },
    { "put",            act_visual_put,         V | LATER,     "p P",      "Replace the selection with the register" },
    { "visual_swap",    act_visual_swap,        V | LATER, "o",    "Swap cursor and anchor end of selection" },
    { "visual_toggle_case", act_visual_toggle_case, V | LATER, "~", "Toggle case of selected text" },
    { "block_down",     act_block_down,         V | LATER, "J", "Move the selected lines down" },
    { "block_up",       act_block_up,           V | LATER, "K", "Move the selected lines up" },
    { "block_left",     act_block_left,         V | LATER, "< H", "Dedent selected lines" },
    { "block_right",    act_block_right,        V | LATER, "> L", "Indent selected lines" },
    { "escape",         act_insert_escape,      I,     "Esc",      "Back to NORMAL (e.g. Esc jj)" },
    { "backspace",      act_insert_backspace,   I,     "BS C-h",   "Delete before cursor" },
    { "delete_forward", act_insert_delete,      I,     "Del",      "Delete under cursor" },
    { "newline",        act_insert_newline,     I,     "Enter",    "New line (keeps indent)" },
    { "line_break",     act_insert_line_break,  I | LATER,     "C-j M-Enter", "New line (keeps indent)" },
    { "indent",         act_insert_tab,         I,     "Tab",      "Indent" },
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
    { "tree_create",    act_tree_create,        T | LATER,     "a",        "New file (end with / for a folder)" },
    { "tree_rename",    act_tree_rename,        T | LATER,     "r",        "Rename / move the selection" },
    { "tree_delete",    act_tree_delete,        T | LATER,     "d",        "Delete the selection" },
    { "tree_rescan",    act_tree_rescan,        T | LATER,     "R",        "Reread the folders from disk" },
    { "git_changes",    act_git_changes,        T | LATER,     "c",        "List only the git changes / all files" },
    { "git_stage",      act_git_stage,          T | LATER,     "s",        "git: stage / unstage the selection" },
    { "git_diff",       act_git_diff,           T | LATER,     "v",        "git: diff of the selection" },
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
#undef EVERY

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

