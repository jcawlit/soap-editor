/* ai_request.h — what the two request formats share. Only for ai_request.c
 * (OpenAI) and ai_request_claude.c (Anthropic); others use ai_chat.h. Pure. */
#ifndef SOAP_AI_REQUEST_H
#define SOAP_AI_REQUEST_H

#include "ai_chat.h"

/* Does block i belong to an answer that is sent? Not if all there is of the
 * answer is what the model thought. */
int ai_request_answers(const AiChat *c, size_t i);
/* The user's side of a turn, from block i on, with what was pinned. Messages
 * without an answer between them (it failed, or was interrupted at once)
 * become one. Returns the first block after them. */
size_t ai_request_user(const AiChat *c, size_t i, int stopped, AiStrBuf *text);
/* The result of call i as it is sent: all of it, or one line if it has aged. */
void ai_request_result(const AiChat *c, size_t i, AiStrBuf *text);

/* The whole request in Anthropic's format. */
void ai_request_claude(const AiChat *c, const AiConfig *conf, const AiExtras *x,
                       const AiStrBuf *system, AiStrBuf *out);

#endif
