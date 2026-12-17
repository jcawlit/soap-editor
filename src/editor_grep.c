/* editor_grep.c — the search job behind :grep and gr. See editor_grep.h. */
#include "editor_grep.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "commands.h"
#include "editor.h"
#include "editor_refresh.h"
#include "project.h"
#include "syntax.h"

#define FILE_MAX (4u << 20)
#define HITS_MAX 5000
#define FIRST_MS 80     /* before a command returns */
#define SLICE_MS 10     /* between two looks at the keyboard */
#define REDRAW_MS 60

struct GrepJob {
    GrepQuery q;
    ProjectFiles files;
    char *root;
    size_t at;          /* the next file */
    size_t hits, found_in, big;
    AiStrBuf text;      /* found, but not in the window yet */
    const Buffer *out;  /* the window's; compared only, see window() */
    long long drawn;
};

static void job_free(struct GrepJob *j)
{
    if (!j)
        return;
    project_free(&j->files);
    ai_strbuf_free(&j->text);
    free(j->root);
    free(j);
}

void grep_free(SoapEditor *ed)
{
    job_free(ed->grep);
    ed->grep = NULL;
}

/* The job's window, or NULL if it was closed or shows something else. */
static Buffer *window(const SoapEditor *ed)
{
    size_t it = 0;
    for (Buffer *b; (b = layout_next_buffer(&ed->layout, &it));)
        if (b == ed->grep->out && b->query && b->query->id == ed->grep->q.id)
            return b;
    return NULL;
}

/* ---- one file ---------------------------------------------------------------------------- */

/* A text file, as it is on disk. No links: what they lead to is searched
 * itself, or is not in the project. */
static int slurp(struct GrepJob *j, const char *path, AiStrBuf *out)
{
    struct stat st;
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return -1;
    int ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
    if (ok && st.st_size > (off_t)FILE_MAX) {
        j->big++;
        ok = 0;
    }
    if (ok && ai_strbuf_reserve(out, (size_t)st.st_size + 1) < 0)
        ok = 0;
    while (ok && out->len <= FILE_MAX) {
        char part[65536];
        ssize_t n = read(fd, part, sizeof part);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            ok = n == 0;
            break;
        }
        ok = !memchr(part, '\0', (size_t)n); /* binary */
        ai_strbuf_add(out, part, (size_t)n);
    }
    close(fd);
    return ok && !out->oom ? 0 : -1;
}

/* The file as soap has it, if it is open: with edits that are not saved. */
static void search_file(SoapEditor *ed, struct GrepJob *j, const char *rel)
{
    char full[4200];
    Diagnostic d;
    if (!grep_wants_file(&j->q, rel) || strchr(rel, '\n') || strlen(rel) >= sizeof d.path)
        return;
    int n = snprintf(full, sizeof full, "%s/%s", strcmp(j->root, "/") == 0 ? "" : j->root, rel);
    if (n < 0 || (size_t)n >= sizeof full)
        return;
    AiStrBuf text = { 0 }; /* freed below */
    const Buffer *b = layout_find_buffer(&ed->layout, full);
    int ok;
    if (b && b->kind == BUF_FILE) {
        for (size_t i = 0; i < b->nlines; i++) {
            ai_strbuf_add(&text, b->lines[i].s, b->lines[i].len);
            ai_strbuf_add(&text, "\n", 1);
        }
        ok = !text.oom;
    } else {
        ok = slurp(j, full, &text) == 0;
    }
    if (ok && text.len) {
        size_t hits = grep_text(&j->q, rel, text.s, text.len, HITS_MAX - j->hits, &j->text);
        j->hits += hits;
        j->found_in += hits > 0;
    }
    ai_strbuf_free(&text);
}

static int finished(const struct GrepJob *j)
{
    return j->at >= j->files.n || j->hits >= HITS_MAX || j->text.oom;
}

