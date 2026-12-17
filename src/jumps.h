/* jumps.h — the jump list: Ctrl+o goes back to where a big move (gg, G,
 * a search, %, gd, Enter on a :grep or :make line) started, and Ctrl+p
 * goes forward again. Entries are file paths + positions, so they survive
 * switching files. The actions are in actions.h. */
#ifndef SOAP_JUMPS_H
#define SOAP_JUMPS_H

#include "soap.h"

void jumps_record(SoapEditor *ed);  /* remember the cursor (files only) */
void jumps_free(SoapEditor *ed);

/* Open `path` (relative to `base` unless absolute) at a 1-based line and
 * column, and remember where that started. 0, or -1 + message. */
int jumps_go_to(SoapEditor *ed, const char *base, const char *path, size_t line, size_t col);

#endif
