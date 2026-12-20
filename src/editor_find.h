/* editor_find.h — the file finder (Ctrl+f, :find): type a few letters of a
 * file's name, Enter opens it.
 *
 * The project's files are listed once, when the finder opens: what git knows
 * (so nothing it ignores), or every file when there is no repository.
 */
#ifndef SOAP_EDITOR_FIND_H
#define SOAP_EDITOR_FIND_H

#include "soap.h"

void act_find_file(SoapEditor *ed);
int find_open(SoapEditor *ed, const char *query); /* 0, or -1 + message */
int find_open_docs(SoapEditor *ed);               /* only Markdown, newest first */
void find_close(SoapEditor *ed);
void find_update(SoapEditor *ed);                 /* the typed text changed */
void find_move(SoapEditor *ed, long delta);
void act_find_next(SoapEditor *ed);
void act_find_prev(SoapEditor *ed);
void act_find_open(SoapEditor *ed);               /* Enter: in this window */
void act_find_vsplit(SoapEditor *ed);             /* Ctrl+v, Ctrl+s: in a new one */
void act_find_hsplit(SoapEditor *ed);

int find_rows(const SoapEditor *ed, int body_rows); /* screen rows it covers */

#endif
