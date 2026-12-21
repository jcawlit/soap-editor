/* motion.h — cursor motions over a Buffer (h j k l w b e 0 ^ $ gg G % f t).
 *
 * Pure functions of buffer text: no modes, no screen. `allow_eol` lets the
 * cursor rest one past the last character (INSERT mode); NORMAL and VISUAL
 * pass 0 so the cursor always sits on a character.
 */
#ifndef SOAP_MOTION_H
#define SOAP_MOTION_H

#include "buffer.h"

enum { CLS_SPACE, CLS_WORD, CLS_PUNCT };
#define MOTION_PAIRS "()[]{}"

int motion_char_class(char ch);                 /* CLS_*: what w/b/e treat as a word */
int motion_step_fwd(const Buffer *b, Pos *p);   /* one position on, crossing lines; 0 at end */
int motion_step_back(const Buffer *b, Pos *p);
int motion_partner(const Buffer *b, Pos p, Pos *out); /* bracket at p -> its partner */

void motion_left(Buffer *b);
void motion_right(Buffer *b, int allow_eol);
void motion_vertical(Buffer *b, long delta, int allow_eol);
void motion_line_start(Buffer *b);
void motion_line_end(Buffer *b, int allow_eol);
void motion_top(Buffer *b);
void motion_bottom(Buffer *b);
void motion_word_next(Buffer *b);
void motion_word_prev(Buffer *b);
void motion_word_end(Buffer *b);
void motion_WORD_next(Buffer *b);
void motion_WORD_prev(Buffer *b);
void motion_WORD_end(Buffer *b);
void motion_para_next(Buffer *b);
void motion_para_prev(Buffer *b);
void motion_first_nonblank(Buffer *b);
/* %: from the first bracket at or after the cursor on its line, jump to its
 * partner. 0 if there is no bracket or no partner (the cursor stays). */
int motion_match_pair(Buffer *b);
/* f t F T: the count-th `ch` on the line after (before) the cursor; `till`
 * stops one short. `again` (; and ,) lets t move on when it is already
 * next to ch. 0 if not found (the cursor stays). */
int motion_find_char(Buffer *b, char ch, int forward, int till, int again, size_t count);

/* Text objects (textobj.c; iw aw i" a" i( a( ...) around `at`: [*from, *to) with `to`
 * exclusive. `obj` is the character typed after i/a. 0 if there is none,
 * 2 if it is whole lines (the inside of a block like { ... } on its own lines). */
int motion_text_object(const Buffer *b, Pos at, int obj, int around, Pos *from, Pos *to);

#endif
