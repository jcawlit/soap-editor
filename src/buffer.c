/* buffer.c — text storage, editing primitives and file I/O.
 * Undo/redo lives in undo.c (same module, same header). */
#include "buffer.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

/* ---- line storage ------------------------------------------------------ */

/* Set l to a + m + z. Any part may alias l->s: we copy before freeing. */
static int line_set3(Line *l, const char *a, size_t al, const char *m, size_t ml,
                     const char *z, size_t zl)
{
    char *p = malloc(al + ml + zl + 1);
    if (!p)
        return -1;
    if (al)
        memcpy(p, a, al);
    if (ml)
        memcpy(p + al, m, ml);
    if (zl)
        memcpy(p + al + ml, z, zl);
    p[al + ml + zl] = '\0';
    free(l->s);
    l->s = p;
    l->len = al + ml + zl;
    return 0;
}

static int lines_reserve(Buffer *b, size_t need)
{
    if (need <= b->cap)
        return 0;
    size_t cap = b->cap ? b->cap * 2 : 16;
    while (cap < need)
        cap *= 2;
    Line *p = realloc(b->lines, cap * sizeof *p);
    if (!p)
        return -1;
    b->lines = p;
    b->cap = cap;
    return 0;
}

/* Insert n empty lines before row. */
static int lines_insert(Buffer *b, size_t row, size_t n)
{
    if (n == 0)
        return 0;
    if (lines_reserve(b, b->nlines + n) < 0)
        return -1;
    memmove(b->lines + row + n, b->lines + row, (b->nlines - row) * sizeof(Line));
    for (size_t i = 0; i < n; i++) {
        char *p = calloc(1, 1);
        if (!p) {
            for (size_t j = 0; j < i; j++)
                free(b->lines[row + j].s);
            memmove(b->lines + row, b->lines + row + n, (b->nlines - row) * sizeof(Line));
            return -1;
        }
        b->lines[row + i] = (Line){ p, 0, 0 };
    }
    b->nlines += n;
    return 0;
}

static void lines_remove(Buffer *b, size_t row, size_t n)
{
    for (size_t i = row; i < row + n; i++)
        free(b->lines[i].s);
    memmove(b->lines + row, b->lines + row + n, (b->nlines - row - n) * sizeof(Line));
    b->nlines -= n;
}

/* An edit at `row` invalidates highlighter state for the rows after it. */
static void touched(Buffer *b, size_t row)
{
    b->edits++;
    if (b->hl_valid > row + 1)
        b->hl_valid = row + 1;
}

/* ---- lifecycle & files -------------------------------------------------- */

Buffer *buffer_new(void)
{
    Buffer *b = calloc(1, sizeof *b);
    if (!b)
        return NULL;
    if (lines_insert(b, 0, 1) < 0) {
        free(b);
        return NULL;
    }
    return b;
}

void buffer_free(Buffer *b)
{
    if (!b)
        return;
    lines_remove(b, 0, b->nlines);
    free(b->lines);
    free(b->path);
    free(b->base);
    free(b->marks);
    free(b->link);
    free(b->query);
    buffer_undo_clear(b);
    free(b);
}

int buffer_set_path(Buffer *b, const char *path)
{
    char *p = strdup(path);
    if (!p)
        return -1;
    free(b->path);
    b->path = p;
    return 0;
}

static DiskStamp stamp_of(const char *path)
{
    struct stat st;
    if (stat(path, &st) < 0)
        return (DiskStamp){ 0 };
    return (DiskStamp){ 1, (long long)st.st_size, (long long)st.st_mtim.tv_sec,
                        st.st_mtim.tv_nsec };
}

static void remember_disk(Buffer *b)
{
    b->disk = stamp_of(b->path);
    b->disk_warned = 0;
}

DiskState buffer_disk_state(const Buffer *b)
{
    DiskStamp now = stamp_of(b->path), was = b->disk;
    if (!now.exists)
        return was.exists ? DISK_GONE : DISK_SAME;
    return was.exists && now.size == was.size && now.sec == was.sec && now.nsec == was.nsec
               ? DISK_SAME : DISK_CHANGED;
}

