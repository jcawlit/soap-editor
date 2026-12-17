/* ai_replace.h — replace a text that is in a file exactly once. Pure. */
#ifndef SOAP_AI_REPLACE_H
#define SOAP_AI_REPLACE_H

#include "ai_strbuf.h"

/* Put `fresh` in the place of `old`, which must be in `text` exactly once.
 * Returns the line it starts on, from 1; or 0 + why, and text is as before. */
size_t ai_replace(AiStrBuf *text, const AiStrBuf *old, const AiStrBuf *fresh, AiStrBuf *why);
/* How often pat is in s, overlaps too, and where it is first. In time
 * linear in both, whatever the texts. (size_t)-1 = out of memory. */
size_t ai_count_matches(const char *s, size_t n, const char *pat, size_t plen, size_t *first);

#endif
