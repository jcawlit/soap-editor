/* repeat.h — "." repeats the last change by typing its keys again.
 *
 * keymap.c reports every key. A change starts in NORMAL with nothing half
 * typed and is complete when NORMAL is back like that; if the text changed
 * in between, its keys become what "." types. So dw, ciwword<Esc>, 3x, >
 * and even a VISUAL edit (vjd) all work without knowing about ".".
 */
#ifndef SOAP_REPEAT_H
#define SOAP_REPEAT_H

#include "soap.h"

void repeat_before_key(SoapEditor *ed, int key);
void repeat_after_key(SoapEditor *ed);
void repeat_paste(SoapEditor *ed, const char *text, size_t len); /* pasted while typing */

#endif
