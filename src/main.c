/* main.c — entry point: parse args, set up the terminal, run the event loop. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <poll.h>
#include <string.h>
#include <unistd.h>

#include "actions.h"
#include "ai.h"
#include "clipboard.h"
#include "editor.h"
#include "editor_root.h"
#include "editor_alert.h"
#include "editor_changes.h"
#include "editor_grep.h"
#include "editor_refresh.h"
#include "editor_rescue.h"
#include "editor_term.h"
#include "keymap.h"
#include "mouse.h"
#include "needs.h"
#include "render.h"
#include "term.h"
#include "turn.h"

static void usage(FILE *out)
{
    fprintf(out,
            "usage: soap [file | directory]\n"
            "  soap            browse the current directory\n"
            "  soap <dir>      browse <dir> in the sidebar\n"
            "  soap <file>     edit <file>; its directory appears in the sidebar\n");
}

static void update_size(SoapEditor *ed)
{
    int rows, cols;
    if (term_get_size(&rows, &cols) == 0) {
        ed->screen_rows = rows;
        ed->screen_cols = cols;
    }
}

/* Draw the current state; only what changed goes to the terminal. Also the
 * hook for blocking tools. */
static void redraw_now(SoapEditor *ed)
{
    ABuf frame = { 0 };
    editor_scroll(ed);
    render_frame(ed, &frame);
    if (!frame.oom) {
        const ABuf *out = paint_update(ed->painter, &frame, ed->screen_rows, ed->screen_cols);
        if (out->oom)
            ed->painter->rows = 0; /* unknown: the next one draws everything */
        else if (out->len)
            term_write(out->data, out->len);
    }
    ab_free(&frame);
}

/* Hook for blocking tools: was Ctrl+C pressed? Other keys are dropped. */
static int ctrl_c_pressed(SoapEditor *ed)
{
    (void)ed;
    if (term_hung_up())
        return 1;
    struct pollfd p = { .fd = STDIN_FILENO, .events = POLLIN };
    while (poll(&p, 1, 0) > 0)
        if (term_read_key() == CTRL_KEY('c'))
            return 1;
    return 0;
}

/* Hook for yanks: the system clipboard. */
static void copy_to_clipboard(SoapEditor *ed, const char *text, size_t len)
{
    int tool = clipboard_copy(text, len);
    ed->clip_tool = tool < 0 ? CLIP_WRITE_ONLY : tool;
}

/* Hook for p: what it holds, perhaps from another program. */
static int read_clipboard(SoapEditor *ed, char **text, size_t *len)
{
    return clipboard_read(ed->clip_tool, text, len);
}

/* A key, a mouse event, or (KEY_PASTE) everything the terminal pasted. */
static void handle_key(SoapEditor *ed, int key)
{
    if (key == KEY_MOUSE) {
        MouseEvent ev;
        if (term_last_mouse(&ev))
            mouse_handle(ed, &ev);
        return;
    }
    if (key != KEY_PASTE) {
        keymap_handle(ed, key);
        return;
    }
    size_t len;
    char *text = term_read_paste(&len); /* owned here */
    if (text)
        act_paste_text(ed, text, len);
    free(text);
}

enum { POLL_AI = 4 };   /* after stdin, resizes, git status, git cat-file: curl's pipes */
#define FIXED_POLL (POLL_AI + AI_POLL_FDS) /* then the terminals */
#define MAX_POLL (FIXED_POLL + 64)
_Static_assert(AI_AGENTS <= TERM_KILL_MAX, "the fatal-signal handler must know every command");

/* ---- when to draw ------------------------------------------------------------------
 * Our own changes are drawn at once. A terminal program's output often comes
 * in pieces (hide the cursor, draw, move it back, show it): drawing in between
 * makes the cursor flicker, so its output waits until the update is whole. */

#define PAUSE_MS 4        /* output stopped for this long: the update is over */
#define UPDATE_MS 24      /* steady output: draw at least this often */
#define CURSOR_MS 40      /* it just hid the cursor: expect it back by then */
#define SYNC_MS 150       /* it said "update begins" (?2026): wait for the end */

typedef struct {
    int now;              /* draw at the next turn */
    long long since;      /* first output not drawn yet; 0 = none */
    long long last;       /* latest output */
    int cursor_was_hidden; /* the focused program's cursor in the last frame */
} Redraw;

