/* ai_overlay.h — the edits the AI wants to make, before the user accepts them.
 *
 * For each file two texts: `base`, the file as it was when the AI first
 * edited it, and `staged`, what the AI wants. The review (ai_diff.h) is always
 * base -> staged:
 *
 *   accept a hunk    put it into the live file and into base
 *   reject a hunk    take it out of staged
 *   base == staged   nothing is left: the entry goes
 *
 * The live file must still be `base` when a hunk is accepted: ai_review.c
 * compares them each time, so nothing that changed in between is lost.
 *
 * Texts are what :w would write: every line ends with \n, and an empty text
 * is "". Pure: the paths are only names here.
 */
#ifndef SOAP_AI_OVERLAY_H
#define SOAP_AI_OVERLAY_H

#include "ai_strbuf.h"

#define AI_STAGED_MAX 200          /* files */
#define AI_STAGED_BYTES (4u << 20) /* one file */

typedef struct {
    char *path;       /* below the project; owned */
    AiStrBuf base, staged;
    int is_new;       /* the file does not exist yet */
} AiStaged;

typedef struct {
    AiStaged *files;  /* owned, in the order of the first edit */
    size_t n, cap;
} AiOverlay;

AiStaged *ai_overlay_find(const AiOverlay *o, const char *path); /* or NULL */
/* Start with a file whose live text is `base`. NULL + why. */
AiStaged *ai_overlay_add(AiOverlay *o, const char *path, const AiStrBuf *base, int is_new,
                         AiStrBuf *why);
void ai_overlay_drop(AiOverlay *o, AiStaged *s);
void ai_overlay_free(AiOverlay *o);
/* Nothing left to review? */
int ai_overlay_settled(const AiStaged *s);

/* Put `fresh` in the place of `old`, which must be in `text` exactly once.
 * Returns the line it starts on, from 1; or 0 + why, and text is as before. */
size_t ai_overlay_replace(AiStrBuf *text, const AiStrBuf *old, const AiStrBuf *fresh,
                          AiStrBuf *why);
/* How often pat is in s, overlaps too, and where it is first. In time
 * linear in both, whatever the texts. (size_t)-1 = out of memory. */
size_t ai_count_matches(const char *s, size_t n, const char *pat, size_t plen, size_t *first);
/* The form described above: a missing last \n is added. */
void ai_text_normalize(AiStrBuf *text);

#endif
