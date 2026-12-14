/* editor_term.h — terminal windows inside the editor (:term, TERM mode).
 * termpane.c runs the shell; this file decides where it lives and how
 * focus, modes and scrolling behave around it. */
#ifndef SOAP_EDITOR_TERM_H
#define SOAP_EDITOR_TERM_H

#include "termpane.h"
#include "soap.h"

/* Where a new terminal goes. TERM_AUTO (Ctrl+t, :term): the active window
 * if it is empty, else a new window placed automatically, else (6 windows)
 * a new workspace. TERM_RIGHT / TERM_BELOW: :vs / :hs with no file. */
typedef enum { TERM_AUTO, TERM_RIGHT, TERM_BELOW, TERM_WORKSPACE } TermWhere;
int editor_term_open(SoapEditor *ed, TermWhere where);
TermPane *editor_term(const SoapEditor *ed);               /* active window's, or NULL */
size_t editor_terms(const SoapEditor *ed, TermPane **out, size_t cap); /* all live ones */

/* After every key or focus change: entering a terminal tab switches to TERM
 * mode; leaving it (or the program exiting) switches back to NORMAL. */
void editor_term_sync(SoapEditor *ed);

int editor_term_enter(SoapEditor *ed);              /* i / a on a terminal tab; 1 if handled */
int editor_term_scroll(SoapEditor *ed, long lines); /* scrollback in NORMAL; 1 if handled */
void editor_term_key(SoapEditor *ed, int key);      /* TERM mode: send to the program */

#define TERM_SCROLL_TOP  (1L << 30)
#define TERM_SCROLL_LIVE (-(1L << 30))

#endif
