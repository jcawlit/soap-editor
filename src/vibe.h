/* vibe.h — :vibe, a workspace for working through an agent: it, the docs it
 * writes, and a shell to try the result in.
 *
 *   ┌───────────────┬─────────────┐
 *   │               │ docs (.md)  │   The docs window follows the agent: a
 *   │ the agent     ├─────────────┤   Markdown file it writes is shown there,
 *   │               │ a shell     │   unless you are in that window.
 *   └───────────────┴─────────────┘
 */
#ifndef SOAP_VIBE_H
#define SOAP_VIBE_H

#include "soap.h"

void act_docs(SoapEditor *ed);        /* Alt+m: pick a doc, newest first */
void vibe_focus_docs(SoapEditor *ed); /* go to the docs window, if there is one */
int vibe_tick(SoapEditor *ed);        /* with every look at the disk; 1 = redraw */

int doc_name(const char *path);       /* is it a Markdown file? */
long long doc_changed(const char *path); /* when, in ns; 0 = not a file */

#endif
