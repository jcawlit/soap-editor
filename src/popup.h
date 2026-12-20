/* popup.h — a box in the middle of the windows: a title, some lines, the keys
 * at the bottom. :tips and :needs fill one in; render_popup.c draws it.
 *
 * To make another: a MODE_ of its own (soap.h), a function that fills in a
 * Popup (called from popup_of() in render.c), and one that takes the keys
 * (called from keymap_handle()). */
#ifndef SOAP_POPUP_H
#define SOAP_POPUP_H

#include "render.h"
#include "soap.h"

#define POPUP_WIDTH 72  /* columns for the lines */
#define POPUP_LINES 18

typedef enum {
    POPUP_TEXT,         /* "    keys   what they do": the keys stand out */
    POPUP_SELECTED,
    POPUP_DIM,
} PopupStyle;

typedef struct {
    char title[96];
    char corner[32];    /* right end of the title bar, e.g. "3/17" */
    const char *footer; /* the keys; not owned */
    struct {
        char text[POPUP_WIDTH * 4 + 1];
        PopupStyle style;
    } line[POPUP_LINES];
    size_t n;
} Popup;

/* Is one on the screen? It has the focus then. */
static inline int popup_open(const SoapEditor *ed)
{
    return ed->mode == MODE_TIPS || ed->mode == MODE_NEEDS;
}

void popup_show(SoapEditor *ed, Mode m); /* m: the popup's mode */
void popup_close(SoapEditor *ed);        /* back to the mode before it */
void popup_add(Popup *p, PopupStyle style, const char *text); /* a line, if there is room */

/* The popup's part of body row r, if any, over what is there. */
void render_popup_row(const SoapEditor *ed, ABuf *ab, const Popup *p, int r, int body_rows,
                      int screen_row);

#endif
