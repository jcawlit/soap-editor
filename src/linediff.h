/* linediff.h — which lines of a buffer differ from an older text. Pure. */
#ifndef SOAP_LINEDIFF_H
#define SOAP_LINEDIFF_H

#include "buffer.h"

/* A line's mark in the gutter. */
enum { LINE_SAME, LINE_ADDED, LINE_CHANGED, LINE_GONE_BELOW, LINE_GONE_ABOVE };

/* Compare b with `old`. marks[0..b->nlines) gets LINE_*; lines that were
 * removed mark the line before them (or the first line). 0, or -1 on OOM. */
int linediff(const char *old, size_t len, const Buffer *b, unsigned char *marks);

/* `gone` lines of the old text, from old_at on, became `fresh` lines of the
 * new one, from new_at on. Lines count from 0. */
typedef struct {
    size_t old_at, gone, new_at, fresh;
} LineRun;
typedef void (*LineRunFn)(void *ctx, LineRun r);

/* Report every run in which two texts differ, the LAST one first. Texts that
 * differ in too many places give one large run. An empty text has no lines.
 * 0, or -1 on OOM. */
int linediff_runs(const char *old, size_t old_len, const char *new, size_t new_len, LineRunFn fn,
                  void *ctx);

#endif
