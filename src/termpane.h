/* termpane.h — a shell running on a pseudo-terminal, shown in a tab.
 *
 * termpane.c owns the process side: forkpty(), non-blocking reads that feed
 * the VTerm emulator, key encoding, resize (TIOCSWINSZ), and SIGHUP + reaping
 * on close. It knows nothing about the editor or how the grid is drawn.
 */
#ifndef SOAP_TERMPANE_H
#define SOAP_TERMPANE_H

#include <stddef.h>
#include <sys/types.h>

#include "vterm.h"

typedef struct TermPane {
    VTerm vt;
    int fd;          /* pty master (non-blocking, close-on-exec); -1 when closed */
    pid_t pid;       /* child; 0 once reaped */
    int exited;      /* the child is gone (pty hung up) */
    int status;      /* exit code, or 128+signal; valid once reaped */
    int back;        /* lines scrolled back in the view (0 = live) */
    unsigned long gen; /* bumped whenever output changes the screen */
    int working;     /* a program runs in it, out of sight (editor_alert.c) */
    int alert;       /* ALERT_*: something to see there */
    long long streak, last_output; /* ms: when this run of output began / was last seen */
    int turn;        /* which of SoapEditor.turns its program works in + 1; 0 = none */
    int turn_wait;   /* ...and it is at work (turn_watch.c) */
    long long turn_sent, typed_at; /* ms: the last Enter (0 = it rang the bell), the last key */
    pid_t front;     /* the program it was when last looked */
    char name[32];   /* program name, for the tab title */
} TermPane;

/* Start argv (NULL = $SHELL, else /bin/sh) in `cwd` on a rows x cols pty.
 * Returns a malloc'd pane (free with termpane_free) or NULL. */
TermPane *termpane_spawn(char *const argv[], const char *cwd, int rows, int cols);

/* Read whatever output is ready. 1 = screen changed, 0 = nothing, -1 = the
 * child has gone away (tp->exited set). Never blocks. */
int termpane_pump(TermPane *tp);

int termpane_send_key(TermPane *tp, int key);  /* soap key code -> bytes */
/* Type text into the program as a terminal paste does: newlines become
 * Enter (CR), wrapped in ESC[200~ .. ESC[201~ if the program asked (?2004). */
int termpane_paste(TermPane *tp, const char *text, size_t len);
int termpane_resize(TermPane *tp, int rows, int cols);
void termpane_title(const TermPane *tp, char *out, size_t cap);

/* The process group in front (the shell's or a program's); 0 = not known. */
pid_t termpane_front(const TermPane *tp);

/* The name of the program in front; of a script, the script's. "" = not known. */
void termpane_program(const TermPane *tp, char *out, size_t cap);

/* Is the shell itself waiting for a command (no program running in it)? */
int termpane_at_prompt(const TermPane *tp);

/* Hang up (SIGHUP to the session), reap the child, free everything. */
void termpane_free(TermPane *tp);

#endif
