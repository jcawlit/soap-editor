/* editor_refresh.c — when to look at the disk again, and what to do with open
 * files that changed there. See editor_refresh.h. */
#include "editor_refresh.h"

#include <errno.h>
#include <limits.h>
#include <string.h>
#include <time.h>

#include "editor.h"
#include "editor_changes.h"
#include "editor_git.h"
#include "vibe.h"

#define SETTLE_MS 300     /* let a command finish before looking */
#define SPACING_MS 2000   /* least time between refreshes caused by output */
#define SPACING_COST 20   /* ...or this many times what git status took */

long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

void editor_refresh_soon(SoapEditor *ed) { ed->refresh.due = 1; }

/* A busy program must not cause constant work, nor postpone the refresh
 * forever: the first output sets the time, later output does not move it. */
void editor_refresh_later(SoapEditor *ed)
{
    if (ed->refresh.due)
        return;
    long long soon = now_ms() + SETTLE_MS, next = ed->refresh.last + ed->refresh.spacing;
    ed->refresh.due = soon > next ? soon : next;
}

int editor_refresh_timeout(const SoapEditor *ed)
{
    if (!ed->refresh.due)
        return -1;
    long long left = ed->refresh.due - now_ms();
    return left <= 0 ? 0 : left > INT_MAX ? INT_MAX : (int)left;
}

/* ---- open files ------------------------------------------------------------------- */

static int check_buffer(SoapEditor *ed, Buffer *b)
{
    DiskState now = buffer_disk_state(b);
    const char *name = editor_display_path(ed, b->path);
    if (now == DISK_SAME)
        return 0;
    if (now == DISK_CHANGED && !b->dirty) {
        Pos cur = b->cur;
        int rc = buffer_reload(b);
        name = editor_display_path(ed, b->path); /* the reload replaced b->path */
        if (rc < 0) {
            editor_error(ed, "Cannot reload %s: %s", name, strerror(errno));
            return 1;
        }
        if (b == editor_buf(ed) && (ed->mode == MODE_VISUAL || ed->mode == MODE_VLINE))
            editor_set_mode(ed, MODE_NORMAL); /* the selected text is gone */
        if (b == editor_buf(ed) && ed->mode == MODE_INSERT) {
            b->cur = cur; /* may sit after the last character */
            buffer_clamp(b, 1);
        }
        if (!ed->msg[0]) /* what a key just said matters more */
            editor_msg(ed, "%s changed on disk: reloaded (u brings the old text back)", name);
        return 1;
    }
    if (b->disk_warned)
        return 0;
    b->disk_warned = 1; /* say it once; :w checks again */
    if (now == DISK_GONE)
        editor_error(ed, "%s no longer exists on disk (:w writes it again)", name);
    else
        editor_error(ed, "%s changed on disk too (:w! keeps your edits, :e! loads it)", name);
    return 1;
}

int editor_check_disk(SoapEditor *ed)
{
    int redraw = 0;
    size_t it = 0;
    for (Buffer *b; (b = layout_next_buffer(&ed->layout, &it));)
        if (b->kind == BUF_FILE)
            redraw |= check_buffer(ed, b);
    return redraw;
}

/* ---- the event loop's side ---------------------------------------------------------- */

int editor_refresh_tick(SoapEditor *ed)
{
    if (!ed->refresh.due || editor_refresh_timeout(ed) > 0)
        return 0;
    ed->refresh.due = 0;
    ed->refresh.last = now_ms();
    if (!ed->refresh.spacing)
        ed->refresh.spacing = SPACING_MS;
    int redraw = vibe_tick(ed); /* first: what it shows may need rereading */
    redraw |= editor_check_disk(ed);
    editor_changes_check(ed);
    if (tree_changed(&ed->tree)) {
        tree_rescan(&ed->tree);
        redraw = 1;
    }
    if (ed->sidebar_visible) { /* showing it again asks for a refresh */
        ed->git.started = ed->refresh.last;
        redraw |= git_panel_start(ed);
    }
    return redraw;
}

int editor_refresh_fd(const SoapEditor *ed) { return ed->git.job.pid ? ed->git.job.fd : -1; }

int editor_refresh_pump(SoapEditor *ed)
{
    if (!git_panel_pump(ed))
        return 0;
    long long cost = (now_ms() - ed->git.started) * SPACING_COST;
    ed->refresh.spacing = cost > SPACING_MS ? cost : SPACING_MS;
    return 1;
}
