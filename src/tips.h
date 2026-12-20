/* tips.h — :tips, a popup with one tip at a time. The tips are the "## "
 * sections of docs/wiki/tips.md, compiled in with the wiki. */
#ifndef SOAP_TIPS_H
#define SOAP_TIPS_H

#include "render.h"
#include "soap.h"

#define TIPS_LINES 14   /* most lines of a tip below its title... */
#define TIPS_WIDTH 72   /* ...and the columns for them (tests check every tip) */

/* Tip i: its title, and its lines in *body (*n of them). NULL: no such tip. */
const char *tip_at(size_t i, const char *const **body, size_t *n);
size_t tips_count(void);
void tips_key(SoapEditor *ed, int key);   /* MODE_TIPS: fixed keys */

/* render_tips.c: the popup's part of body row r, if any, over what is there. */
void render_tips_row(const SoapEditor *ed, ABuf *ab, int r, int body_rows, int screen_row);

#endif
