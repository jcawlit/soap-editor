/* mouse.h — SGR mouse clicks, pane-confined drag-to-yank and wheel scrolling.
 *
 * Dragging inside any window stays strictly inside that window (never wraps
 * into neighbouring splits and never picks up line numbers or borders), and
 * releasing copies the selection to soap's register and the system clipboard.
 */
#ifndef SOAP_MOUSE_H
#define SOAP_MOUSE_H

#include "soap.h"
#include "term.h"

void mouse_handle(SoapEditor *ed, const MouseEvent *ev);

#endif
