/* vibe.h — :vibe, a calm 2-pane Agent Cockpit: your CLI agent on the left,
 * a live Spotlight pane on the right that follows files & docs the agent
 * touches, plus gs / gS to send file:line or snippets straight to the agent.
 *
 *   ┌─────────────────┬─────────────────┐
 *   │                 │  live spotlight │  Follows git-changed files & docs
 *   │   CLI agent     │  (code / docs)  │  gs sends @path:line -> agent
 *   │                 │                 │  Alt+r reviews diffs, Ctrl+t shell
 *   └─────────────────┴─────────────────┘
 */
#ifndef SOAP_VIBE_H
#define SOAP_VIBE_H

#include "soap.h"

void act_docs(SoapEditor *ed);          /* Alt+m: pick a doc, newest first */
void act_send_to_agent(SoapEditor *ed); /* gs: send @path:line(s) to agent pane */
void act_send_snippet(SoapEditor *ed);  /* gS: send @path:line(s) + code block */
void act_agent_toggle(SoapEditor *ed);  /* Alt+g: jump to/from the agent pane */
void vibe_focus_docs(SoapEditor *ed);   /* go to the spotlight window, if any */
int vibe_tick(SoapEditor *ed);          /* with every look at the disk; 1 = redraw */

int doc_name(const char *path);         /* is it a Markdown file? */
long long doc_changed(const char *path); /* when, in ns; 0 = not a file */

#endif
