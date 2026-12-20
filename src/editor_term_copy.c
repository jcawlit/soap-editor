/* editor_term_copy.c — NORMAL mode on a terminal window: a read-only text
 * copy of its scrollback and screen, so motions, / search, v / V and y work
 * on terminal output exactly as on a file. See editor_term.h. */
#include "editor_term.h"

#include <stdlib.h>
#include <string.h>

#include "editor.h"

/* History line h (0 = the oldest scrollback line) as cells. */
static const VtCell *history_row(const VTerm *vt, int h, int *len)
{
    int back = h < vt->sb_count ? vt->sb_count - h : 0;
    return vterm_view_row(vt, back, h - (vt->sb_count - back), len);
}

/* Does its text go on in the next line, for want of room? */
static int wrapped(const VTerm *vt, int h)
{
    int len = 0;
    const VtCell *row = h < vt->sb_count + vt->rows ? history_row(vt, h, &len) : NULL;
    return row && len > 0 && (row[len - 1].attr & VT_WRAPPED);
}

/* Byte offset of cell `cx` in the text of history line h (each cell is its
 * character's UTF-8 bytes, or one space when blank). */
static size_t cell_to_byte(const VTerm *vt, int h, int cx)
{
    int len = 0;
    const VtCell *row = history_row(vt, h, &len);
    size_t n = 0;
    for (int c = 0; row && c < cx && c < len; c++)
        n += row[c].ch[0] ? strnlen(row[c].ch, sizeof row[c].ch) : 1;
    return n;
}

static int put(char **s, size_t *n, size_t *cap, const char *add, size_t len)
{
    if (*n + len + 1 > *cap) {
        size_t c = (*n + len + 1) * 2;
        char *p = realloc(*s, c);
        if (!p)
            return -1;
        *s = p;
        *cap = c;
    }
    memcpy(*s + *n, add, len);
    *n += len;
    return 0;
}

/* All history lines, newline-separated, trailing blanks trimmed. Blank lines
 * at the bottom of the screen are left out, but never line `keep` or above. */
static char *history_text(const VTerm *vt, int keep, size_t *out_len)
{
    size_t n = 0, cap = 4096, cut = 0;
    char *s = malloc(cap);
    int total = vt->sb_count + vt->rows;
    for (int h = 0; s && h < total; h++) {
        if (h > 0 && put(&s, &n, &cap, "\n", 1) < 0)
            goto oom;
        int len = 0;
        const VtCell *row = history_row(vt, h, &len);
        size_t start = n;
        for (int c = 0; row && c < len; c++) {
            const char *ch = row[c].ch[0] ? row[c].ch : " ";
            if (put(&s, &n, &cap, ch, strnlen(ch, sizeof row[c].ch)) < 0)
                goto oom;
        }
        while (n > start && s[n - 1] == ' ' && !wrapped(vt, h))
            n--;
        if (n > start || h <= keep)
            cut = n;
    }
    if (s) {
        s[cut] = '\0';
        *out_len = cut;
    }
    return s;
oom:
    free(s);
    return NULL;
}

char *editor_term_text(const TermPane *tp, size_t *len) { return history_text(&tp->vt, 0, len); }

/* The cursor was not moved since the last copy: it goes along with the
 * program's, so that new output stays in view as in TERM. */
static int following(const SoapEditor *ed)
{
    const Pos *c = &ed->term_copy->cur, *at = &ed->term_copy_at;
    return (ed->mode == MODE_NORMAL || ed->mode == MODE_TREE) && !ed->op &&
           c->row == at->row && c->col == at->col;
}

