/* ai_accept.h — accepting staged edits (ai_overlay.h) into the live file. */
#ifndef SOAP_AI_ACCEPT_H
#define SOAP_AI_ACCEPT_H

#include "ai_diff.h"
#include "ai_overlay.h"
#include "soap.h"

/* Put hunks of base -> staged, in order, into the file's Buffer, as one undo
 * step, and into s->base. A file that is not open is loaded and parked
 * (layout.h). Refused if the live text is not exactly s->base any more: then
 * somebody else changed it. 0, or 1 if the file is in no window; -1 + why:
 * nothing has changed. */
int ai_accept(SoapEditor *ed, AiStaged *s, const AiHunk *h, size_t n, AiStrBuf *why);

#endif
