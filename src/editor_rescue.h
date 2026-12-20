/* editor_rescue.h — unsaved text when soap is cut off (the connection drops,
 * the terminal window is closed, kill). There are no swap files: something is
 * written only at that moment, to ~/.local/state/soap/rescue, and :recover
 * brings it back. */
#ifndef SOAP_EDITOR_RESCUE_H
#define SOAP_EDITOR_RESCUE_H

#include "soap.h"

int rescue_save_all(const SoapEditor *ed); /* every unsaved file; how many were written */
/* After opening a file, or at the start: say so if there is rescued text. */
void rescue_hint(SoapEditor *ed);
/* :recover loads it into its file (u undoes), :recover! throws it away. Takes
 * the current file's if there is any, else the next one's. 0 or -1 + message. */
int rescue_recover(SoapEditor *ed, int discard);

#endif
