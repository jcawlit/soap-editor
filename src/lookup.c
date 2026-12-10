/* lookup.c — man pages, definition search and function listing. See lookup.h. */
#include "lookup.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "runner.h"

static int is_ident(char c) { return isalnum((unsigned char)c) || c == '_'; }

static size_t skip_ws(const char *s, size_t len, size_t i)
{
    while (i < len && (s[i] == ' ' || s[i] == '\t'))
        i++;
    return i;
}

/* Find `w` as a whole word in s[from..len). */
static int find_word(const char *s, size_t len, size_t from, const char *w, size_t *at)
{
    size_t n = strlen(w);
    for (size_t i = from; i + n <= len; i++) {
        if (memcmp(s + i, w, n) == 0 && (i == 0 || !is_ident(s[i - 1])) &&
            (i + n == len || !is_ident(s[i + n]))) {
            *at = i;
            return 1;
        }
    }
    return 0;
}

/* Is s[i..] exactly the word w (followed by a non-identifier char)? */
static int word_at(const char *s, size_t len, size_t i, const char *w)
{
    size_t n = strlen(w);
    return i + n <= len && memcmp(s + i, w, n) == 0 && (i + n == len || !is_ident(s[i + n]));
}

int lookup_word_at(const Line *l, size_t col, char *out, size_t cap)
{
    if (col >= l->len || !is_ident(l->s[col]))
        return 0;
    size_t a = col, b = col;
    while (a > 0 && is_ident(l->s[a - 1]))
        a--;
    while (b < l->len && is_ident(l->s[b]))
        b++;
    if (isdigit((unsigned char)l->s[a]) || b - a >= cap)
        return 0;
    memcpy(out, l->s + a, b - a);
    out[b - a] = '\0';
    return 1;
}

/* ---- man ---------------------------------------------------------------------------- */

size_t lookup_strip_overstrike(char *s, size_t len)
{
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '\b') { /* drop the previous character (a whole UTF-8 sequence) */
            if (o > 0)
                o--;
            while (o > 0 && utf8_cont(s[o]))
                o--;
            continue;
        }
        if (s[i] == '\x1b' && i + 1 < len && s[i + 1] == '[') { /* SGR / CSI escape */
            i += 2;
            while (i < len && !isalpha((unsigned char)s[i]))
                i++;
            continue;
        }
        s[o++] = s[i];
    }
    return o;
}

int lookup_man(const char *word, int width, char **text, size_t *len)
{
    char w[128], cols[32], man[] = "man", s3[] = "3", s2[] = "2";
    char pager[] = "MANPAGER=cat", pager2[] = "PAGER=cat";
    snprintf(w, sizeof w, "%s", word);
    snprintf(cols, sizeof cols, "MANWIDTH=%d", width < 40 ? 40 : width > 200 ? 200 : width);
    char *env[] = { pager, pager2, cols, NULL };
    char *tries[3][4] = { { man, s3, w, NULL }, { man, s2, w, NULL }, { man, w, NULL, NULL } };
    for (int i = 0; i < 3; i++) {
        char *out;
        size_t n;
        int code;
        if (runner_capture(tries[i], NULL, env, NULL, NULL, &out, &n, &code) < 0)
            return -1;
        if (code == 0 && n > 0) {
            n = lookup_strip_overstrike(out, n);
            out[n] = '\0';
            *text = out; /* ownership passes to the caller */
            *len = n;
            return 0;
        }
        free(out);
    }
    return -1;
}

/* ---- C definitions ---------------------------------------------------------------------- */

int lookup_func_name(const char *line, size_t len, char *name, size_t cap)
{
    static const char *const not_funcs[] = { "if", "while", "for", "switch", "return",
                                             "sizeof", NULL };
    if (len == 0 || strchr(" \t#{}/*", line[0]))
        return 0; /* definitions start at column 0 */
    size_t end = len;
    while (end && isspace((unsigned char)line[end - 1]))
        end--;
    if (end && (line[end - 1] == ';' || line[end - 1] == ','))
        return 0; /* prototype or declaration */
    const char *paren = memchr(line, '(', len);
    if (!paren || memchr(line, '=', (size_t)(paren - line)))
        return 0;
    size_t e = (size_t)(paren - line), s;
    while (e && isspace((unsigned char)line[e - 1]))
        e--;
    for (s = e; s && is_ident(line[s - 1]); s--)
        ;
    int has_type = 0;
    for (size_t k = 0; k < s; k++)
        has_type |= is_ident(line[k]);
    if (s == e || !has_type || isdigit((unsigned char)line[s]) || e - s >= cap)
        return 0;
    for (size_t k = 0; not_funcs[k]; k++)
        if (word_at(line, e, s, not_funcs[k]))
            return 0;
    memcpy(name, line + s, e - s);
    name[e - s] = '\0';
    return 1;
}

