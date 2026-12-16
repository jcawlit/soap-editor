/* fuzzy.h — does what was typed match a path, and how well? Pure. */
#ifndef SOAP_FUZZY_H
#define SOAP_FUZZY_H

#include <stddef.h>

/* The letters of `query` must appear in `path` in order ("edgit" finds
 * src/editor_git.c). Spaces are skipped; a capital must match exactly.
 * Returns a score, higher = better, or -1 for no match. `hits` (may be NULL)
 * gets 1 for every byte of the path that matched. */
int fuzzy_score(const char *query, const char *path, unsigned char *hits);

#endif
