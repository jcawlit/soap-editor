/* ai_ui.h — AI mode's windows: the "ai" workspace, its Transcript and
 * Prompt, the status bar's part, and the mark on the workspace.
 *
 *   +------------+------------------+
 *   | Transcript | a file           |
 *   |            |                  |
 *   |            +------------------+
 *   +------------+ a tool: :wiki,   |
 *   | Prompt     | :ai inspect, ... |
 *   +------------+------------------+
 *
 * The right column starts with the file that had the focus when :ai was
 * typed. If there was none it is made when something opens, and it goes
 * when its last window is closed.
 *
 * The workspace is the one that shows the Transcript or the Prompt, whatever
 * its name or number. Except for ai_ui_open() and ai_ui_show_log(), nothing
 * here moves the focus without being asked.
 */
#ifndef SOAP_AI_UI_H
#define SOAP_AI_UI_H

#include "ai_strbuf.h"
#include "soap.h"

struct AiSession;
/* The session holds one reference to each of its buffers, so a draft or the
 * conversation outlives its window. */
int ai_ui_make_buffers(struct AiSession *ai);  /* 0, or -1: then drop them */
void ai_ui_drop_buffers(struct AiSession *ai);

int ai_ui_open(SoapEditor *ed);              /* go there, or build it; 0, or -1 + message */
int ai_ui_on_screen(const SoapEditor *ed);   /* is it the active workspace? */
void ai_ui_focus_prompt(SoapEditor *ed);     /* when it is on screen */
/* A file is about to open: if the Transcript or the Prompt has the focus,
 * move it to the right column so they stay. 0, or -1 + message. */
int ai_ui_focus_viewport(SoapEditor *ed);
/* A tool is about to open: focus a window for it in the right column, one
 * that is empty or has another tool's text, else a new one. 1, or -1 +
 * message; 0 = the AI workspace is not on screen: nothing done. */
int ai_ui_tool_window(SoapEditor *ed);
int ai_ui_show_log(SoapEditor *ed, const char *text, size_t len); /* as a tool */

/* ai_text.c: the Transcript. A cursor at its bottom follows the text. */
void ai_ui_append(SoapEditor *ed, const char *text, size_t len);
void ai_ui_add_block(SoapEditor *ed);        /* the chat's newest block */
void ai_ui_rebuild(SoapEditor *ed);          /* all of it, from the chat */
void ai_ui_to_end(SoapEditor *ed);

void ai_ui_clear_prompt(SoapEditor *ed);     /* u brings the text back */
int ai_ui_add_to_prompt(SoapEditor *ed, const char *text, size_t len); /* 0 or -1 */

/* ai_bars.c: "[AI model · ~12k tok] ", or "" when there is nothing to show. */
void ai_ui_status(const SoapEditor *ed, char *out, size_t cap);
/* What goes after a window's name in its title bar, in at most `room`
 * columns: the Prompt's keys, "streaming" on the Transcript, else "". */
void ai_ui_title(const SoapEditor *ed, const Buffer *b, int room, char *out, size_t cap);
void ai_ui_notify(SoapEditor *ed, int failed); /* a turn ended: mark the workspace */

#endif
