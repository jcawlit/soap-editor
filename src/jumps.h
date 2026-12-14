/* jumps.h — the jump list: Ctrl+o goes back to where a big move (gg, G,
 * a search, %, gd, Enter on a :grep or :make line) started, and Ctrl+p
 * goes forward again. Entries are file paths + positions, so they survive
 * switching files. The actions are in actions.h. */
#ifndef SOAP_JUMPS_H
#define SOAP_JUMPS_H

#include "soap.h"

void jumps_record(SoapEditor *ed);  /* remember the cursor (files only) */
void jumps_free(SoapEditor *ed);

#endif
