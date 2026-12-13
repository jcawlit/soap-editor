/* indent.h — brace-based reindenting for '=' and '=='. Pure: no I/O.
 *
 * Each line's indent = nesting depth of (), [], {} before it, minus closers
 * the line starts with, plus one level for the body of a brace-less
 * if/for/while/else/do. Strings, chars and comments are skipped; lines in a
 * block comment keep " * " alignment; preprocessor lines go to column 0.
 */
#ifndef TRIM_INDENT_H
#define TRIM_INDENT_H

#include <stddef.h>

typedef struct {
    int depth;        /* open brackets so far */
    int in_comment;   /* inside a block comment */
    int pending;      /* extra levels for brace-less control bodies */
    int unit;         /* columns per level */
} IndentState;

int indent_supported(const char *path);  /* C-family / brace languages */

/* Start from the nearest non-blank line above the range (NULL = top of file). */
void indent_begin(IndentState *st, const char *anchor, size_t len, int in_comment, int unit);

/* Indent (in columns) the next line should have; -1 for a blank line. */
int indent_next(IndentState *st, const char *s, size_t len);

#endif
