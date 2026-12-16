/* ai_ignore.c — .gitignore patterns. See ai_ignore.h. */
#include "ai_ignore.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 4096 /* the longest path that is matched */

/* ---- one pattern --------------------------------------------------------------------- */

typedef enum {
    T_CHAR,  /* this character */
    T_ONE,   /* ?  any character but / */
    T_SET,   /* [...] */
    T_STAR,  /* *  any run of characters but / */
    T_DIRS,  /* "**" and a slash: any number of whole folders */
    T_ALL,   /* "**" at the end: everything from here */
    T_BAD,   /* an open [ or a \ at the end: such a pattern matches nothing */
} TokenKind;

typedef struct {
    TokenKind kind;
    char c;
    const char *set; /* between the brackets */
    size_t set_len;
} Token;

/* The [set] at p[0..n): its length, or 0 if it is not closed. */
static size_t set_length(const char *p, size_t n)
{
    size_t i = 1;
    if (i < n && (p[i] == '!' || p[i] == '^'))
        i++;
    if (i < n && p[i] == ']') /* first in the set: an ordinary character */
        i++;
    while (i < n && p[i] != ']') {
        if (p[i] == '[' && i + 1 < n && p[i + 1] == ':') { /* [:alpha:] */
            const char *end = memchr(p + i + 2, ']', n - i - 2);
            if (end && end[-1] == ':' && end - p > (long)i + 2)
                i = (size_t)(end - p);
        } else if (p[i] == '\\') {
            i++;
        }
        i++;
    }
    return i < n ? i + 1 : 0;
}

/* Read the token at p[i]; returns how long it is. */
static size_t next_token(const char *p, size_t n, size_t i, Token *t)
{
    size_t run = 0;
    *t = (Token){ .kind = T_CHAR, .c = p[i] };
    if (p[i] == '\\') {
        t->kind = i + 1 < n ? T_CHAR : T_BAD;
        t->c = i + 1 < n ? p[i + 1] : 0;
        return 2;
    }
    if (p[i] == '?') {
        t->kind = T_ONE;
    } else if (p[i] == '[') {
        size_t len = set_length(p + i, n - i);
        t->kind = len ? T_SET : T_BAD;
        t->set = p + i + 1;
        t->set_len = len ? len - 2 : 0;
        return len ? len : 1;
    } else if (p[i] == '*') {
        while (i + run < n && p[i + run] == '*')
            run++;
        int whole = run > 1 && (i == 0 || p[i - 1] == '/');
        t->kind = whole && i + run == n ? T_ALL : whole && p[i + run] == '/' ? T_DIRS : T_STAR;
        return run + (t->kind == T_DIRS);
    }
    return 1;
}

static int in_class(const char *name, size_t len, unsigned char c)
{
    static const struct {
        const char *name;
        int (*has)(int);
    } classes[] = {
        { "alpha", isalpha }, { "digit", isdigit }, { "alnum", isalnum }, { "upper", isupper },
        { "lower", islower }, { "space", isspace }, { "punct", ispunct }, { "xdigit", isxdigit },
        { "blank", isblank }, { "cntrl", iscntrl }, { "graph", isgraph }, { "print", isprint },
    };
    for (size_t i = 0; i < sizeof classes / sizeof classes[0]; i++)
        if (strlen(classes[i].name) == len && memcmp(classes[i].name, name, len) == 0)
            return classes[i].has(c) != 0;
    return 0;
}

static int set_has(const char *s, size_t n, unsigned char c)
{
    size_t i = 0;
    int negate = n && (s[0] == '!' || s[0] == '^'), found = 0;
    for (i += (size_t)negate; i < n; i++) {
        if (s[i] == '[' && i + 1 < n && s[i + 1] == ':') {
            const char *end = memchr(s + i + 2, ']', n - i - 2);
            if (end && end[-1] == ':' && end - s > (long)i + 2) {
                found |= in_class(s + i + 2, (size_t)(end - s) - i - 3, c);
                i = (size_t)(end - s);
                continue;
            }
        }
        i += s[i] == '\\' && i + 1 < n;
        unsigned char from = (unsigned char)s[i], to = from;
        if (i + 2 < n && s[i + 1] == '-') {
            i += 2;
            i += s[i] == '\\' && i + 1 < n;
            to = (unsigned char)s[i];
        }
        found |= c >= from && c <= to;
    }
    return found != negate;
}

static int takes(const Token *t, char c)
{
    return t->kind == T_CHAR ? c == t->c
           : c != '/' && (t->kind == T_ONE || set_has(t->set, t->set_len, (unsigned char)c));
}

/* Where in s can the pattern be after each token? `at[i]` says whether it
 * can be at i; only [lo, hi] is in use. No backtracking, so no pattern from
 * a downloaded project can make this slow. */