void buffer_detect_indent(Buffer *b)
{
    if (!b || !b->path)
        return;
    const char *base = strrchr(b->path, '/');
    base = base ? base + 1 : b->path;
    const char *ext = strrchr(base, '.');
    if (strcmp(base, "Makefile") == 0 || strcmp(base, "makefile") == 0 ||
        strcmp(base, "GNUmakefile") == 0 || (ext && (strcmp(ext, ".mk") == 0 || strcmp(ext, ".go") == 0))) {
        b->use_tabs = 1;
        b->tab_width = 4;
        return;
    }
    int tabs = 0, sp2 = 0, sp4 = 0;
    size_t limit = b->nlines < 80 ? b->nlines : 80;
    for (size_t i = 0; i < limit; i++) {
        const Line *l = &b->lines[i];
        if (l->len == 0)
            continue;
        if (l->s[0] == '\t') {
            tabs++;
        } else if (l->s[0] == ' ') {
            size_t n = 0;
            while (n < l->len && l->s[n] == ' ')
                n++;
            if (n < l->len && l->s[n] != '\t') {
                if (n == 2)
                    sp2++;
                else if (n == 4)
                    sp4++;
            }
        }
    }
    if (tabs > sp2 + sp4 && tabs >= 2) {
        b->use_tabs = 1;
        b->tab_width = 4;
    } else if (sp2 > sp4 && sp2 >= 2) {
        b->use_tabs = 0;
        b->tab_width = 2;
    }
}

int buffer_load(Buffer *b, const char *path)
{
    if (buffer_set_path(b, path) < 0)
        return -1;
    remember_disk(b); /* before reading: a write during the read shows up later */
    FILE *f = fopen(b->path, "r"); /* not `path`: it may be the old b->path */
    if (!f) {
        if (errno == ENOENT) {
            buffer_detect_indent(b);
            return 0; /* new file: start empty */
        }
        return -1;
    }

    int rc = 0;
    char *line = NULL;
    size_t cap = 0;
    ssize_t n;
    lines_remove(b, 0, b->nlines);
    while ((n = getline(&line, &cap, f)) != -1) {
        size_t len = (size_t)n;
        if (len && line[len - 1] == '\n')
            len--;
        if (lines_insert(b, b->nlines, 1) < 0 ||
            line_set3(&b->lines[b->nlines - 1], line, len, NULL, 0, NULL, 0) < 0) {
            rc = -1;
            break;
        }
    }
    if (ferror(f))
        rc = -1;
    int saved = errno;
    free(line);
    fclose(f);
    if (b->nlines == 0 && lines_insert(b, 0, 1) < 0)
        rc = -1;
    b->cur = (Pos){ 0, 0 };
    b->dirty = 0;
    b->hl_valid = 0;
    b->edits++;
    buffer_detect_indent(b);
    buffer_undo_clear(b);
    errno = saved;
    return rc;
}

int buffer_reload(Buffer *b)
{
    Pos cur = b->cur;
    if (buffer_snapshot(b) < 0)
        return -1;
    SnapStack undo = b->undo; /* buffer_load() would clear it */
    b->undo = (SnapStack){ 0 };
    int rc = buffer_load(b, b->path);
    b->undo = undo;
    b->cur = cur;
    buffer_clamp(b, 0);
    return rc;
}

int buffer_set_text(Buffer *b, const char *text, size_t len)
{
    lines_remove(b, 0, b->nlines);
    if (lines_insert(b, 0, 1) < 0)
        return -1;
    int rc = buffer_insert_text(b, (Pos){ 0, 0 }, text, len, NULL);
    b->cur = (Pos){ 0, 0 };
    b->dirty = 0;
    b->hl_valid = 0;
    b->edits++;
    buffer_undo_clear(b);
    return rc;
}

long buffer_save(Buffer *b)
{
    if (!b->path) {
        errno = EINVAL;
        return -1;
    }
    FILE *f = fopen(b->path, "w");
    if (!f)
        return -1;
    long bytes = 0;
    for (size_t i = 0; i < b->nlines; i++) {
        const Line *l = &b->lines[i];
        if (fwrite(l->s, 1, l->len, f) != l->len || fputc('\n', f) == EOF) {
            int saved = errno;
            fclose(f);
            errno = saved;
            return -1;
        }
        bytes += (long)l->len + 1;
    }
    if (fclose(f) != 0)
        return -1;
    b->dirty = 0;
    remember_disk(b);
    return bytes;
}

/* ---- editing by position -------------------------------------------------- */

const Line *buffer_line(const Buffer *b, size_t row)
{
    return &b->lines[row < b->nlines ? row : b->nlines - 1];
}

static Pos clamp_pos(const Buffer *b, Pos p)
{
    if (p.row >= b->nlines)
        p.row = b->nlines - 1;
    if (p.col > b->lines[p.row].len)
        p.col = b->lines[p.row].len;
    return p;
}

