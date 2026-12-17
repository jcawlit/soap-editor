/* editor_alert.h — notice when a terminal in another workspace needs you, or
 * when an AI turn ended or asks something there (Workspace.alert, ai_ui.c).
 *
 * The top bar marks its workspace: "✓" when the command there finished, "!"
 * when the program rang the bell, sent a notification, or went quiet after
 * working for a while (a CLI agent waiting for an answer). Going to that
 * workspace clears the mark.
 */
#ifndef SOAP_EDITOR_ALERT_H
#define SOAP_EDITOR_ALERT_H

#include "soap.h"
#include "termpane.h"

enum { ALERT_NONE, ALERT_DONE, ALERT_WANTS }; /* TermPane.alert; later = stronger */

int editor_alert_of(const Workspace *w);       /* the strongest alert in it */
void editor_alert_output(SoapEditor *ed, TermPane *tp, long long now); /* it printed */
/* Once per turn of the event loop: 1 if something changed on screen. */
int editor_alert_tick(SoapEditor *ed, long long now);
int editor_alert_timeout(const SoapEditor *ed, long long now); /* ms; -1 = none */

#endif
