/* ai_ui.h — AI mode's windows: the "ai" workspace, its Transcript and
 * Prompt, the status bar's part, and the mark on the workspace.
 *
 *   +------------+------------------+
 *   | Transcript | a file           |
 *   |            |                  |
 *   |            +------------------+
 *   +------------+ a tool: the Plan,|
 *   | Prompt     | the diff, gac... |
 *   +------------+------------------+
 *
 * The right column starts with the file that had the focus when :ai was
 * typed. If there was none it is made when something opens, and it goes
 * when its last window is closed.
 *
 * The workspace is the one that shows the Transcript or the Prompt, whatever
 * its name or number. Only functions that open something move the focus.
 */
#ifndef SOAP_AI_UI_H
#define SOAP_AI_UI_H

#include "ai_chat.h"
#include "ai_strbuf.h"
#include "layout.h"
#include "soap.h"

struct AiSession;
/* The session holds one reference to each of its buffers, so a draft or the
 * conversation outlives its window. */
int ai_ui_make_buffers(struct AiSession *ai);  /* 0, or -1: then drop them */
void ai_ui_drop_buffers(struct AiSession *ai);
/* An agent's own: its Transcript, log, diff and command, "*ai NAME*" and so
 * on ("" = the lead's). 0, or -1: then drop them. */
int ai_ui_agent_buffers(struct AiSession *part, const char *label);
void ai_ui_drop_agent_buffers(struct AiSession *part);

size_t ai_ui_pane_of(const Workspace *w, const Buffer *b); /* SIZE_MAX: not there */
size_t ai_ui_ws(const SoapEditor *ed);       /* the AI workspace's index, or SIZE_MAX */

/* ai_deck.c: the AI workspace, the Flight Deck. On the left Mission & Map;
 * on the right the viewer (the Spotlight, a file or a tool) over the
 * Transcript and the Prompt. Narrower than 120 columns there is no left
 * column; gm shows or hides it. */
int ai_ui_open(SoapEditor *ed);              /* go there, or build it; 0, or -1 + message */
int ai_ui_toggle_mission(SoapEditor *ed);    /* gm; 0, or -1 + message */
/* Show b in a viewer of the AI workspace, if it is on screen, without
 * moving the focus. Not over the focused window, the diff, the Brief, a
 * terminal or a file with unsaved edits: then it waits. */
void ai_ui_place(SoapEditor *ed, Buffer *b);

/* ai_spotlight.c: the Spotlight follows the AI's read_file, file_outline,
 * edit_file and write_file in its own copy of the project, until the user
 * moves in it; f follows again. */
void ai_spot_tool(SoapEditor *ed, const AiBlock *call, int failed); /* a call has run */
int ai_spot_show(SoapEditor *ed, const char *path, size_t len, size_t line); /* 0 or -1 */
void ai_spot_again(SoapEditor *ed);   /* another agent is in focus: its place, if it follows */
int ai_spot_follow(SoapEditor *ed);          /* f, :ai follow: on, or off again */
int ai_spot_paused(const SoapEditor *ed);    /* off, or the user has moved in it */
/* A key in the Spotlight's window: f is ai_spot_follow(). 1 if it was. */

/* ai_roster.c: Mission & Map, *ai:mission*: the Brief at a glance, the
 * tokens, and the files and commands the AI has been at. Enter on a file
 * shows it in the Spotlight, e edits the Brief, f is ai_spot_follow(). */
/* The AI has been at a file ('R' read, 'M' changed; line 0 = none) or
 * ran a command ('T'). */
void ai_mission_trail(SoapEditor *ed, char kind, const char *text, size_t len, size_t line);
int ai_ui_mission(SoapEditor *ed);           /* its text, if it changed: then 1 */
int ai_mission_key(SoapEditor *ed, void (*fn)(SoapEditor *)); /* 1 if the key was used */
int ai_spot_key(SoapEditor *ed, void (*fn)(SoapEditor *));
/* 1-6 in the Mission: that agent in focus. Before counts; 1 if it was. */
int ai_squad_key(SoapEditor *ed, int key);
int ai_ui_on_screen(const SoapEditor *ed);   /* is it the active workspace? */
int ai_ui_busy(const SoapEditor *ed);        /* is a turn going on? */
void ai_ui_focus_prompt(SoapEditor *ed);     /* when it is on screen */
/* A file is about to open: if the Transcript, the Prompt or the Mission has
 * the focus, move it to the viewer so they stay. 0, or -1 + message. */
