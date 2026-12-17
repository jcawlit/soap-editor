/* ai_review_text.h — the AI's changes as the text of the diff window, and the
 * way back from a place in that text to the change. Pure: no editor. */
#ifndef SOAP_AI_REVIEW_TEXT_H
#define SOAP_AI_REVIEW_TEXT_H

#include "ai_diff.h"
#include "ai_worktree.h"

/* All of them as a diff; how many places there are to review. A file that has
 * no hunk (it is binary, or only its mode is new) has a \ line, and is one. */
size_t ai_changes_text(const AiChanges *cs, AiStrBuf *out);
/* The change that this part of the diff is about, or NULL. */
AiChange *ai_changes_at(const AiChanges *cs, const AiDiffPart *p);
/* The hunks of a change, and both its texts with a \n at the end. All of these
 * are the caller's to free, also after an error. 0 or -1. */
int ai_change_hunks(const AiChange *c, AiStrBuf *base, AiStrBuf *now, AiHunks *hs);

#endif
