/* wrap.h — long lines of prose shown over several rows, broken at words.
 *
 * Pure: a line and a width in, places out. A wrapped line is a chain of
 * parts; a part starts at a byte and wrap_next() gives the start of the next
 * one. Parts after the first are indented under the text of a list item. A
 * WrapPos names one row on the screen: a line and the start of a part of it.
 */
#ifndef SOAP_WRAP_H
#define SOAP_WRAP_H

#include "buffer.h"

typedef struct {
    size_t row, start;
} WrapPos;

int wrap_indent(const Line *l, size_t start, int width); /* columns left of a part */
size_t wrap_next(const Line *l, size_t start, int width); /* l->len: no more parts */
size_t wrap_part_of(const Line *l, size_t col, int width); /* the part holding `col` */
int wrap_column(const Line *l, size_t start, size_t col, int width); /* its screen column */

/* Move by `delta` screen rows; stops at either end of the buffer. Returns how
 * many rows it moved. */
size_t wrap_move(const Buffer *b, WrapPos *p, long delta, int width);

/* The top row that keeps the cursor within `rows` rows below `top`. */
WrapPos wrap_scroll(const Buffer *b, WrapPos top, Pos cur, size_t rows, int width);

#endif