void editor_term_copy_sync(SoapEditor *ed)
{
    TermPane *tp = editor_term(ed);
    if (!tp || ed->mode == MODE_TERM)
        return;
    int fresh = ed->term_copy_of != tp || !ed->term_copy;
    if (!fresh && ed->term_copy_gen == tp->gen)
        return;
    if (!ed->term_copy && !(ed->term_copy = buffer_new()))
        return;
    fresh = fresh || following(ed);
    Buffer *b = ed->term_copy;
    const VTerm *vt = &tp->vt;
    int at = vt->sb_count + vt->cy; /* the program's cursor line */
    Pos cur = fresh ? (Pos){ (size_t)at, cell_to_byte(vt, at, vt->cx) } : b->cur;
    size_t len = 0;
    char *text = history_text(vt, at, &len);
    int rc = text ? buffer_set_text(b, text, len) : -1;
    free(text);
    ed->term_copy_of = rc == 0 ? tp : NULL;
    if (rc < 0)
        return;
    if (!b->path)
        buffer_set_path(b, "*terminal*");
    b->kind = BUF_TERM;
    b->readonly = 1;
    b->cur = cur;
    buffer_clamp(b, 0);
    if (fresh) {
        ed->term_copy_at = b->cur;
        tp->back = 0;
    }
    ed->term_copy_gen = tp->gen;
}

/* The copy, when `tp` is the focused terminal and it is in use. */
static const Buffer *copy_of(const SoapEditor *ed, const TermPane *tp)
{
    return tp && editor_term(ed) == tp ? editor_buf(ed) : NULL;
}

void editor_term_follow(SoapEditor *ed, TermPane *tp, int rows)
{
    const Buffer *b = copy_of(ed, tp);
    if (!b || rows < 1)
        return;
    long sb = tp->vt.sb_count, top = sb - tp->back, row = (long)b->cur.row;
    long back = tp->back;
    if (row < top)
        back = sb - row;
    else if (row >= top + rows)
        back = sb - (row - rows + 1);
    tp->back = (int)(back < 0 ? 0 : back > sb ? sb : back);
}

int editor_term_copy_cursor(const SoapEditor *ed, const TermPane *tp, int *row, int *col)
{
    const Buffer *b = copy_of(ed, tp);
    if (!b)
        return 0;
    long r = (long)b->cur.row - (tp->vt.sb_count - tp->back);
    if (r < 0 || r >= tp->vt.rows)
        return 0;
    const Line *l = buffer_line(b, b->cur.row);
    int c = 0;
    for (size_t i = 0; i < b->cur.col && i < l->len; i++)
        c += !utf8_cont(l->s[i]);
    *row = (int)r;
    *col = c;
    return 1;
}

int editor_term_selected(const SoapEditor *ed, const TermPane *tp, int r, size_t byte)
{
    Pos s, e;
    int linewise;
    if (!copy_of(ed, tp) || !editor_lit(ed, &s, &e, &linewise))
        return 0;
    long hl = (long)tp->vt.sb_count - tp->back + r;
    if (hl < 0)
        return 0;
    size_t h = (size_t)hl;
    if (h < s.row || h > e.row)
        return 0;
    if (linewise)
        return 1;
    return (h > s.row || byte >= s.col) && (h < e.row || byte <= e.col);
}

const Line *editor_term_line(const SoapEditor *ed, const TermPane *tp, int r)
{
    const Buffer *b = copy_of(ed, tp);
    long h = (long)tp->vt.sb_count - tp->back + r;
    return b && h >= 0 && (size_t)h < b->nlines ? &b->lines[h] : NULL;
}

void editor_term_unwrap(const SoapEditor *ed, size_t from, char *text, size_t *len)
{
    const TermPane *tp = editor_term(ed);
    size_t n = 0;
    for (size_t i = 0, h = from; tp && i < *len; i++) {
        if (text[i] != '\n' || !wrapped(&tp->vt, (int)h++))
            text[n++] = text[i];
    }
    if (tp) {
        text[n] = '\0';
        *len = n;
    }
}

int editor_term_paste(SoapEditor *ed, int deleted)
{
    TermPane *tp = editor_term(ed);
    if (!tp)
        return 0;
    const Register *reg = editor_paste_source(ed, deleted);
    if (!reg)
        return 1;
    if (tp->exited)
        editor_error(ed, "The program has exited  ·  :q closes the window");
    else if (termpane_paste(tp, reg->text, reg->len) < 0)
        editor_error(ed, "Terminal write failed");
    else
        editor_term_enter(ed);
    return 1;
}
