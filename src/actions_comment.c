/* actions_comment.c — gcc (NORMAL) and gc (VISUAL): comment lines out, or
 * back in if all of them are. Another language = one row in styles[]. */
#include "actions.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "editor.h"

typedef struct {
    const char *open, *close;   /* close "" = the rest of the line */
    const char *names;          /* endings, or whole file names, each with spaces around it */
} Style;

static const Style styles[] = {
    { "//", "", " .c .h .cc .cpp .cxx .hpp .hh .rs .go .js .jsx .mjs .cjs .ts .tsx .java .kt .kts "
                ".swift .cs .scala .dart .php .zig .proto .json .jsonc .scss .less .glsl " },
    { "#", "", " .py .sh .bash .zsh .fish .rb .pl .r .jl .yml .yaml .toml .conf .cfg .tf .nix .mk "
               ".cmake .ex .exs Makefile makefile GNUmakefile Dockerfile CMakeLists.txt "
               ".gitignore .dockerignore .env .bashrc .zshrc .profile " },
    { "--", "", " .lua .sql .hs .elm " },
    { ";", "", " .ini .lisp .el .clj .asm " },
    { "\"", "", " .vim .vimrc " },
    { "%", "", " .tex .erl " },
    { "/*", "*/", " .css " },
    { "<!--", "-->", " .html .htm .xml .svg .md .markdown .vue .svelte " },
};

static const Style *style_for(const char *path)
{
    const char *slash = strrchr(path, '/'), *base = slash ? slash + 1 : path;
    const char *dot = strrchr(base, '.');
    char name[80], end[80];
    snprintf(name, sizeof name, " %.70s ", base);
    snprintf(end, sizeof end, " %.70s ", dot ? dot : base);
    for (size_t i = 0; i < sizeof styles / sizeof *styles; i++)
        if (strstr(styles[i].names, name) || strstr(styles[i].names, end))
            return &styles[i];
    return NULL;
}

static size_t indent_of(const Line *l)
{
    size_t i = 0;
    while (i < l->len && (l->s[i] == ' ' || l->s[i] == '\t'))
        i++;
    return i; /* l->len: a blank line */
}

static int starts(const Line *l, size_t at, const char *what)
{
    size_t n = strlen(what);
    return at + n <= l->len && memcmp(l->s + at, what, n) == 0;
}

/* Is there a comment sign at its first character (and the closing one at the end)? */
static int commented(const Line *l, const Style *st)
{
    size_t open = strlen(st->open), close = strlen(st->close), at = indent_of(l);
    return starts(l, at, st->open) && at + open + close <= l->len &&
           starts(l, l->len - close, st->close);
}

static int add_sign(Buffer *b, size_t row, size_t at, const Style *st)
{
    const Line *l = &b->lines[row];
    size_t cap = l->len + strlen(st->open) + strlen(st->close) + 3;
    char *s = malloc(cap); /* buffer_set_line copies it */
    if (!s)
        return -1;
    int n = snprintf(s, cap, "%.*s%s ", (int)at, l->s, st->open);
    memcpy(s + n, l->s + at, l->len - at);
    size_t len = (size_t)n + l->len - at;
    if (*st->close)
        len += (size_t)snprintf(s + len, cap - len, " %s", st->close);
    int rc = buffer_set_line(b, row, s, len);
    free(s);
    return rc;
}

static int take_sign(Buffer *b, size_t row, const Style *st)
{
    const Line *l = &b->lines[row];
    size_t at = indent_of(l), from = at + strlen(st->open), to = l->len - strlen(st->close);
    from += from < to && l->s[from] == ' ';
    to -= *st->close && to > from && l->s[to - 1] == ' ';
    char *s = malloc(l->len + 1); /* buffer_set_line copies it */
    if (!s)
        return -1;
    memcpy(s, l->s, at);
    memcpy(s + at, l->s + from, to - from);
    int rc = buffer_set_line(b, row, s, at + to - from);
    free(s);
    return rc;
}

static void toggle(SoapEditor *ed, size_t first, size_t last)
{
    Buffer *b = editor_edit_buf(ed);
    const Style *st = b ? style_for(b->path) : NULL;
    if (!b)
        return;
    if (!st) {
        editor_error(ed, "No comment style known for %s (:wiki coding, to add one)",
                     editor_display_path(ed, b->path));
        return;
    }
    size_t left = (size_t)-1, lines = 0; /* the sign goes where the least indented line starts */
    int all = 1;
    for (size_t r = first; r <= last && r < b->nlines; r++) {
        const Line *l = &b->lines[r];
        size_t at = indent_of(l);
        if (at == l->len)
            continue;
        lines++;
        left = at < left ? at : left;
        all &= commented(l, st);
    }
    if (!lines || buffer_snapshot(b) < 0)
        return;
    for (size_t r = first; r <= last && r < b->nlines; r++)
        if (indent_of(&b->lines[r]) < b->lines[r].len &&
            (all ? take_sign(b, r, st) : add_sign(b, r, left, st)) < 0)
            break;
    b->cur = (Pos){ first, indent_of(&b->lines[first]) };
    buffer_clamp(b, 0);
    editor_msg(ed, "%zu line%s %s", lines, lines == 1 ? "" : "s",
               all ? "back in" : "commented out  ·  the same key brings them back");
}

void act_comment_lines(SoapEditor *ed)
{
    const Buffer *b = editor_buf(ed);
    if (!b)
        return;
    size_t n = act_count(ed), left = b->nlines - b->cur.row;
    toggle(ed, b->cur.row, b->cur.row + (n < left ? n : left) - 1);
}

void act_visual_comment(SoapEditor *ed)
{
    Pos s, e;
    if (!editor_visual_bounds(ed, &s, &e))
        return;
    editor_set_mode(ed, MODE_NORMAL);
    toggle(ed, s.row, e.row);
}
