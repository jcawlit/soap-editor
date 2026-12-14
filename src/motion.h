/* motion.h — cursor motions over a Buffer (h j k l w b 0 $ gg G).
 *
 * Pure functions of buffer text: no modes, no screen. `allow_eol` lets the
 * cursor rest one past the last character (INSERT mode); NORMAL and VISUAL
 * pass 0 so the cursor always sits on a character.
 */
#ifndef SOAP_MOTION_H
#define SOAP_MOTION_H

#include "buffer.h"

void motion_left(Buffer *b);
void motion_right(Buffer *b, int allow_eol);
void motion_vertical(Buffer *b, long delta, int allow_eol);
void motion_line_start(Buffer *b);
void motion_line_end(Buffer *b, int allow_eol);
void motion_top(Buffer *b);
void motion_bottom(Buffer *b);
void motion_word_next(Buffer *b);
void motion_word_prev(Buffer *b);

#endif
