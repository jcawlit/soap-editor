/* term_color.h — make a terminal program's colours readable on soap's theme.
 *
 * Programs pick colours for a terminal they assume: black text on a light
 * one, dark grey on black, and so on. soap turns each cell colour into RGB
 * and, when it would be hard to read on the background it sits on, makes it
 * lighter (on a dark background) or darker (on a light one) until it can be
 * read. Pure: no I/O.
 */
#ifndef SOAP_TERM_COLOR_H
#define SOAP_TERM_COLOR_H

/* The weakest contrast left alone: WCAG's ratio for large text. */
#define TERM_MIN_CONTRAST 3.0

/* 0xRRGGBB of a cell colour: an xterm palette index 0..255 or VT_RGB|RGB. */
unsigned int term_rgb(unsigned int c);

/* WCAG-style contrast ratio of two 0xRRGGBB colours, 1 (none) to 21. */
double term_contrast(unsigned int a, unsigned int b);

/* fg, lightened or darkened just enough to reach TERM_MIN_CONTRAST on bg;
 * fg itself if it already does. */
unsigned int term_readable(unsigned int fg, unsigned int bg);

#endif
