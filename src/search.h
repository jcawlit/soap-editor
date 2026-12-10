/* search.h — plain-text forward/backward search and :s substitution on a Buffer.
 *
 * Patterns are literal strings (no regex in v0.1). Nothing here knows about
 * the screen or the editor; results come back as positions and counts.
 */
#ifndef TRIM_SEARCH_H
#define TRIM_SEARCH_H

#include "buffer.h"

#define SEARCH_PATTERN_MAX 256

enum { SEARCH_NOT_FOUND = 0, SEARCH_FOUND = 1, SEARCH_WRAPPED = 2 };

/* Find the next (forward) or previous match strictly after/before `from`,
 * wrapping around the file. Returns one of the SEARCH_* values. */
int search_next(const Buffer *b, const char *pattern, Pos from, int forward, Pos *out);

typedef struct {
    char pattern[SEARCH_PATTERN_MAX];
    char replacement[SEARCH_PATTERN_MAX];
    int global; /* the "g" flag: every match on a line, not just the first */
} SubSpec;

/* Parse the part after ":s", e.g. "/old/new/g". "\/" escapes the delimiter.
 * Returns 0 on success, -1 on a malformed spec or empty pattern. */
int search_parse_sub(const char *spec, SubSpec *out);

/* Apply a substitution to rows [first, last]. Takes one undo snapshot if
 * anything changes. Returns the number of replacements, or -1 on OOM. */
long search_replace(Buffer *b, size_t first, size_t last, const SubSpec *s);

#endif
