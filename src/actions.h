/* actions.h — everything a key can do. Each action is `void act_x(SoapEditor *)`
 * and is bound to keys in keymap.c's tables. Fallback actions (typing into a
 * buffer or the prompt) also receive the key.
 */
#ifndef SOAP_ACTIONS_H
#define SOAP_ACTIONS_H

#include "soap.h"

/* Motions (NORMAL, VISUAL; arrows also in INSERT) */
void act_left(SoapEditor *ed);
void act_right(SoapEditor *ed);
void act_up(SoapEditor *ed);
void act_down(SoapEditor *ed);
void act_word_next(SoapEditor *ed);
void act_word_prev(SoapEditor *ed);
void act_line_start(SoapEditor *ed);
void act_line_end(SoapEditor *ed);
void act_top(SoapEditor *ed);
void act_bottom(SoapEditor *ed);
void act_half_down(SoapEditor *ed);
void act_half_up(SoapEditor *ed);

/* The count typed before a key (10dd), or 1. */
static inline size_t act_count(const SoapEditor *ed) { return ed->count ? ed->count : 1; }

/* NORMAL-mode editing */
void act_insert(SoapEditor *ed);
void act_append(SoapEditor *ed);
void act_insert_start(SoapEditor *ed);
void act_append_end(SoapEditor *ed);
void act_open_below(SoapEditor *ed);
void act_open_above(SoapEditor *ed);
void act_delete_char(SoapEditor *ed);
void act_delete_line(SoapEditor *ed);
void act_yank_line(SoapEditor *ed);
void act_paste(SoapEditor *ed);
void act_undo(SoapEditor *ed);
void act_redo(SoapEditor *ed);
void act_visual(SoapEditor *ed);
void act_visual_line(SoapEditor *ed);
void act_search_next(SoapEditor *ed);
void act_search_prev(SoapEditor *ed);
void act_search_prompt(SoapEditor *ed);
void act_command_prompt(SoapEditor *ed);
void act_quit_hint(SoapEditor *ed);

/* VISUAL */
void act_visual_yank(SoapEditor *ed);
void act_visual_delete(SoapEditor *ed);
void act_to_normal(SoapEditor *ed);

/* INSERT */
void act_insert_escape(SoapEditor *ed);
void act_insert_backspace(SoapEditor *ed);
void act_insert_delete(SoapEditor *ed);
void act_insert_newline(SoapEditor *ed);
void act_insert_tab(SoapEditor *ed);
void act_insert_key(SoapEditor *ed, int key);      /* fallback: type a char */

/* ':' and '/' prompt */
void act_prompt_submit(SoapEditor *ed);
void act_prompt_cancel(SoapEditor *ed);
void act_prompt_backspace(SoapEditor *ed);
void act_prompt_complete(SoapEditor *ed);          /* Tab in the ':' prompt */
void act_prompt_complete_back(SoapEditor *ed);     /* S-Tab */
void act_prompt_key(SoapEditor *ed, int key);      /* fallback: type a char */

/* UI: focus, sidebar, tabs, workspaces */
void act_focus_left(SoapEditor *ed);
void act_focus_right(SoapEditor *ed);
void act_focus_up(SoapEditor *ed);
void act_focus_down(SoapEditor *ed);
void act_move_left(SoapEditor *ed);    /* windows: move, resize */
void act_move_right(SoapEditor *ed);
void act_move_up(SoapEditor *ed);
void act_move_down(SoapEditor *ed);
void act_wider(SoapEditor *ed);
void act_narrower(SoapEditor *ed);
void act_taller(SoapEditor *ed);
void act_shorter(SoapEditor *ed);
void act_equalize(SoapEditor *ed);
void act_toggle_sidebar(SoapEditor *ed);
void act_window_next(SoapEditor *ed);
void act_window_prev(SoapEditor *ed);
void act_ws_next(SoapEditor *ed);
void act_ws_prev(SoapEditor *ed);

/* C lookups and read-only tool tabs (actions_tools.c) */
void act_lookup_man(SoapEditor *ed);
void act_goto_def(SoapEditor *ed);
void act_follow(SoapEditor *ed);
void act_close_tool(SoapEditor *ed);
void act_term_leave(SoapEditor *ed);
void act_open_terminal(SoapEditor *ed);

/* Reindenting (actions_indent.c) */
void act_visual_reindent(SoapEditor *ed);
void act_reindent_lines(SoapEditor *ed);

/* TREE (sidebar focused) */
void act_tree_down(SoapEditor *ed);
void act_tree_up(SoapEditor *ed);
void act_tree_open(SoapEditor *ed);
void act_tree_toggle_hidden(SoapEditor *ed);

#endif
