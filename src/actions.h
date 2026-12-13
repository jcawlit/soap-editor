/* actions.h — everything a key can do. Each action is `void act_x(TrimEditor *)`
 * and is bound to keys in keymap.c's tables. Fallback actions (typing into a
 * buffer or the prompt) also receive the key.
 */
#ifndef TRIM_ACTIONS_H
#define TRIM_ACTIONS_H

#include "trim.h"

/* Motions (NORMAL, VISUAL; arrows also in INSERT) */
void act_left(TrimEditor *ed);
void act_right(TrimEditor *ed);
void act_up(TrimEditor *ed);
void act_down(TrimEditor *ed);
void act_word_next(TrimEditor *ed);
void act_word_prev(TrimEditor *ed);
void act_line_start(TrimEditor *ed);
void act_line_end(TrimEditor *ed);
void act_top(TrimEditor *ed);
void act_bottom(TrimEditor *ed);
void act_half_down(TrimEditor *ed);
void act_half_up(TrimEditor *ed);

/* The count typed before a key (10dd), or 1. */
static inline size_t act_count(const TrimEditor *ed) { return ed->count ? ed->count : 1; }

/* NORMAL-mode editing */
void act_insert(TrimEditor *ed);
void act_append(TrimEditor *ed);
void act_insert_start(TrimEditor *ed);
void act_append_end(TrimEditor *ed);
void act_open_below(TrimEditor *ed);
void act_open_above(TrimEditor *ed);
void act_delete_char(TrimEditor *ed);
void act_delete_line(TrimEditor *ed);
void act_yank_line(TrimEditor *ed);
void act_paste(TrimEditor *ed);
void act_undo(TrimEditor *ed);
void act_redo(TrimEditor *ed);
void act_visual(TrimEditor *ed);
void act_visual_line(TrimEditor *ed);
void act_search_next(TrimEditor *ed);
void act_search_prev(TrimEditor *ed);
void act_search_prompt(TrimEditor *ed);
void act_command_prompt(TrimEditor *ed);
void act_quit_hint(TrimEditor *ed);

/* VISUAL */
void act_visual_yank(TrimEditor *ed);
void act_visual_delete(TrimEditor *ed);
void act_to_normal(TrimEditor *ed);

/* INSERT */
void act_insert_escape(TrimEditor *ed);
void act_insert_backspace(TrimEditor *ed);
void act_insert_delete(TrimEditor *ed);
void act_insert_newline(TrimEditor *ed);
void act_insert_tab(TrimEditor *ed);
void act_insert_key(TrimEditor *ed, int key);      /* fallback: type a char */

/* ':' and '/' prompt */
void act_prompt_submit(TrimEditor *ed);
void act_prompt_cancel(TrimEditor *ed);
void act_prompt_backspace(TrimEditor *ed);
void act_prompt_key(TrimEditor *ed, int key);      /* fallback: type a char */

/* UI: focus, sidebar, tabs, workspaces */
void act_focus_left(TrimEditor *ed);
void act_focus_right(TrimEditor *ed);
void act_toggle_sidebar(TrimEditor *ed);
void act_tab_next(TrimEditor *ed);
void act_tab_prev(TrimEditor *ed);
void act_ws_next(TrimEditor *ed);
void act_ws_prev(TrimEditor *ed);

/* C lookups and read-only tool tabs (actions_tools.c) */
void act_lookup_man(TrimEditor *ed);
void act_goto_def(TrimEditor *ed);
void act_follow(TrimEditor *ed);
void act_close_tool(TrimEditor *ed);
void act_term_leave(TrimEditor *ed);
void act_open_terminal(TrimEditor *ed);

/* Reindenting (actions_indent.c) */
void act_visual_reindent(TrimEditor *ed);
void act_reindent_lines(TrimEditor *ed);

/* TREE (sidebar focused) */
void act_tree_down(TrimEditor *ed);
void act_tree_up(TrimEditor *ed);
void act_tree_open(TrimEditor *ed);
void act_tree_toggle_hidden(TrimEditor *ed);

#endif
