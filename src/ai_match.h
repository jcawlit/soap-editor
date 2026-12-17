/* ai_match.h — search_grep's patterns: literal text or a regular expression.
 *
 * An expression comes from a model and runs in the editor, so what could
 * take very long or very much memory is refused: back-references, and
 * repeats that multiply to a large number. Pure.
 */
#ifndef SOAP_AI_MATCH_H
#define SOAP_AI_MATCH_H

#include <regex.h>

#include "ai_strbuf.h"

typedef struct {
    const char *pat;  /* borrowed */
    size_t len;
    int fold;         /* upper and lower case are the same */
    int is_regex;     /* `re` is compiled */
    regex_t re;
    AiStrBuf line;    /* the line, as regexec() wants it */
} AiMatch;

/* `fold`: 1, 0, or -1 = only if the pattern has no upper case letter. 0, or
 * -1 + why; free it either way. */
int ai_match_init(AiMatch *m, const AiStrBuf *pat, int regex, int fold, AiStrBuf *why);
void ai_match_free(AiMatch *m);
/* Is it in the line s[0..n)? Then *at is where it starts. */
int ai_match_line(AiMatch *m, const char *s, size_t n, size_t *at);

#endif
