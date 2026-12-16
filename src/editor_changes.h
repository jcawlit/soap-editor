/* editor_changes.h — marks beside lines that differ from the last commit.
 *
 * git gives each shown file as it was committed (in the background, again
 * after a commit or checkout); linediff.c compares it with the buffer, so
 * the marks follow your typing without running git.
 */
#ifndef SOAP_EDITOR_CHANGES_H
#define SOAP_EDITOR_CHANGES_H

#include "soap.h"

void editor_changes_start(SoapEditor *ed); /* ask git for a file still needed */
int editor_changes_fd(const SoapEditor *ed);
int editor_changes_pump(SoapEditor *ed);   /* its output is readable; 1 = redraw */
void editor_changes_check(SoapEditor *ed); /* was there a commit? look again */
void editor_changes_update(Buffer *b);     /* bring b's marks up to date */
void editor_changes_free(SoapEditor *ed);

void act_change_next(SoapEditor *ed);      /* ]c [c */
void act_change_prev(SoapEditor *ed);

#endif
