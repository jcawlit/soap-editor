/* results.h — going through the results of :grep, gr and :make.
 *
 * The list is the *output* window of the workspace. Enter opens a result;
 * n and p in the list show the next / previous one in the code window while
 * the list keeps the focus; Alt+n and Alt+p do it from any window.
 */
#ifndef SOAP_RESULTS_H
#define SOAP_RESULTS_H

#include "soap.h"

/* The file and line a row of the list names. 1 if it names one. */
int results_target(const Buffer *list, size_t row, Diagnostic *d);

void results_follow(SoapEditor *ed);           /* Enter in the list */
void act_result_next(SoapEditor *ed);
void act_result_prev(SoapEditor *ed);

/* In the list some keys mean something else. 1 = done. */
int results_view_action(SoapEditor *ed, void (*fn)(SoapEditor *));

#endif