int ai_glob(const char *pat, size_t plen, const char *s, size_t n)
{
    unsigned char at[TEXT_MAX + 1];
    size_t lo = 0, hi = 0;
    if (n > TEXT_MAX)
        return 0;
    memset(at, 0, n + 1);
    at[0] = 1;
    for (size_t p = 0; p < plen;) {
        Token t;
        p += next_token(pat, plen, p, &t);
        if (t.kind == T_BAD)
            return 0;
        if (t.kind == T_ALL)
            return 1;
        if (t.kind == T_STAR || t.kind == T_DIRS) {
            for (size_t i = lo + 1; i <= n; i++)
                at[i] |= t.kind == T_STAR ? at[i - 1] && s[i - 1] != '/' : s[i - 1] == '/';
            hi = n;
        } else {
            hi = hi < n ? hi + 1 : n;
            for (size_t i = hi; i > lo; i--)
                at[i] = at[i - 1] && takes(&t, s[i - 1]);
            at[lo] = 0;
        }
        while (lo < hi && !at[lo])
            lo++;
        while (hi > lo && !at[hi])
            hi--;
        if (!at[lo])
            return 0;
    }
    return at[n];
}

/* The last name in path[0..len). */
static const char *last_name(const char *path, size_t len)
{
    while (len && path[len - 1] != '/')
        len--;
    return path + len;
}

int ai_glob_path(const char *glob, const char *path)
{
    size_t n = strlen(glob), len = strlen(path);
    if (n >= 2 && glob[0] == '.' && glob[1] == '/') {
        glob += 2;
        n -= 2;
    }
    while (n && glob[n - 1] == '/')
        n--;
    if (n == 0 || (n == 1 && glob[0] == '.'))
        return 1;
    int whole = memchr(glob, '/', n) != NULL;
    for (size_t i = 1; i <= len; i++) { /* the file, or a folder it is in */
        if (i < len && path[i] != '/')
            continue;
        const char *name = whole ? path : last_name(path, i);
        if (ai_glob(glob, n, name, (size_t)(path + i - name)))
            return 1;
    }
    return 0;
}

/* ---- files of patterns ------------------------------------------------------------------ */

/* Without the blanks at its end, unless they are escaped. */
static size_t trimmed(const char *s, size_t len)
{
    size_t end = 0;
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '\\' && i + 1 < len)
            i++;
        else if (s[i] == ' ')
            continue;
        end = i + 1;
    }
    return end;
}

static int add_line(AiIgnore *ig, const char *base, const char *file, const char *s, size_t len)
{
    AiIgnoreRule r = { .file = file };
    len = trimmed(s, len - (len && s[len - 1] == '\r'));
    size_t end = len;
    r.negate = len && s[0] == '!';
    r.at = r.negate;
    if (end > r.at && s[end - 1] == '/') {
        r.dir_only = 1;
        end--;
    }
    r.anchored = end > r.at && memchr(s + r.at, '/', end - r.at) != NULL;
    r.at += end > r.at && s[r.at] == '/';
    if (end <= r.at || s[0] == '#')
        return 0;
    r.len = end - r.at;
    if (ig->n == ig->cap) {
        size_t cap = ig->cap ? ig->cap * 2 : 16;
        AiIgnoreRule *p = realloc(ig->rules, cap * sizeof *p);
        if (!p)
            return -1;
        ig->rules = p;
        ig->cap = cap;
    }
    r.line = strndup(s, len);
    r.base = strdup(base);
    if (!r.line || !r.base) {
        free(r.line);
        free(r.base);
        return -1;
    }
    ig->rules[ig->n++] = r;
    return 0;
}

int ai_ignore_add(AiIgnore *ig, const char *base, const char *file, const char *text, size_t len)
{
    if (len >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) { /* a byte order mark */
        text += 3;
        len -= 3;
    }
    for (size_t i = 0; i < len;) {
        const char *nl = memchr(text + i, '\n', len - i);
        size_t end = nl ? (size_t)(nl - text) : len;
        if (add_line(ig, base, file, text + i, end - i) < 0)
            return -1;
        i = end + 1;
    }
    return 0;
}

static int matches(const AiIgnoreRule *r, const char *path, size_t len, int is_dir)
{
    size_t base = strlen(r->base);
    if ((r->dir_only && !is_dir) || len <= base || memcmp(path, r->base, base) != 0)
        return 0;
    const char *from = r->anchored ? path + base : last_name(path, len);
    return ai_glob(r->line + r->at, r->len, from, (size_t)(path + len - from));
}

const AiIgnoreRule *ai_ignore_match(const AiIgnore *ig, const char *path, size_t len, int is_dir)
{
    for (size_t i = ig->n; i-- > 0;)
        if (matches(&ig->rules[i], path, len, is_dir))
            return &ig->rules[i];
    return NULL;
}

void ai_ignore_truncate(AiIgnore *ig, size_t n)
{
    while (ig->n > n) {
        ig->n--;
        free(ig->rules[ig->n].line);
        free(ig->rules[ig->n].base);
    }
}

void ai_ignore_free(AiIgnore *ig)
{
    ai_ignore_truncate(ig, 0);
    free(ig->rules);
    *ig = (AiIgnore){ 0 };
}
