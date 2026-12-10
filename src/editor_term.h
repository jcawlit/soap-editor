/* editor_term.h — terminal tabs inside the editor (:term, TERM mode).
 * termpane.c runs the shell; this file decides where it lives and how
 * focus, modes and scrolling behave around it. */
#ifndef TRIM_EDITOR_TERM_H
#define TRIM_EDITOR_TERM_H

#include "termpane.h"
#include "trim.h"

int editor_term_open(TrimEditor *ed, int new_workspace);  /* :term / :tabterm */
TermPane *editor_term(const TrimEditor *ed);               /* active tab's, or NULL */
size_t editor_terms(const TrimEditor *ed, TermPane **out, size_t cap); /* all live ones */

/* After every key or focus change: entering a terminal tab switches to TERM
 * mode; leaving it (or the program exiting) switches back to NORMAL. */
void editor_term_sync(TrimEditor *ed);

int editor_term_enter(TrimEditor *ed);              /* i / a on a terminal tab; 1 if handled */
int editor_term_scroll(TrimEditor *ed, long lines); /* scrollback in NORMAL; 1 if handled */
void editor_term_key(TrimEditor *ed, int key);      /* TERM mode: send to the program */

#define TERM_SCROLL_TOP  (1L << 30)
#define TERM_SCROLL_LIVE (-(1L << 30))

#endif
