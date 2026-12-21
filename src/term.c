/* term.c — raw-mode termios, alternate screen, key decoding, signals.
 *
 * The terminal state below is file-static on purpose: signal handlers must
 * be able to restore the terminal without any pointer to the editor.
 */
#include "term.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static struct termios g_orig;
static volatile sig_atomic_t g_raw = 0;
static volatile sig_atomic_t g_resized = 0;
static volatile sig_atomic_t g_hung_up = 0;
static int g_unread = -1; /* byte read after a lone Esc, returned next */
static int g_wake[2] = { -1, -1 }; /* self-pipe: SIGWINCH wakes the poll() loop */
static MouseEvent g_mouse;
static int g_mouse_valid = 0;

/* ?2004h: bracketed paste; ?1000h/?1002h/?1006h: SGR button & drag mouse. */
static const char ENTER_SCREEN[] =
    "\x1b[?1049h\x1b[?2004h\x1b[?1000h\x1b[?1002h\x1b[?1006h\x1b[2J\x1b[H";
static const char LEAVE_SCREEN[] =
    "\x1b[?1006l\x1b[?1002l\x1b[?1000l\x1b[?2004l\x1b[0m\x1b[2 q\x1b[?25h\x1b[2J\x1b[H\x1b[?1049l";

/* Async-signal-safe: only write() and tcsetattr(). */
void term_restore(void)
{
    if (!g_raw)
        return;
    g_raw = 0;
    ssize_t r = write(STDOUT_FILENO, LEAVE_SCREEN, sizeof LEAVE_SCREEN - 1);
    (void)r;
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_orig);
}

/* pids: an int on Linux, as sig_atomic_t is. Each is written whole. */
static volatile sig_atomic_t g_groups[TERM_KILL_MAX];

void term_kill_with_us(const pid_t *groups, size_t n)
{
    for (size_t i = 0; i < TERM_KILL_MAX; i++)
        g_groups[i] = i < n ? (sig_atomic_t)groups[i] : 0;
}

static void on_fatal_signal(int sig)
{
    for (size_t i = 0; i < TERM_KILL_MAX; i++)
        if (g_groups[i] > 1)
            kill((pid_t)-g_groups[i], SIGKILL);
    term_restore();
    signal(sig, SIG_DFL);
    raise(sig);
}

static void wake(void)
{
    int saved = errno;
    if (g_wake[1] >= 0) {
        ssize_t r = write(g_wake[1], "w", 1); /* full pipe = already pending: fine */
        (void)r;
    }
    errno = saved;
}

/* The first one lets the event loop put unsaved text in safety. */
static void on_hangup(int sig)
{
    if (g_hung_up)
        on_fatal_signal(sig);
    g_hung_up = 1;
    wake();
}

int term_hung_up(void) { return g_hung_up; }

static void on_resize(int sig)
{
    (void)sig;
    g_resized = 1;
    wake();
}

/* Non-blocking, close-on-exec pipe, so children never inherit it. */
static int make_wake_pipe(void)
{
    if (pipe(g_wake) < 0)
        return -1;
    for (int i = 0; i < 2; i++) {
        int fl = fcntl(g_wake[i], F_GETFL);
        if (fl < 0 || fcntl(g_wake[i], F_SETFL, fl | O_NONBLOCK) < 0 ||
            fcntl(g_wake[i], F_SETFD, FD_CLOEXEC) < 0)
            return -1;
    }
    return 0;
}

static void install_handlers(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sigemptyset(&sa.sa_mask);
    sa.sa_handler = on_resize;
    sigaction(SIGWINCH, &sa, NULL);
    sa.sa_handler = on_fatal_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGQUIT, &sa, NULL);
    sa.sa_handler = on_hangup;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
}

int term_enable_raw(void)
{
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        errno = ENOTTY;
        return -1;
    }
    if (tcgetattr(STDIN_FILENO, &g_orig) < 0)
        return -1;
    struct termios raw = g_orig;
    raw.c_iflag &= ~(tcflag_t)(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    raw.c_oflag &= ~(tcflag_t)OPOST;
    raw.c_cflag |= CS8;
    raw.c_lflag &= ~(tcflag_t)(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cc[VMIN] = 0;  /* read() returns after VTIME even with no input, */
    raw.c_cc[VTIME] = 1; /* so a lone Esc is told apart from a sequence */
    if (g_wake[0] < 0 && make_wake_pipe() < 0)
        return -1;
    install_handlers();
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) < 0)
        return -1;
    g_raw = 1;
    if (term_write(ENTER_SCREEN, sizeof ENTER_SCREEN - 1) < 0) {
        term_restore();
        return -1;
    }
    return 0;
}

int term_get_size(int *rows, int *cols)
{
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) < 0 || ws.ws_col == 0)
        return -1;
    *rows = ws.ws_row;
    *cols = ws.ws_col;
    return 0;
}

int term_resize_fd(void) { return g_wake[0]; }

int term_key_pending(void) { return g_unread >= 0; }

int term_take_resize(void)
{
    char drain[64];
    while (g_wake[0] >= 0 && read(g_wake[0], drain, sizeof drain) > 0)
        ;
    int r = g_resized;
    g_resized = 0;
    return r;
}

