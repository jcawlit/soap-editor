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
int editor_term_open_in(SoapEditor *ed, TermWhere where, const char *dir); /* NULL: as above */
TermPane *editor_term(const SoapEditor *ed);               /* active window's, or NULL */
size_t editor_terms(const SoapEditor *ed, TermPane **out, size_t cap); /* all live ones */

/* After every key or focus change: moving onto a terminal types into it if it
 * was left like that (actions_focus.c), else i or a does; leaving it, or its program exiting, switches
 * TERM back to NORMAL. */
void editor_term_sync(SoapEditor *ed);

int editor_term_enter(SoapEditor *ed);              /* i / a on a terminal; 1 if handled */
void editor_term_key(SoapEditor *ed, int key);      /* TERM mode: send to the program */

/* NORMAL / VISUAL on a terminal (editor_term_copy.c). The focused terminal's
 * scrollback + screen is kept as a read-only Buffer (ed->term_copy), which
 * editor_buf() returns, so motions, / search, v / V and y work on it. */
void editor_term_copy_sync(SoapEditor *ed);   /* refresh it; after every key / output */
void editor_term_follow(SoapEditor *ed, TermPane *tp, int rows); /* scroll to its cursor */
int editor_term_copy_cursor(const SoapEditor *ed, const TermPane *tp, int *row, int *col);
int editor_term_selected(const SoapEditor *ed, const TermPane *tp, int r, size_t byte);
/* Screen row r of the copy, or NULL: to highlight search matches. */
const Line *editor_term_line(const SoapEditor *ed, const TermPane *tp, int r);
int editor_term_paste(SoapEditor *ed, int deleted); /* p, gp: type it in; 1 if handled */
/* Text yanked from the copy's row `from` on: join lines the terminal had only
 * wrapped. Shortens it in place. */
void editor_term_unwrap(const SoapEditor *ed, size_t from, char *text, size_t *len);

/* All its text, scrollback first: malloc'd, or NULL (out of memory). */
char *editor_term_text(const TermPane *tp, size_t *len);

#endif
