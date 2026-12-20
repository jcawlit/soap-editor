/* editor_changes.c — marks beside changed lines. See editor_changes.h. */
#include "editor_changes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "actions.h"
#include "editor.h"
#include "linediff.h"
#include "runner.h"

/* ---- the committed text ---------------------------------------------------------------- */

static void forget(Buffer *b)
{
    free(b->base);
    free(b->marks);
    b->base = NULL;
    b->marks = NULL;
    b->base_len = b->nmarks = 0;
    b->base_state = BASE_UNKNOWN;
}

/* Changes with every commit, checkout, reset...: the size and time of the
 * log git keeps of HEAD. 0 if there is none. */
static unsigned long long head_stamp(const char *top)
{
    static const char *const names[] = { "logs/HEAD", "HEAD" };
    char dotgit[4200], path[8500], line[4096];
    struct stat st;
    if (!top)
        return 0;
    snprintf(dotgit, sizeof dotgit, "%s/.git", top);
    if (stat(dotgit, &st) == 0 && S_ISREG(st.st_mode)) { /* a worktree: "gitdir: path" */
        FILE *f = fopen(dotgit, "r");
        if (f && fgets(line, sizeof line, f) && strncmp(line, "gitdir: ", 8) == 0) {
            line[strcspn(line, "\n")] = '\0';
            if (line[8] == '/')
                snprintf(dotgit, sizeof dotgit, "%s", line + 8);
            else
                snprintf(dotgit, sizeof dotgit, "%.100s/%.4000s", top, line + 8);
        }
        if (f)
            fclose(f);
    }
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        snprintf(path, sizeof path, "%s/%s", dotgit, names[i]);
        if (stat(path, &st) == 0)
            return (unsigned long long)st.st_mtim.tv_sec * 1000003u +
                   (unsigned long long)st.st_mtim.tv_nsec * 31u + (unsigned long long)st.st_size + 1;
    }
    return 0;
}

void editor_changes_check(SoapEditor *ed)
{
    unsigned long long now = head_stamp(ed->git.top);
    if (now == ed->changes.head)
        return;
    ed->changes.head = now;
    for (size_t w = 0; w < ed->layout.nws; w++)
        for (size_t p = 0; p < ed->layout.ws[w].npanes; p++) {
            Buffer *b = ed->layout.ws[w].panes[p].view.buf;
            if (b)
                b->base_state = BASE_UNKNOWN; /* the old marks stay until git answers */
        }
}

void editor_changes_start(SoapEditor *ed)
{
    const Workspace *w = layout_ws(&ed->layout);
    for (size_t p = 0; w && p < w->npanes && !ed->changes.job.pid; p++) {
        Buffer *b = w->panes[p].view.buf;
        if (!b || b->kind != BUF_FILE || b->base_state != BASE_UNKNOWN)
            continue;
        char dir[4096], spec[4200];
        const char *slash = strrchr(b->path, '/');
        b->base_state = BASE_NONE; /* until git says otherwise */
        if (!slash || (size_t)snprintf(dir, sizeof dir, "%.*s", (int)(slash - b->path), b->path) >=
                          sizeof dir)
            continue;
        snprintf(spec, sizeof spec, "HEAD:./%s", slash + 1);
        char *argv[] = { "git", "--no-optional-locks", "cat-file", "blob", spec, NULL };
        if (!(ed->changes.path = strdup(b->path)))
            return;
        if (runner_start(&ed->changes.job, argv, dir[0] ? dir : "/", NULL) < 0) {
            free(ed->changes.path); /* no such folder yet, or no git */
            ed->changes.path = NULL;
        }
    }
}

int editor_changes_fd(const SoapEditor *ed)
{
    return ed->changes.job.pid ? ed->changes.job.fd : -1;
}

int editor_changes_pump(SoapEditor *ed)
{
    RunnerJob *job = &ed->changes.job;
    if (!job->pid || !runner_job_pump(job))
        return 0;
    Buffer *b = layout_find_buffer(&ed->layout, ed->changes.path); /* may be closed by now */
    if (b) {
        forget(b);
        b->base_state = BASE_NONE;
        if (job->exit_code == 0 && job->len < RUNNER_OUTPUT_MAX) { /* 128: not committed */
            b->base = job->out ? job->out : strdup("");
            b->base_len = job->out ? job->len : 0;
            b->base_state = b->base ? BASE_READY : BASE_NONE;
            job->out = NULL; /* owned by the buffer now */
        }
    }
    runner_job_stop(job);
    free(ed->changes.path);
    ed->changes.path = NULL;
    return b != NULL;
}

void editor_changes_free(SoapEditor *ed)
{
    runner_job_stop(&ed->changes.job);
    free(ed->changes.path);
    ed->changes.path = NULL;
}

/* ---- the marks --------------------------------------------------------------------------- */

void editor_changes_update(Buffer *b)
{
    if (!b->base || (b->marks && b->marks_edits == b->edits))
        return;
    unsigned char *m = realloc(b->marks, b->nlines);
    if (!m)
        return;
    b->marks = m;
    b->nmarks = linediff(b->base, b->base_len, b, m) == 0 ? b->nlines : 0;
    b->marks_edits = b->edits;
}

static int marked(const Buffer *b, size_t row) { return row < b->nmarks && b->marks[row]; }

/* The first line of the next / previous run of changes. */
static void go_change(SoapEditor *ed, int dir)
{
    Buffer *b = editor_buf(ed);
    if (!b)
        return;
    editor_changes_update(b);
    if (!b->base) {
        editor_msg(ed, b->kind != BUF_FILE ? "Only files show changes"
                                           : "git has no committed version of this file");
        return;
    }
    size_t r = b->cur.row;
    for (;;) {
        if (dir < 0 ? r == 0 : r + 1 >= b->nlines) {
            editor_msg(ed, "No %s change", dir < 0 ? "earlier" : "later");
            return;
        }
        r = dir < 0 ? r - 1 : r + 1;
        if (marked(b, r) && (r == 0 || !marked(b, r - 1)))
            break;
    }
    b->cur = (Pos){ r, 0 };
    act_first_nonblank(ed);
}

void act_change_next(SoapEditor *ed) { go_change(ed, 1); }
void act_change_prev(SoapEditor *ed) { go_change(ed, -1); }