static int focused_cursor_hidden(const SoapEditor *ed)
{
    const TermPane *tp = ed->mode == MODE_TERM ? editor_term(ed) : NULL;
    return tp && tp->vt.cursor_hidden;
}

/* ms until the collected output should be drawn; -1 = there is none. */
static int redraw_wait(const SoapEditor *ed, const Redraw *d, long long now)
{
    if (d->now)
        return 0;
    if (!d->since)
        return -1;
    long long at = d->last + PAUSE_MS, most = d->since + UPDATE_MS;
    if (focused_cursor_hidden(ed) && !d->cursor_was_hidden)
        at = most = d->since + CURSOR_MS;
    const Workspace *w = layout_ws(&ed->layout);
    for (size_t p = 0; w && p < w->npanes; p++)
        if (w->panes[p].view.term && w->panes[p].view.term->vt.sync)
            at = most = d->since + SYNC_MS;
    at = at < most ? at : most;
    return at > now ? (int)(at - now) : 0;
}

/* Is `tp` in the workspace on screen? */
static int visible(const SoapEditor *ed, const TermPane *tp)
{
    const Workspace *w = layout_ws(&ed->layout);
    for (size_t p = 0; w && p < w->npanes; p++)
        if (w->panes[p].view.term == tp)
            return 1;
    return 0;
}

/* Read every terminal window that has output. */
static void pump_terms(SoapEditor *ed, const struct pollfd *fds, TermPane *const *terms,
                       size_t n, Redraw *d)
{
    int any = 0;
    for (size_t i = 0; i < n; i++) {
        char before[64], after[64];
        if (!fds[i].revents)
            continue;
        termpane_title(terms[i], before, sizeof before);
        int r = termpane_pump(terms[i]);
        if (r == 0)
            continue;
        any = 1;
        long long now = now_ms();
        turn_output(ed, terms[i], now);
        editor_alert_output(ed, terms[i], now);
        termpane_title(terms[i], after, sizeof after); /* the top bar shows it */
        if (r < 0)
            d->now = 1; /* it exited */
        else if (visible(ed, terms[i]) || strcmp(before, after) != 0 || terms[i]->alert) {
            d->since = d->since ? d->since : now;
            d->last = now;
        }
    }
    if (any) {
        editor_term_sync(ed); /* an exited program drops TERM mode */
        editor_refresh_later(ed); /* a command may have changed files */
    }
}

/* The AI's answer: drawn like a program's output, a few times a second. */
static void pump_ai(SoapEditor *ed, const struct pollfd *fds, Redraw *d)
{
    if (!ai_pump(ed, fds))
        return;
    d->last = now_ms();
    d->since = d->since ? d->since : d->last;
}

/* A key typed into a terminal changes nothing here until the program answers;
 * anything else (Alt+key may have moved the window) is drawn at once. */
static void take_key(SoapEditor *ed, int key, Redraw *d)
{
    const void *focus = editor_term(ed);
    size_t ws = ed->layout.active;
    int plain = ed->mode == MODE_TERM && !ed->msg[0];
    handle_key(ed, key);
    if (!plain || key == KEY_MOUSE || KEY_IS_ALT(key) || ed->mode != MODE_TERM || ed->msg[0] ||
        editor_term(ed) != focus || ed->layout.active != ws)
        d->now = 1;
}

/* The soonest of several poll() timeouts, where -1 means never. */
static int sooner(int a, int b) { return a < 0 ? b : b < 0 || a < b ? a : b; }

/* How long poll() may sleep; -1 = until something happens. */
static int sleep_ms(const SoapEditor *ed, const Redraw *d)
{
    if (term_key_pending())
        return 0;
    if (grep_timeout(ed) == 0)
        return 0; /* it goes on between the keys */
    int ms = sooner(redraw_wait(ed, d, now_ms()), ai_timeout(ed));
    ms = sooner(ms, editor_flash_timeout(ed, now_ms()));
    ms = sooner(ms, turn_timeout(ed, now_ms()));
    ms = sooner(ms, needs_timeout(ed, now_ms()));
    return sooner(ms, sooner(editor_refresh_timeout(ed), editor_alert_timeout(ed, now_ms())));
}

/* The event loop: block in poll() on stdin, SIGWINCH, background git jobs,
 * the AI's request and every terminal tab's pty, so the editor uses no CPU
 * while idle. */
