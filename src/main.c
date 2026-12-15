/* main.c — entry point: parse args, set up the terminal, run the event loop. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <poll.h>
#include <string.h>
#include <unistd.h>

#include "actions.h"
#include "clipboard.h"
#include "editor.h"
#include "editor_refresh.h"
#include "editor_term.h"
#include "keymap.h"
#include "render.h"
#include "term.h"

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

/* Hook for blocking tools: draw the current state now. */
static void redraw_now(SoapEditor *ed)
{
    ABuf frame = { 0 };
    editor_scroll(ed);
    render_frame(ed, &frame);
    if (!frame.oom)
        term_write(frame.data, frame.len);
    ab_free(&frame);
}

/* Hook for blocking tools: was Ctrl+C pressed? Other keys are dropped. */
static int ctrl_c_pressed(SoapEditor *ed)
{
    (void)ed;
    struct pollfd p = { .fd = STDIN_FILENO, .events = POLLIN };
    while (poll(&p, 1, 0) > 0)
        if (term_read_key() == CTRL_KEY('c'))
            return 1;
    return 0;
}

/* Hook for yanks: the system clipboard. */
static void copy_to_clipboard(SoapEditor *ed, const char *text, size_t len)
{
    (void)ed;
    clipboard_copy(text, len);
}

/* A key, or (KEY_PASTE) everything the terminal pasted. */
static void handle_key(SoapEditor *ed, int key)
{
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

#define FIXED_POLL 3 /* stdin, resizes, git status; then the terminals */
#define MAX_POLL (FIXED_POLL + 64)

/* Read every terminal tab that has output; 1 if anything changed. */
static int pump_terms(SoapEditor *ed, const struct pollfd *fds, TermPane *const *terms,
                      size_t n)
{
    int changed = 0;
    for (size_t i = 0; i < n; i++)
        if (fds[i].revents)
            changed |= termpane_pump(terms[i]) != 0; /* -1 (exited) also redraws */
    if (changed) {
        editor_term_sync(ed); /* an exited program drops TERM mode */
        editor_refresh_later(ed); /* a command may have changed files */
    }
    return changed;
}

/* The event loop: block in poll() on stdin, SIGWINCH, a background git
 * status and every terminal tab's pty, so the editor uses no CPU while idle. */
static void run(SoapEditor *ed)
{
    ABuf frame = { 0 };
    int dirty = 1;
    while (!ed->quit) {
        if (term_take_resize()) {
            update_size(ed);
            dirty = 1;
        }
        dirty |= editor_refresh_tick(ed);
        if (dirty) {
            editor_scroll(ed);
            render_frame(ed, &frame);
            if (!frame.oom)
                term_write(frame.data, frame.len);
            dirty = 0;
        }
        TermPane *terms[MAX_POLL - FIXED_POLL];
        struct pollfd fds[MAX_POLL] = { { .fd = STDIN_FILENO, .events = POLLIN },
                                        { .fd = term_resize_fd(), .events = POLLIN },
                                        { .fd = editor_refresh_fd(ed), .events = POLLIN } };
        size_t n = editor_terms(ed, terms, MAX_POLL - FIXED_POLL);
        for (size_t i = 0; i < n; i++)
            fds[FIXED_POLL + i] = (struct pollfd){ .fd = terms[i]->fd, .events = POLLIN };
        int ready = poll(fds, FIXED_POLL + n,
                         term_key_pending() ? 0 : editor_refresh_timeout(ed));
        if (ready < 0 && errno != EINTR)
            break;
        if (ready < 0)
            continue; /* EINTR (SIGWINCH): handled at the top */
        dirty |= pump_terms(ed, fds + FIXED_POLL, terms, n);
        if (fds[2].revents)
            dirty |= editor_refresh_pump(ed);
        if ((fds[0].revents & POLLIN) || term_key_pending()) {
            int key = term_read_key();
            if (key != KEY_NONE) {
                handle_key(ed, key);
                dirty = 1;
            }
        }
        if (fds[0].revents & (POLLHUP | POLLERR))
            break; /* our own terminal went away */
    }
    ab_free(&frame);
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
    if (term_enable_raw() < 0) {
        fprintf(stderr, "soap: cannot set up the terminal: %s\n", strerror(errno));
        editor_free(ed);
        return 1;
    }
    atexit(term_restore);
    ed->redraw = redraw_now;
    ed->cancelled = ctrl_c_pressed;
    ed->clip_copy = copy_to_clipboard;
    update_size(ed);
    run(ed);
    term_restore();
    editor_free(ed);
    return 0;
}
