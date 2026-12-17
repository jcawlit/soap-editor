/* editor_grep.h — :grep and gr: search every file of the project.
 *
 * A search is a job that main.c's event loop runs in short slices, so keys
 * work meanwhile and results appear as they are found. There is at most
 * one; it ends when its window closes. results.h moves through the list.
 */
#ifndef SOAP_EDITOR_GREP_H
#define SOAP_EDITOR_GREP_H

#include "grep.h"
#include "soap.h"

/* Start it and work for up to `first_ms` before returning: a small project
 * is then done, and a search without a match opens no window. 0 or -1. */
int grep_start(SoapEditor *ed, const GrepQuery *q, int first_ms);
int grep_stop(SoapEditor *ed);             /* Ctrl+c; 1 if one was running */
int grep_tick(SoapEditor *ed);             /* the next slice; 1 = redraw */
int grep_timeout(const SoapEditor *ed);    /* for poll(): 0 while it runs, else -1 */
void grep_free(SoapEditor *ed);

void act_find_uses(SoapEditor *ed);        /* gr */

#endif
