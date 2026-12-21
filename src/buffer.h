/* buffer.h — lines of text, a cursor, a dirty flag, load/save and undo/redo.
 *
 * A Buffer knows nothing about terminals, panes or modes. Columns are byte
 * offsets into a line; helpers below step over UTF-8 sequences. Every Buffer
 * always holds at least one (possibly empty) line, and every Line's text is
 * NUL-terminated.
 */
#ifndef SOAP_BUFFER_H
#define SOAP_BUFFER_H

#include <stddef.h>

#define UNDO_LIMIT 200

typedef struct {
    size_t row, col;
} Pos;

typedef struct {
    char *s;
    size_t len;
    unsigned short in_comment; /* highlighter state at line start (see syntax.c) */
} Line;

typedef struct {
    Line *lines;
    size_t nlines;
    Pos cursor;
} Snapshot;

typedef struct {
    Snapshot *items;
    size_t len, cap;
} SnapStack;

/* What a buffer holds. Only a BUF_FILE is ever written to disk; the `path` of
 * the others is a display name like "*man:printf*" and is read-only. */
typedef enum { BUF_FILE, BUF_MAN, BUF_FUNCS, BUF_OUTPUT, BUF_WIKI, BUF_DIFF, BUF_REVIEW,
               BUF_TERM } BufKind;

/* What the file looked like when we last read or wrote it, to notice other
 * programs (git checkout, a formatter) changing it. */
typedef struct {
    int exists;
    long long size, sec;
    long nsec;
} DiskStamp;

typedef enum { DISK_SAME, DISK_CHANGED, DISK_GONE } DiskState;

/* Do we have the committed version of the file? */
typedef enum { BASE_UNKNOWN, BASE_NONE, BASE_READY } BaseState;

struct GrepQuery; /* grep.h */
struct SyntaxDef; /* opaque here: only syntax.c and the renderer look inside */

typedef struct Buffer {
    Line *lines;
    size_t nlines, cap;
    Pos cur;          /* cursor: row + byte column */
    size_t want_col;  /* sticky column for j/k; SIZE_MAX means "end of line" */
    Pos want_at;      /* want_col only applies while the cursor is still here */
    int dirty;
    unsigned long edits;  /* counts changes to the text, undo and reload too */
    int refs;         /* number of file tabs showing this buffer */
    char *path;
    DiskStamp disk;   /* set by buffer_load / buffer_save */
    int disk_warned;  /* the user was told it changed or vanished */
    SnapStack undo, redo;
    BufKind kind;
    int readonly;
    char *link;       /* scratch buffers: the file/dir their lines refer to */
    struct GrepQuery *query; /* a list of :grep results: what was searched, owned */
    size_t result_row; /* BUF_OUTPUT: the row opened last + 1; 0 = none (results.c) */
    const struct SyntaxDef *syntax; /* NULL = no highlighting */
    size_t hl_valid;  /* lines[0..hl_valid) have a valid in_comment */
    char *base;       /* the file as last committed (editor_changes.c), owned */
    size_t base_len;
    BaseState base_state;
    unsigned char *marks; /* LINE_* per line (linediff.h), owned; valid for marks_edits */
    size_t nmarks;
    unsigned long marks_edits;
    int tab_width;    /* 0 = editor default (4), else 2/4/8 */
    int use_tabs;     /* 1 = Tab inserts literal '\t' (Makefiles, .go, :set noet) */
    int wrap_mode;    /* 0 = auto, 1 = force wrap, -1 = force nowrap */
    Pos local_marks[26];    /* 'a'..'z' marks */
    unsigned int marks_set; /* bitmask of set local_marks */
} Buffer;

/* Does closing it lose edits? What the AI Prompt holds is kept elsewhere. */
static inline int buffer_unsaved(const Buffer *b) { return b->dirty && b->kind == BUF_FILE; }

static inline int utf8_cont(char c) { return ((unsigned char)c & 0xC0) == 0x80; }

/* Characters in s, which is also its width: each takes one column here. */
static inline int utf8_columns(const char *s)
{
    int n = 0;
    for (; *s; s++)
        n += !utf8_cont(*s);
    return n;
}

static inline int pos_before(Pos a, Pos b)
{
    return a.row < b.row || (a.row == b.row && a.col < b.col);
}

/* Lifecycle and files. buffer_load treats a missing file as a new empty one. */
Buffer *buffer_new(void);
void buffer_free(Buffer *b);
int buffer_set_path(Buffer *b, const char *path);
int buffer_load(Buffer *b, const char *path);
void buffer_detect_indent(Buffer *b);      /* infer tab_width & use_tabs from path/text */
long buffer_save(Buffer *b);               /* bytes written, or -1 (errno set) */
int buffer_reload(Buffer *b);              /* reread b->path; undo brings the old text back */
DiskState buffer_disk_state(const Buffer *b); /* changed since load / save? */
int buffer_set_text(Buffer *b, const char *text, size_t len); /* replace all; clean */

/* Text access and editing by position. All return 0 on success, -1 on OOM. */
const Line *buffer_line(const Buffer *b, size_t row);
int buffer_insert_text(Buffer *b, Pos at, const char *text, size_t len, Pos *end);
int buffer_delete_range(Buffer *b, Pos from, Pos to);   /* [from, to) */
char *buffer_get_range(const Buffer *b, Pos from, Pos to, size_t *len);
int buffer_delete_lines(Buffer *b, size_t row, size_t count);
/* Move rows first..last up (-1) or down (+1) past the neighbouring line.
 * Returns 1 if they moved, 0 at the edge of the file. No undo step. */
int buffer_move_lines(Buffer *b, size_t first, size_t last, int dir);
int buffer_set_line(Buffer *b, size_t row, const char *s, size_t len);

/* Editing at the cursor. backspace/delete_char return 1 if text changed. */
int buffer_insert_char(Buffer *b, char c);
int buffer_newline(Buffer *b);
int buffer_backspace(Buffer *b);
int buffer_delete_char(Buffer *b, int join_lines);

/* Cursor helpers. */
void buffer_clamp(Buffer *b, int allow_eol);
size_t buffer_next_col(const Line *l, size_t col);
size_t buffer_prev_col(const Line *l, size_t col);
size_t buffer_display_col(const Line *l, size_t col, size_t tab_width);

/* Undo/redo: call buffer_snapshot() *before* a change. A new snapshot after
 * an undo discards the redo branch. Undo/redo return -1 when nothing to do. */
int buffer_snapshot(Buffer *b);
int buffer_undo(Buffer *b);
int buffer_redo(Buffer *b);
void buffer_undo_clear(Buffer *b);
void buffer_undo_drop(Buffer *b);   /* discard the newest undo snapshot */

#endif
