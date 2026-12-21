/* actions.h — everything a key can do. Each action is `void act_x(SoapEditor *)`
 * and is bound to keys in keymap_table.c's table. Fallback actions (typing into a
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
void act_word_end(SoapEditor *ed);
void act_WORD_next(SoapEditor *ed);
void act_WORD_prev(SoapEditor *ed);
void act_WORD_end(SoapEditor *ed);
void act_para_next(SoapEditor *ed);
void act_para_prev(SoapEditor *ed);
void act_scroll_center(SoapEditor *ed);     /* zz */
void act_scroll_top(SoapEditor *ed);        /* zt */
void act_scroll_bottom(SoapEditor *ed);     /* zb */
void act_visual_swap(SoapEditor *ed);       /* o in VISUAL */
void act_mark_set(SoapEditor *ed);          /* m<a-z> */
void act_mark_goto(SoapEditor *ed);         /* '<a-z> / `<a-z> */
void act_first_nonblank(SoapEditor *ed);
void act_match_pair(SoapEditor *ed);
void act_find(SoapEditor *ed);              /* f t F T wait for a character */
void act_find_back(SoapEditor *ed);
void act_till(SoapEditor *ed);
void act_till_back(SoapEditor *ed);
void act_repeat_find(SoapEditor *ed);       /* ; */
void act_repeat_find_back(SoapEditor *ed);  /* , */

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
void act_sub_char(SoapEditor *ed);          /* s */
void act_sub_line(SoapEditor *ed);          /* S */
void act_toggle_case(SoapEditor *ed);       /* ~ */
void act_visual_toggle_case(SoapEditor *ed); /* ~ in VISUAL */
void act_inc_number(SoapEditor *ed);        /* Ctrl+a */
void act_dec_number(SoapEditor *ed);        /* Ctrl+x */
void act_macro_play(SoapEditor *ed);        /* @<a-z> / @@ */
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
void act_search_back_prompt(SoapEditor *ed);
void act_search_word(SoapEditor *ed);
void act_search_word_back(SoapEditor *ed);
void act_command_prompt(SoapEditor *ed);
void act_quit_hint(SoapEditor *ed);

/* Operators d c y (operator.c) and the edits in actions_change.c */
void act_op_delete(SoapEditor *ed);
void act_op_change(SoapEditor *ed);
void act_op_yank(SoapEditor *ed);
void act_delete_to_end(SoapEditor *ed);     /* D */
void act_change_to_end(SoapEditor *ed);     /* C */
void act_replace_char(SoapEditor *ed);      /* r */
void act_replace_mode(SoapEditor *ed);      /* R */
void act_join(SoapEditor *ed);              /* J */
void act_paste_before(SoapEditor *ed);
void act_paste_deleted(SoapEditor *ed);
void act_review(SoapEditor *ed); /* review.c */
void act_paste_deleted_before(SoapEditor *ed);      /* P */
void act_visual_change(SoapEditor *ed);     /* VISUAL c */
void act_visual_put(SoapEditor *ed);        /* VISUAL p */
void act_paste_text(SoapEditor *ed, const char *text, size_t len); /* terminal paste */

/* Jump list (jumps.c) */
void act_jump_back(SoapEditor *ed);         /* Ctrl+o */
void act_jump_forward(SoapEditor *ed);

/* VISUAL */
void act_visual_yank(SoapEditor *ed);
void act_visual_delete(SoapEditor *ed);
void act_to_normal(SoapEditor *ed);

/* INSERT */
void act_insert_escape(SoapEditor *ed);
void act_insert_backspace(SoapEditor *ed);
void act_insert_delete(SoapEditor *ed);
void act_insert_newline(SoapEditor *ed);
void act_insert_line_break(SoapEditor *ed); /* the same, but never sends the AI Prompt */
void act_insert_tab(SoapEditor *ed);
void act_insert_key(SoapEditor *ed, int key);      /* fallback: type a char */

