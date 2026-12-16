/* editor_refresh.h — notice what other programs changed on disk.
 *
 * One refresh = reload unmodified files that changed, reread the sidebar's
 * open folders if they changed, and ask git for its status (in the
 * background). Nothing runs while soap is idle: a refresh is requested by
 * saving, file operations, :make / :run, and output in a terminal window.
 * main.c's event loop calls the last four.
 */
#ifndef SOAP_EDITOR_REFRESH_H
#define SOAP_EDITOR_REFRESH_H

#include "soap.h"

void editor_refresh_soon(SoapEditor *ed);    /* at the next turn of the loop */
void editor_refresh_later(SoapEditor *ed);   /* terminal output: shortly, rate-limited */

long long now_ms(void);                      /* a steady clock */
int editor_refresh_timeout(const SoapEditor *ed); /* ms until it is due; -1 = never */
int editor_refresh_tick(SoapEditor *ed);     /* run it if due; 1 = redraw */
int editor_refresh_fd(const SoapEditor *ed); /* to poll for git's answer; -1 = none */
int editor_refresh_pump(SoapEditor *ed);     /* that fd is readable; 1 = redraw */

int editor_check_disk(SoapEditor *ed);       /* only the open files; 1 = redraw */

#endif