static void work(SoapEditor *ed, int ms)
{
    struct GrepJob *j = ed->grep;
    long long until = now_ms() + ms;
    do {
        if (!finished(j))
            search_file(ed, j, j->files.path[j->at++]);
    } while (!finished(j) && now_ms() < until);
}

/* ---- the window ------------------------------------------------------------------------- */

static void title(const struct GrepJob *j, char *out, size_t cap)
{
    char done[32] = "";
    if (!finished(j))
        snprintf(done, sizeof done, " %zu%%", j->at * 100 / j->files.n);
    snprintf(out, cap, "*%s %.60s*%s", j->q.word ? "uses of" : "grep", j->q.pat, done);
}

/* Move what was found into the window. Adding at the end leaves the cursor. */
static void flush(struct GrepJob *j, Buffer *b)
{
    char name[128];
    size_t last = b->nlines - 1;
    title(j, name, sizeof name);
    buffer_set_path(b, name);
    if (j->text.len)
        buffer_insert_text(b, (Pos){ last, b->lines[last].len }, j->text.s, j->text.len, NULL);
    b->dirty = 0;
    ai_strbuf_clear(&j->text);
}

static void add_summary(struct GrepJob *j, int stopped)
{
    ai_strbuf_printf(&j->text, "[%zu match%s in %zu file%s", j->hits, j->hits == 1 ? "" : "es",
                     j->found_in, j->found_in == 1 ? "" : "s");
    if (stopped)
        ai_strbuf_printf(&j->text, "; stopped after %zu of %zu files", j->at, j->files.n);
    else if (j->hits >= HITS_MAX)
        ai_strbuf_puts(&j->text, "; stopped early, that is the most");
    if (j->big)
        ai_strbuf_printf(&j->text, "; %zu over 4 MiB not searched", j->big);
    if (j->files.n >= PROJECT_FILES_MAX)
        ai_strbuf_printf(&j->text, "; only the first %d files", PROJECT_FILES_MAX);
    ai_strbuf_puts(&j->text, "]");
}

/* Where it looked matters: the sidebar may show only a part of the project. */
static void say_none(SoapEditor *ed, const struct GrepJob *j)
{
    editor_error(ed, "No match for %s%s%s  ·  searched %s", j->q.pat, *j->q.files ? " in " : "",
                 j->q.files, j->root);
}

/* The end: the summary, and the job is gone. */
static void finish(SoapEditor *ed, Buffer *b, int stopped)
{
    struct GrepJob *j = ed->grep;
    int oom = j->text.oom;
    size_t hits = j->hits;
    int talk = !editor_prompting(ed); /* else the bottom line is in use */
    if (!oom)
        add_summary(j, stopped);
    j->at = j->files.n; /* for the title */
    flush(j, b);
    if (talk && !hits && !stopped && !oom)
        say_none(ed, j);
    grep_free(ed);
    if (talk && oom)
        editor_error(ed, "Out of memory: the list is not complete");
    else if (talk && stopped && !hits)
        editor_msg(ed, "Stopped: no match so far");
    else if (talk && hits && editor_buf(ed) == b)
        editor_msg(ed, "%zu match%s%s  ·  Enter opens, n p show the next / previous, q closes",
                   hits, hits == 1 ? "" : "es", stopped ? " (stopped)" : "");
}

static int open_window(SoapEditor *ed)
{
    struct GrepJob *j = ed->grep;
    char name[128];
    GrepQuery *q = malloc(sizeof *q); /* owned by the buffer below */
    title(j, name, sizeof name);
    Buffer *b = q ? editor_scratch(ed, BUF_OUTPUT, name, ai_strbuf_str(&j->text), j->text.len,
                                   j->root)
                  : NULL;
    if (!b) {
        free(q);
        return -1; /* it said why */
    }
    *q = j->q;
    b->query = q;
    b->syntax = syntax_named("results");
    b->cur = (Pos){ j->hits ? 2 : 0, 0 }; /* after the title and a file's name */
    j->out = b;
    ai_strbuf_clear(&j->text);
    layout_sync(&ed->layout);
    editor_set_mode(ed, MODE_NORMAL);
    ed->search_on = 0; /* n is the next result now */
    return 0;
}

