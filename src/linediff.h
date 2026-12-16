/* linediff.h — which lines of a buffer differ from an older text. Pure. */
#ifndef SOAP_LINEDIFF_H
#define SOAP_LINEDIFF_H

#include "buffer.h"

/* A line's mark in the gutter. */
enum { LINE_SAME, LINE_ADDED, LINE_CHANGED, LINE_GONE_BELOW, LINE_GONE_ABOVE };

/* Compare b with `old`. marks[0..b->nlines) gets LINE_*; lines that were
 * removed mark the line before them (or the first line). 0, or -1 on OOM. */
int linediff(const char *old, size_t len, const Buffer *b, unsigned char *marks);

#endif
