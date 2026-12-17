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
void finish(SoapEditor *ed);
SoapEditor *repo_agent_editor(void); /* agent_editor(), in the repository of repo_editor() */
/* The Flight Deck's windows, found by what they show. */
size_t pane_with(const SoapEditor *ed, const Buffer *b); /* SIZE_MAX: none */
void focus(SoapEditor *ed, const Buffer *b);
size_t viewer(const SoapEditor *ed);  /* the first window that is no part of the deck */
void focus_viewer(SoapEditor *ed);                        /* free it; no process may be left */
int drawn(SoapEditor *ed, const char *s);           /* is it on the screen? */
void check_in_step(const SoapEditor *ed);           /* the Transcript says what the chat says */

/* Turns of several requests: request n gets what answer(n, ...) was given. */
#define CALL(i, id, name, args) \
    "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":" #i ",\"id\":\"" id "\"," \
    "\"function\":{\"name\":\"" name "\",\"arguments\":\"" args "\"}}]}}]}\n\n"
void answer(int n, const char *sse);
const char *body(int n);                            /* what request n sent */
SoapEditor *agent_editor(void);                     /* as ai_editor(), for these */
void ask(SoapEditor *ed, const char *text);         /* write it in the Prompt and send it */

/* A git repository of one commit: code.c (TEN lines), other.c, sub/in.c. */
#define TEN "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n"
#define IN_REPO(name) tmp_path("repo/" name)
void make_repo(void);                               /* a fresh one, in tmp_path("repo") */
SoapEditor *repo_editor(const char *script);        /* as ai_editor(), on its code.c */
const char *git_says(const char *dir, const char *a, const char *b, const char *c); /* NULL = no more */
int has(const char *s, const char *want);
size_t count_of(const char *s, const char *what);

#endif
