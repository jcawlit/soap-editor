/* history.h — earlier ':' commands and '/' searches, recalled with Up/Down.
 * The actions (act_prompt_older/newer) live in history.c as well. */
#ifndef SOAP_HISTORY_H
#define SOAP_HISTORY_H

#include "soap.h"

void history_add(History *h, const char *line);  /* skips "" and repeats */
void history_free(History *h);
History *history_for(SoapEditor *ed);           /* the open prompt's, or NULL */
void history_reset(SoapEditor *ed);             /* a prompt opened: start at the end */

#endif