int ai_ui_focus_viewport(SoapEditor *ed);
/* A tool is about to open: focus a viewer for it, one that is empty or has
 * another tool's text, else a new one. 1, or -1 + message; 0 = the AI
 * workspace is not on screen: nothing done. */
int ai_ui_tool_window(SoapEditor *ed);
int ai_ui_show(SoapEditor *ed, Buffer *b);   /* one of the session's, as a tool */

/* ai_text.c: text in these buffers. A cursor at the bottom follows it. */
void ai_ui_append(SoapEditor *ed, Buffer *b, const char *text, size_t len);
void ai_ui_set_text(SoapEditor *ed, Buffer *b, const char *text, size_t len); /* no undo */
int ai_ui_replace(SoapEditor *ed, Buffer *b, const char *text, size_t len); /* u undoes it */
void ai_ui_move_to(SoapEditor *ed, Buffer *b, Pos to); /* every window's cursor */
/* A call with all of its output goes to the log; the oldest go if it is full. */
void ai_ui_log(SoapEditor *ed, const AiBlock *call, const AiStrBuf *result);
void ai_ui_add_block(SoapEditor *ed);        /* the chat's newest block */
void ai_ui_update(SoapEditor *ed, size_t i); /* block i looks different now */
void ai_ui_rebuild(SoapEditor *ed);          /* all of it, from the chat */
void ai_ui_to_end(SoapEditor *ed);

void ai_ui_clear_prompt(SoapEditor *ed);     /* u brings the text back */
int ai_ui_add_to_prompt(SoapEditor *ed, const char *text, size_t len); /* 0 or -1 */

/* ai_mission.c: the Mission Brief's window, *ai:brief*. */
/* The window's text into ai->brief, if the user has changed it. 0, or -1 +
 * message: it has an error, and the last Brief that had none counts. */
int ai_brief_sync(SoapEditor *ed);
/* ai->brief has changed: its text into the window, now or once the user
 * stops typing there; the model knows it. */
void ai_brief_changed(SoapEditor *ed, int by_model);
int ai_ui_brief(SoapEditor *ed);             /* the text that waits; 0 = not now */
int ai_show_brief(SoapEditor *ed);           /* :ai brief; 0, or -1 + message */
int ai_show_scope(SoapEditor *ed);           /* :ai scope: SCOPE mode and the Brief */
int ai_show_run(SoapEditor *ed);             /* RUN mode and the diff */
/* The Brief for the next message, if the model does not have it as it is. */
void ai_put_brief(SoapEditor *ed, AiStrBuf *out);

/* ai_views.c: the drawer, the log. */
void ai_ui_drawer_refresh(SoapEditor *ed);   /* the pins have changed */
int ai_show_log(SoapEditor *ed);
int ai_toggle_drawer(SoapEditor *ed);
/* Some keys do something else in these windows: dd in the drawer, q in it
 * and in the Brief, a x r in the diff (ai_review.c). 1 if this was one of them. */
int ai_view_action(SoapEditor *ed, void (*fn)(SoapEditor *ed));

/* ai_bars.c: "[AI:RUN model · 3ctx · ~12k tok · 4hunks] ", or "" when there is nothing to show. */
void ai_ui_status(const SoapEditor *ed, char *out, size_t cap);
/* What goes after a window's name in its title bar, in at most `room`
 * columns: the Prompt's keys, "streaming" on the Transcript, else "". */
void ai_ui_title(const SoapEditor *ed, const Buffer *b, int room, char *out, size_t cap);
void ai_ui_notify(SoapEditor *ed, int failed); /* a turn ended: mark the workspace */
int ai_ui_mark(SoapEditor *ed, int alert);     /* ALERT_*, if it is not on screen; 1 = new */

#endif
