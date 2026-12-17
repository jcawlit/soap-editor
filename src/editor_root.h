/* editor_root.h — the folder each workspace works in.
 *
 * Every workspace has a root: the sidebar shows it, and Ctrl+f, :grep, git's
 * marks, :make and new terminals work in it. It is where soap started unless
 * :cd (or C / - in the sidebar) gave the workspace its own. A new workspace
 * starts where the one you made it from works. There is one Tree: switching
 * to a workspace with another root reopens it there.
 */
#ifndef SOAP_EDITOR_ROOT_H
#define SOAP_EDITOR_ROOT_H

#include "soap.h"

/* The active workspace's root: its own, or the folder soap started in. */
const char *editor_root(const SoapEditor *ed);

/* Show the active workspace's root in the sidebar if it shows another
 * folder (after a switch). 1 if it changed anything on screen. */
int editor_root_sync(SoapEditor *ed);

/* Give the active workspace `dir` as its root; NULL goes back to the
 * folder soap started in. 0, or -1 with a message. */
int editor_root_set(SoapEditor *ed, const char *dir);

#endif
