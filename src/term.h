/* term.h — raw mode, the alternate screen, key decoding and signal cleanup.
 *
 * Keys are ints: plain bytes (including Ctrl combinations, see CTRL_KEY)
 * keep their byte value; special keys get codes from 1000 up, and Alt+c
 * (printable c) is KEY_ALT(c).
 */
#ifndef SOAP_TERM_H
#define SOAP_TERM_H

#include <stddef.h>
#include <sys/types.h>

#define CTRL_KEY(k) ((k) & 0x1f)

enum {
    KEY_NONE = 0,
    KEY_TAB = 9,
    KEY_LF = 10,
    KEY_ENTER = 13,
    KEY_ESC = 27,
    KEY_BACKSPACE = 127,
    KEY_UP = 1000,
    KEY_DOWN,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_HOME,
    KEY_END,
    KEY_PAGE_UP,
    KEY_PAGE_DOWN,
    KEY_DELETE,
    KEY_SHIFT_TAB,
    KEY_PASTE,             /* bracketed paste began: read it with term_read_paste() */
    KEY_MOUSE,             /* SGR mouse event: read it with term_last_mouse() */
    KEY_ALT_ENTER,         /* ESC Enter */
    KEY_ALT_BASE = 1100,   /* Alt+c (the terminal sends ESC c) is KEY_ALT(c) */
};

#define KEY_ALT(c) (KEY_ALT_BASE + (c))
#define KEY_IS_ALT(k) ((k) > KEY_ALT_BASE + ' ' && (k) < KEY_ALT_BASE + 127)

int term_enable_raw(void);        /* raw mode + alternate screen; 0 or -1 */
void term_restore(void);          /* idempotent; safe to call from atexit */
int term_get_size(int *rows, int *cols);
int term_take_resize(void);       /* 1 if SIGWINCH arrived since last call */
int term_hung_up(void);           /* SIGHUP or SIGTERM came: finish; a second one kills */
/* If a signal ends soap, these process groups end with it. */
#define TERM_KILL_MAX 8
void term_kill_with_us(const pid_t *groups, size_t n); /* n <= TERM_KILL_MAX */
int term_resize_fd(void);         /* readable after SIGWINCH (poll() it); -1 before raw */
int term_key_pending(void);       /* a key is buffered: read it without polling stdin */
int term_read_key(void);          /* KEY_NONE on timeout (~100 ms) */
int term_write(const char *s, size_t n);
typedef enum {
    MOUSE_PRESS,
    MOUSE_DRAG,
    MOUSE_RELEASE,
    MOUSE_WHEEL_UP,
    MOUSE_WHEEL_DOWN
} MouseKind;

typedef struct {
    MouseKind kind;
    int button;            /* 0 = left, 1 = middle, 2 = right */
    int row, col;          /* 1-based terminal coordinates */
} MouseEvent;

int term_last_mouse(MouseEvent *ev); /* 1 if valid after KEY_MOUSE */
char *term_read_paste(size_t *len);  /* malloc'd text after KEY_PASTE; NULL on OOM */

#endif