/* ---- the job ------------------------------------------------------------------------------- */

/* Files that are only in soap, not saved yet. */
static void add_new_files(const SoapEditor *ed, struct GrepJob *j)
{
    size_t it = 0, n = strcmp(j->root, "/") == 0 ? 0 : strlen(j->root);
    for (const Buffer *b; (b = layout_next_buffer(&ed->layout, &it));)
        if (b->kind == BUF_FILE && b->dirty && !b->disk.exists &&
            strncmp(b->path, j->root, n) == 0 && b->path[n] == '/')
            project_add(&j->files, b->path + n + 1);
}

int grep_start(SoapEditor *ed, const GrepQuery *q, int first_ms)
{
    grep_free(ed);
    struct GrepJob *j = calloc(1, sizeof *j);
    if (!j || !(j->root = strdup(ed->tree.root.path))) {
        free(j);
        editor_error(ed, "Out of memory");
        return -1;
    }
    ed->grep = j;
    j->q = *q;
    j->q.id = ++ed->grep_id;
    project_list(&j->files, j->root);
    add_new_files(ed, j);
    ai_strbuf_printf(&j->text, "%s %s%s%s\n", q->word ? "uses of" : "grep", q->pat,
                     *q->files ? " -- " : "", q->files);
    work(ed, first_ms);
    if (finished(j) && !j->hits && !j->text.oom) {
        say_none(ed, j);
        grep_free(ed);
        return -1;
    }
    if (open_window(ed) < 0) {
        grep_free(ed);
        return -1;
    }
    if (finished(j))
        finish(ed, window(ed), 0);
    else
        editor_msg(ed, "Searching %zu files…  ·  Ctrl+c stops", j->files.n);
    return 0;
}

int grep_tick(SoapEditor *ed)
{
    struct GrepJob *j = ed->grep;
    Buffer *b = j ? window(ed) : NULL;
    if (!j)
        return 0;
    if (!b) { /* closed: nobody wants the rest */
        grep_free(ed);
        return 0;
    }
    work(ed, SLICE_MS);
    if (finished(j)) {
        finish(ed, b, 0);
        return 1;
    }
    if (now_ms() - j->drawn < REDRAW_MS)
        return 0;
    size_t had = b->nlines;
    flush(j, b);
    if (had <= 2 && b->nlines > 3) { /* the first ones: go to them */
        Pos *cur = editor_buf(ed) == b ? &b->cur : NULL;
        if (cur && cur->row == 0)
            cur->row = 2;
    }
    j->drawn = now_ms();
    return 1;
}

int grep_stop(SoapEditor *ed)
{
    Buffer *b = ed->grep ? window(ed) : NULL;
    if (b)
        finish(ed, b, 1);
    return b != NULL;
}

int grep_timeout(const SoapEditor *ed) { return ed->grep ? 0 : -1; }

/* ---- commands and keys ------------------------------------------------------------------------ */

int cmd_grep(SoapEditor *ed, const CmdArgs *a)
{
    GrepQuery q;
    if (grep_parse(&q, a->args) < 0) {
        editor_error(ed, "Usage: :grep text   or   :grep text -- *.c src/");
        return -1;
    }
    return grep_start(ed, &q, FIRST_MS);
}

void act_find_uses(SoapEditor *ed)
{
    const Buffer *b = editor_buf(ed);
    char word[GREP_TEXT_MAX];
    GrepQuery q;
    if (!b || !grep_word_at(buffer_line(b, b->cur.row), b->cur.col, word, sizeof word) ||
        grep_word(&q, word) < 0)
        editor_error(ed, "No word under the cursor");
    else
        grep_start(ed, &q, FIRST_MS);
}
