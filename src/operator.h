/* operator.h — operator-pending mode for d, c, y (see operator.c).
 *
 * keymap.c calls these while ed->op is set: operator_motion() with the
 * action the next key resolved to, operator_object() for i/a, and
 * operator_finish() once a motion that waited for a character (df x) has it.
 */
#ifndef SOAP_OPERATOR_H
#define SOAP_OPERATOR_H

#include "soap.h"

void operator_motion(SoapEditor *ed, KeyAction fn);
void operator_object(SoapEditor *ed, int key);   /* key is 'i' or 'a' */
void operator_finish(SoapEditor *ed);
void operator_cancel(SoapEditor *ed);

/* Delete / change / yank [from, to) (whole lines from..to when linewise)
 * into the register, as if typed with an operator. Used by D, C, visual c. */
void operator_apply(SoapEditor *ed, OpKind op, Pos from, Pos to, int linewise);

#endif
