/* test_ai_help.h — helpers for the tests that run whole AI turns. */
#ifndef SOAP_TEST_AI_HELP_H
#define SOAP_TEST_AI_HELP_H

#include "soap.h"

#define KEY_VAR "SOAP_TEST_KEY"
#define SECRET "sk-very-secret"
#define YOU "── you ───────────────────────\n\n"
#define AI "── ai · tiny ─────────────────\n\n" /* maker/tiny */
#define DELTA(t) "data: {\"choices\":[{\"delta\":{\"content\":\"" t "\"}}]}\n\n"

#define TAKE_BODY "cat > \"$d/body\"\n"
#define OK_STATUS "\necho 'http 200' >&2\n"

void conf(const char *extra);                       /* ai.conf with a model and a key, then `extra` */
const char *fake_curl(const char *then);            /* a script for ai->curl: keeps its input, runs `then` */
void canned(const char *sse);                       /* what "cat $d/sse" answers */
SoapEditor *ai_editor(const char *script);          /* on code.c, in the AI workspace */
void spin_once(SoapEditor *ed);                     /* one round of the event loop */
int spin(SoapEditor *ed);                           /* until the turn is over; 0 = not in 10 s */
void send_prompt(SoapEditor *ed);                          /* Enter in the Prompt */
const char *transcript(const SoapEditor *ed);
int spin_until(SoapEditor *ed, const char *shown);  /* until the Transcript has it */
void finish(SoapEditor *ed);                        /* free it; no process may be left */
int drawn(SoapEditor *ed, const char *s);           /* is it on the screen? */
void check_in_step(const SoapEditor *ed);           /* the Transcript says what the chat says */

#endif
