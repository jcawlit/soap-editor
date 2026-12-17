/* ai_event.h — what one event of a streamed answer says. Only for ai_sse.c;
 * others use ai_sse.h. Pure. */
#ifndef SOAP_AI_EVENT_H
#define SOAP_AI_EVENT_H

#include "ai_json.h"
#include "ai_sse.h"

void ai_event_take(const AiJson *j, AiEventFn fn, void *ctx); /* in either format */
void ai_event_fail(AiEventFn fn, void *ctx, const char *why);  /* an AI_EV_ERROR */
/* {"error": {"message": "..."}} or {"error": "..."}: its text; 0 if none. */
int ai_event_error(const AiJson *j, AiStrBuf *out);

#endif