/* ':' and '/' prompt */
void act_prompt_submit(SoapEditor *ed);
void act_prompt_cancel(SoapEditor *ed);
void act_prompt_backspace(SoapEditor *ed);
void act_prompt_complete(SoapEditor *ed);          /* Tab in the ':' prompt */
void act_prompt_complete_back(SoapEditor *ed);     /* S-Tab */
void act_prompt_key(SoapEditor *ed, int key);      /* fallback: type a char */
void act_prompt_older(SoapEditor *ed);             /* Up: history (history.c) */
void act_open_prompt(SoapEditor *ed, Mode kind);   /* MODE_COMMAND / MODE_SEARCH */
void search_cancel(SoapEditor *ed);                /* back to where / was pressed */
void search_preview(SoapEditor *ed);               /* jump to what is typed so far */
void act_clear_search(SoapEditor *ed);             /* Esc: no more highlighting */
void act_prompt_newer(SoapEditor *ed);             /* Down */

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
void act_window_last(SoapEditor *ed);
void act_zoom(SoapEditor *ed);
void act_ws_1(SoapEditor *ed);
void act_ws_2(SoapEditor *ed);
void act_ws_3(SoapEditor *ed);
void act_ws_4(SoapEditor *ed);
void act_ws_5(SoapEditor *ed);
void act_ws_6(SoapEditor *ed);
void act_ws_7(SoapEditor *ed);
void act_ws_8(SoapEditor *ed);
void act_ws_9(SoapEditor *ed);
void act_ws_new(SoapEditor *ed);            /* Alt+t */
int focus_workspace(SoapEditor *ed, size_t n); /* 1 = the first; -1 + message */
void focus_leave(SoapEditor *ed);  /* before the focus goes to another window... */
void focus_arrive(SoapEditor *ed); /* ...and after: in NORMAL */
void focus_close(SoapEditor *ed);  /* close this window; back to the one before it */
void focus_track(SoapEditor *ed); /* around every key: which window was before this one? */

/* C lookups and read-only tool tabs (actions_tools.c) */
void act_lookup_man(SoapEditor *ed);
void act_goto_def(SoapEditor *ed);
void act_follow(SoapEditor *ed);
void act_goto_file(SoapEditor *ed);
void act_close_tool(SoapEditor *ed);
void act_term_leave(SoapEditor *ed);
void act_stop_typing(SoapEditor *ed);
void act_open_terminal(SoapEditor *ed);

/* Reindenting (actions_indent.c) */
void act_visual_reindent(SoapEditor *ed);
void act_reindent_lines(SoapEditor *ed);
void act_comment_lines(SoapEditor *ed);  /* actions_comment.c */
void act_visual_comment(SoapEditor *ed);

/* TREE (sidebar focused) */
void act_tree_down(SoapEditor *ed);
void act_tree_up(SoapEditor *ed);
void act_tree_open(SoapEditor *ed);
void act_tree_root(SoapEditor *ed);
void act_tree_root_up(SoapEditor *ed);
void act_tree_toggle_hidden(SoapEditor *ed);
void act_tree_create(SoapEditor *ed);       /* sidebar file ops (commands_files.c) */
void act_tree_rename(SoapEditor *ed);
void act_tree_delete(SoapEditor *ed);
void act_tree_rescan(SoapEditor *ed);
void act_repeat(SoapEditor *ed);            /* "." (repeat.c) */
void act_block_down(SoapEditor *ed);        /* VISUAL J K H L (actions_block.c) */
void act_block_up(SoapEditor *ed);
void act_block_left(SoapEditor *ed);
void act_block_right(SoapEditor *ed);
void act_indent_line(SoapEditor *ed);       /* >> */
void act_dedent_line(SoapEditor *ed);       /* << */
void act_git_changes(SoapEditor *ed);       /* git in the sidebar (editor_git.c) */
void act_git_stage(SoapEditor *ed);
void act_git_diff(SoapEditor *ed);

/* Review actions (review.c) */
void act_review_accept_all(SoapEditor *ed); /* L, in a review diff */
void act_review_reject_all(SoapEditor *ed); /* X, in a review diff */

#endif
