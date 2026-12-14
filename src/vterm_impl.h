/* vterm_impl.h — helpers shared by vterm.c and vterm_csi.c. Not a public API. */
#ifndef SOAP_VTERM_IMPL_H
#define SOAP_VTERM_IMPL_H

#include "vterm.h"

int vt_clamp(int v, int lo, int hi);
VtCell *vt_at(VTerm *vt, int r, int c);
VtCell vt_blank(const VTerm *vt);
void vt_clear_cells(VTerm *vt, int r, int c0, int c1);   /* columns [c0, c1) */
void vt_push_scrollback(VTerm *vt, const VtCell *row);
void vt_scroll_up(VTerm *vt, int top, int bot, int n, int save);
void vt_scroll_down(VTerm *vt, int top, int bot, int n);
void vt_linefeed(VTerm *vt);
void vt_reset(VTerm *vt);
int vt_param(const VTerm *vt, int i, int def);           /* params[i], or def if 0/absent */
void vt_reply(VTerm *vt, const char *s);
void vt_csi(VTerm *vt, unsigned char final);             /* vterm_csi.c */

#endif
