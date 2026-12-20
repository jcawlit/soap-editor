/* review.h — the window with what an agent changed (turn.h), change by change,
 * and the keys that accept and reject. What is accepted or rejected is what
 * the window shows, also if the files went on changing meanwhile. */
#ifndef SOAP_REVIEW_H
#define SOAP_REVIEW_H

#include "soap.h"

int review_open(SoapEditor *ed);  /* :review, Alt+r: open it, or read it anew. 0 or -1 */
int review_start(SoapEditor *ed); /* :review start: the files as they are now are the baseline */
/* A key's action while the review window has the focus; 1 if it was for it. */
int review_view_action(SoapEditor *ed, void (*fn)(SoapEditor *));

#endif