int term_write(const char *s, size_t n)
{
    while (n > 0) {
        ssize_t w = write(STDOUT_FILENO, s, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        s += w;
        n -= (size_t)w;
    }
    return 0;
}

static int read_byte(unsigned char *c)
{
    return read(STDIN_FILENO, c, 1) == 1;
}

/* Is a byte already waiting? Alt+c arrives as ESC c in one burst, while a
 * person typing Esc then c leaves a gap; this tells them apart. */
static int byte_ready(void)
{
    struct pollfd p = { STDIN_FILENO, POLLIN, 0 };
    return poll(&p, 1, 0) == 1 && (p.revents & POLLIN);
}

/* Decode SGR mouse: "ESC [ < btn ; col ; row (M|m)". */
static int read_sgr_mouse(void)
{
    int vals[3] = { 0, 0, 0 };
    int idx = 0, digits = 0;
    unsigned char c = 0;
    for (;;) {
        if (!read_byte(&c))
            return KEY_NONE;
        if (c >= '0' && c <= '9') {
            if (vals[idx] < 100000)
                vals[idx] = vals[idx] * 10 + (c - '0');
            digits++;
        } else if (c == ';' && idx < 2 && digits > 0) {
            idx++;
            digits = 0;
        } else if ((c == 'M' || c == 'm') && idx == 2 && digits > 0) {
            break;
        } else {
            return KEY_NONE;
        }
    }
    int btn = vals[0];
    MouseKind kind;
    if (btn & 64) {
        if (c != 'M')
            return KEY_NONE;
        int w = btn & 3;
        if (w == 0)
            kind = MOUSE_WHEEL_UP;
        else if (w == 1)
            kind = MOUSE_WHEEL_DOWN;
        else
            return KEY_NONE;
    } else if (c == 'm') {
        kind = MOUSE_RELEASE;
    } else if (btn & 32) {
        kind = MOUSE_DRAG;
    } else {
        kind = MOUSE_PRESS;
    }
    g_mouse = (MouseEvent){ .kind = kind, .button = btn & 3, .row = vals[2], .col = vals[1] };
    g_mouse_valid = 1;
    return KEY_MOUSE;
}

int term_last_mouse(MouseEvent *ev)
{
    if (!g_mouse_valid)
        return 0;
    *ev = g_mouse;
    return 1;
}

/* Decode "ESC [ ...", "ESC O ..." and Alt+c; a lone ESC is KEY_ESC. */
static int read_escape(void)
{
    unsigned char a, b, c;
    int burst = byte_ready();
    if (!read_byte(&a))
        return KEY_ESC;
    if (burst && (a == '\r' || a == '\n'))
        return KEY_ALT_ENTER;
    if (burst && a > ' ' && a < 127 && a != '[' && a != 'O')
        return KEY_ALT(a);
    if (a != '[' && a != 'O') {
        g_unread = a; /* Esc, then a key typed separately */
        return KEY_ESC;
    }
    if (!read_byte(&b))
        return KEY_ESC;
    if (a == '[' && b == '<')
        return read_sgr_mouse();
    if (a == '[' && b >= '0' && b <= '9') {
        int num = b - '0';
        for (;;) { /* ESC [ number: 3~ is Delete, 200~ starts a paste */
            if (!read_byte(&c))
                return KEY_ESC;
            if (c < '0' || c > '9' || num > 1000)
                break;
            num = num * 10 + (c - '0');
        }
        if (c == ';') { /* modified key such as ESC[1;5C: skip modifier */
            unsigned char mod, fin;
            if (!read_byte(&mod) || !read_byte(&fin))
                return KEY_ESC;
            b = fin;
        } else if (c == '~') {
            switch (num) {
            case 1: case 7: return KEY_HOME;
            case 3: return KEY_DELETE;
            case 4: case 8: return KEY_END;
            case 5: return KEY_PAGE_UP;
            case 6: return KEY_PAGE_DOWN;
            case 200: return KEY_PASTE;
            default: return KEY_NONE;
            }
        } else {
            return KEY_NONE;
        }
    }
    switch (b) {
    case 'A': return KEY_UP;
    case 'B': return KEY_DOWN;
    case 'C': return KEY_RIGHT;
    case 'D': return KEY_LEFT;
    case 'H': return KEY_HOME;
    case 'F': return KEY_END;
    case 'Z': return KEY_SHIFT_TAB;
    default: return KEY_NONE;
    }
}

int term_read_key(void)
{
    unsigned char c;
    if (g_unread >= 0) {
        c = (unsigned char)g_unread;
        g_unread = -1;
        return c == KEY_ESC ? read_escape() : c;
    }
    ssize_t n = read(STDIN_FILENO, &c, 1);
    if (n != 1)
        return KEY_NONE; /* timeout, EINTR (e.g. SIGWINCH) */
    return c == KEY_ESC ? read_escape() : c;
}

/* After KEY_PASTE: the pasted bytes, up to the closing ESC [ 201 ~. */
char *term_read_paste(size_t *len)
{
    static const char end[] = "\x1b[201~";
    size_t n = 0, cap = 4096, k = sizeof end - 1;
    char *s = malloc(cap); /* the caller frees it */
    unsigned char c;
    if (!s)
        return NULL;
    while (read_byte(&c)) { /* stops at the end marker, or ~100 ms of silence */
        if (n + 1 >= cap) {
            char *p = cap < (64u << 20) ? realloc(s, cap * 2) : NULL;
            if (!p)
                break;
            s = p;
            cap *= 2;
        }
        s[n++] = (char)c;
        if (n >= k && memcmp(s + n - k, end, k) == 0) {
            n -= k;
            break;
        }
    }
    s[n] = '\0';
    *len = n;
    return s;
}