int buffer_insert_text(Buffer *b, Pos at, const char *text, size_t len, Pos *end)
{
    at = clamp_pos(b, at);
    const Line *l = &b->lines[at.row];
    size_t tail_len = l->len - at.col;
    char *tail = malloc(tail_len + 1);
    if (!tail)
        return -1;
    memcpy(tail, l->s + at.col, tail_len);

    size_t newlines = 0;
    for (size_t i = 0; i < len; i++)
        newlines += text[i] == '\n';
    if (lines_insert(b, at.row + 1, newlines) < 0) {
        free(tail);
        return -1;
    }

    /* Each '\n'-separated segment fills one line; the first keeps the text
     * before `at`, the last gets the old tail appended. */
    const char *seg = text, *stop = text + len;
    size_t row = at.row;
    int rc = 0;
    for (;;) {
        const char *nl = memchr(seg, '\n', (size_t)(stop - seg));
        size_t slen = (size_t)((nl ? nl : stop) - seg);
        Line *dst = &b->lines[row];
        size_t keep = row == at.row ? at.col : 0;
        if (line_set3(dst, dst->s, keep, seg, slen, nl ? NULL : tail, nl ? 0 : tail_len) < 0) {
            rc = -1;
            break;
        }
        if (!nl) {
            if (end)
                *end = (Pos){ row, keep + slen };
            break;
        }
        seg = nl + 1;
        row++;
    }
    free(tail);
    b->dirty = 1;
    touched(b, at.row);
    return rc;
}

int buffer_delete_range(Buffer *b, Pos from, Pos to)
{
    if (pos_before(to, from)) {
        Pos t = from;
        from = to;
        to = t;
    }
    from = clamp_pos(b, from);
    to = clamp_pos(b, to);
    Line *first = &b->lines[from.row];
    const Line *last = &b->lines[to.row];
    if (line_set3(first, first->s, from.col, last->s + to.col, last->len - to.col, NULL, 0) < 0)
        return -1;
    if (to.row > from.row)
        lines_remove(b, from.row + 1, to.row - from.row);
    b->cur = from;
    b->dirty = 1;
    touched(b, from.row);
    return 0;
}

char *buffer_get_range(const Buffer *b, Pos from, Pos to, size_t *out_len)
{
    if (pos_before(to, from)) {
        Pos t = from;
        from = to;
        to = t;
    }
    from = clamp_pos(b, from);
    to = clamp_pos(b, to);

    size_t total = 0;
    for (size_t r = from.row; r <= to.row; r++) {
        size_t s = r == from.row ? from.col : 0;
        size_t e = r == to.row ? to.col : b->lines[r].len;
        total += e - s + (r < to.row);
    }
    char *out = malloc(total + 1);
    if (!out)
        return NULL;
    size_t o = 0;
    for (size_t r = from.row; r <= to.row; r++) {
        size_t s = r == from.row ? from.col : 0;
        size_t e = r == to.row ? to.col : b->lines[r].len;
        memcpy(out + o, b->lines[r].s + s, e - s);
        o += e - s;
        if (r < to.row)
            out[o++] = '\n';
    }
    out[o] = '\0';
    if (out_len)
        *out_len = o;
    return out;
}

int buffer_delete_lines(Buffer *b, size_t row, size_t count)
{
    if (row >= b->nlines || count == 0)
        return -1;
    if (count > b->nlines - row)
        count = b->nlines - row;
    if (count == b->nlines) {
        lines_remove(b, 1, b->nlines - 1);
        if (line_set3(&b->lines[0], NULL, 0, NULL, 0, NULL, 0) < 0)
            return -1;
    } else {
        lines_remove(b, row, count);
    }
    if (b->cur.row >= b->nlines)
        b->cur.row = b->nlines - 1;
    b->dirty = 1;
    touched(b, row);
    return 0;
}

int buffer_move_lines(Buffer *b, size_t first, size_t last, int dir)
{
    if (first > last || last >= b->nlines || (dir < 0 ? first == 0 : last + 1 >= b->nlines))
        return 0;
    size_t n = last - first + 1, from = dir < 0 ? first - 1 : last + 1;
    Line jumped = b->lines[from]; /* the neighbour goes to the other side */
    memmove(b->lines + (dir < 0 ? first - 1 : first + 1), b->lines + first, n * sizeof(Line));
    b->lines[dir < 0 ? last : first] = jumped;
    b->dirty = 1;
    touched(b, dir < 0 ? first - 1 : first);
    if (b->hl_valid > (dir < 0 ? first - 1 : first)) /* states moved along with the lines */
        b->hl_valid = dir < 0 ? first - 1 : first;
    return 1;
}

int buffer_set_line(Buffer *b, size_t row, const char *s, size_t len)
{
    if (row >= b->nlines)
        return -1;
    if (line_set3(&b->lines[row], s, len, NULL, 0, NULL, 0) < 0)
        return -1;
    b->dirty = 1;
    touched(b, row);
    return 0;
}