static void run(SoapEditor *ed)
{
    Redraw d = { .now = 1 };
    while (!ed->quit && !term_hung_up()) {
        if (term_take_resize()) {
            update_size(ed);
            ed->painter->rows = 0; /* the terminal may have reflowed the text */
            d.now = 1;
        }
        d.now |= editor_root_sync(ed); /* the AI may have switched workspaces */
        d.now |= editor_refresh_tick(ed);
        d.now |= editor_alert_tick(ed, now_ms());
        d.now |= ai_tick(ed, now_ms()); /* after it: it clears marks on a switch */
        d.now |= grep_tick(ed);
        d.now |= turn_tick(ed, now_ms());
        d.now |= needs_tick(ed, now_ms());
        d.now |= editor_flash_tick(ed, now_ms());
        if (redraw_wait(ed, &d, now_ms()) == 0) {
            redraw_now(ed);
            d = (Redraw){ .cursor_was_hidden = focused_cursor_hidden(ed) };
        }
        editor_changes_start(ed);
        TermPane *terms[MAX_POLL - FIXED_POLL];
        struct pollfd fds[MAX_POLL] = { { .fd = STDIN_FILENO, .events = POLLIN },
                                        { .fd = term_resize_fd(), .events = POLLIN },
                                        { .fd = editor_refresh_fd(ed), .events = POLLIN },
                                        { .fd = editor_changes_fd(ed), .events = POLLIN } };
        size_t n = editor_terms(ed, terms, MAX_POLL - FIXED_POLL);
        for (size_t i = 0; i < n; i++)
            fds[FIXED_POLL + i] = (struct pollfd){ .fd = terms[i]->fd, .events = POLLIN };
        ai_poll_fill(ed, fds + POLL_AI);
        pid_t groups[AI_AGENTS];
        term_kill_with_us(groups, ai_command_groups(ed, groups)); /* if our terminal is closed now */
        int ready = poll(fds, FIXED_POLL + n, sleep_ms(ed, &d));
        if (ready < 0 && errno != EINTR)
            break;
        if (ready < 0)
            continue; /* EINTR (SIGWINCH): handled at the top */
        pump_terms(ed, fds + FIXED_POLL, terms, n, &d);
        pump_ai(ed, fds + POLL_AI, &d);
        if (fds[2].revents)
            d.now |= editor_refresh_pump(ed);
        if (fds[3].revents)
            d.now |= editor_changes_pump(ed);
        if ((fds[0].revents & POLLIN) || term_key_pending()) {
            int key = term_read_key();
            if (key != KEY_NONE)
                take_key(ed, key, &d);
        }
        if (fds[0].revents & (POLLHUP | POLLERR))
            break; /* our own terminal went away */
    }
}

int main(int argc, char **argv)
{
    if (argc > 2) {
        usage(stderr);
        return 2;
    }
    if (argc == 2 && (!strcmp(argv[1], "-h") || !strcmp(argv[1], "--help"))) {
        usage(stdout);
        return 0;
    }
    if (argc == 2 && (!strcmp(argv[1], "-v") || !strcmp(argv[1], "--version"))) {
        printf("soap %s\n", SOAP_VERSION);
        return 0;
    }

    const char *target = argc == 2 ? argv[1] : ".";
    SoapEditor *ed = editor_new();
    if (!ed) {
        fprintf(stderr, "soap: out of memory\n");
        return 1;
    }
    if (keymap_init(ed) < 0 || editor_start(ed, target) < 0) {
        fprintf(stderr, "soap: cannot open %s: %s\n", target, strerror(errno));
        editor_free(ed);
        return 1;
    }
    keymap_load_user_config(ed); /* on errors: built-in keys + status message */
    if (getenv("SOAP_LEVEL"))   /* inside a soap terminal: the outer soap has a sidebar */
        ed->sidebar_visible = 0;
    if (!ed->msg_error)
        rescue_hint(ed);
    if (term_enable_raw() < 0) {
        fprintf(stderr, "soap: cannot set up the terminal: %s\n", strerror(errno));
        editor_free(ed);
        return 1;
    }
    atexit(term_restore);
    Painter painter = { 0 };
    ed->painter = &painter;
    ed->redraw = redraw_now;
    ed->cancelled = ctrl_c_pressed;
    ed->clip_copy = copy_to_clipboard;
    ed->clip_read = read_clipboard;
    update_size(ed);
    run(ed);
    if (!ed->quit) /* cut off: :recover brings it back */
        rescue_save_all(ed);
    term_restore();
    paint_free(&painter);
    editor_free(ed);
    return 0;
}
