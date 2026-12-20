/* needs.h — :needs, Alt+w: which workspace needs me? A popup with what runs in
 * each one, whether it waits for you, and the last thing it said. */
#ifndef SOAP_NEEDS_H
#define SOAP_NEEDS_H

#include "popup.h"
#include "soap.h"

void act_needs(SoapEditor *ed);
void needs_key(SoapEditor *ed, int key); /* MODE_NEEDS: fixed keys */
void needs_popup(const SoapEditor *ed, Popup *p, int body_rows, long long now);

/* While it is open it is drawn again every second: programs go on. */
int needs_tick(SoapEditor *ed, long long now);          /* 1 = redraw */
int needs_timeout(const SoapEditor *ed, long long now); /* ms; -1 = never */

#endif