int lookup_def_col(const char *line, size_t len, const char *name, size_t *col)
{
    static const char *const tags[] = { "struct", "union", "enum", NULL };
    size_t i = skip_ws(line, len, 0), at, n = strlen(name);
    char fname[128];
    if (i < len && line[i] == '#') { /* #define NAME */
        i = skip_ws(line, len, i + 1);
        if (!word_at(line, len, i, "define"))
            return 0;
        i = skip_ws(line, len, i + 6);
        return word_at(line, len, i, name) ? (*col = i, 1) : 0;
    }
    if (lookup_func_name(line, len, fname, sizeof fname) && strcmp(fname, name) == 0)
        return find_word(line, len, 0, name, col);
    for (size_t t = 0; tags[t]; t++) { /* struct NAME {  (or at end of line) */
        for (size_t from = 0; find_word(line, len, from, tags[t], &at); from = at + 1) {
            size_t j = skip_ws(line, len, at + strlen(tags[t]));
            size_t k = skip_ws(line, len, j + n);
            if (word_at(line, len, j, name) && (k == len || line[k] == '{'))
                return (*col = j, 1);
        }
    }
    if (word_at(line, len, i, "typedef") && find_word(line, len, i + 7, name, col))
        return 1;
    if (i < len && line[i] == '}') { /* } NAME;  closing a typedef */
        size_t j = skip_ws(line, len, i + 1);
        size_t k = skip_ws(line, len, j + n);
        if (word_at(line, len, j, name) && k < len && line[k] == ';')
            return (*col = j, 1);
    }
    return 0;
}

typedef struct {
    const char *name, *skip;
    char *path;  /* result, malloc'd */
    size_t row, col, files;
} DefSearch;

static int scan_file(DefSearch *s, const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    char *line = NULL;
    size_t cap = 0, row = 0;
    ssize_t n;
    while (!s->path && (n = getline(&line, &cap, f)) != -1) {
        size_t len = (size_t)n, col;
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            len--;
        if (lookup_def_col(line, len, s->name, &col)) {
            s->path = strdup(path);
            s->row = row;
            s->col = col;
        }
        row++;
    }
    free(line);
    fclose(f);
    return s->path != NULL;
}

static int is_c_file(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && (strcmp(dot, ".c") == 0 || strcmp(dot, ".h") == 0);
}

/* Depth-first over the tree; skips dot-dirs and does not follow symlinks. */
static void walk(DefSearch *s, const char *dir, int depth)
{
    DIR *d = depth <= 8 ? opendir(dir) : NULL;
    struct dirent *e;
    while (d && !s->path && s->files < 5000 && (e = readdir(d)) != NULL) {
        char path[4096];
        struct stat st;
        if (e->d_name[0] == '.' ||
            (size_t)snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= sizeof path ||
            lstat(path, &st) < 0)
            continue;
        if (S_ISDIR(st.st_mode))
            walk(s, path, depth + 1);
        else if (S_ISREG(st.st_mode) && is_c_file(e->d_name)) {
            s->files++;
            if (!s->skip || strcmp(path, s->skip) != 0) /* already scanned first */
                scan_file(s, path);
        }
    }
    if (d)
        closedir(d);
}

int lookup_find_def(const char *root, const char *first, const char *name, char **path,
                    size_t *row, size_t *col)
{
    DefSearch s = { .name = name, .skip = first };
    if (first)
        scan_file(&s, first);
    if (!s.path && root)
        walk(&s, root, 0);
    if (!s.path)
        return -1;
    *path = s.path; /* ownership passes to the caller */
    *row = s.row;
    *col = s.col;
    return 0;
}

char *lookup_funcs_text(const Buffer *b, size_t *len, size_t *count)
{
    size_t cap = 256, used = 0;
    char *out = malloc(cap), name[128];
    *count = 0;
    for (size_t r = 0; out && r < b->nlines; r++) {
        const Line *l = &b->lines[r];
        if (!lookup_func_name(l->s, l->len, name, sizeof name))
            continue;
        size_t need = used + l->len + 32;
        if (need > cap) {
            char *p = realloc(out, cap = need * 2);
            if (!p) {
                free(out);
                return NULL;
            }
            out = p;
        }
        used += (size_t)snprintf(out + used, cap - used, "%6zu  %s\n", r + 1, l->s);
        ++*count;
    }
    if (out && *count == 0)
        used = (size_t)snprintf(out, cap, "(no C functions found)\n");
    if (out)
        *len = used;
    return out; /* caller frees */
}
