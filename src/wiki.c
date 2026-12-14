/* wiki.c — build the text of :wiki tabs from the compiled-in pages (see
 * wiki.h). Pure: reads the pages, the action/command tables and the live
 * keys; returns strings.
 */
#include "wiki.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "commands.h"
#include "keymap.h"

#define MAX_HITS 300
#define MAX_WORDS 8

/* Growable string; `oom` makes every later append a no-op. */
typedef struct {
    char *s;
    size_t len, cap;
    int oom;
} Str;

static void putf(Str *o, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (o->oom || n < 0)
        return;
    if (o->len + (size_t)n + 1 > o->cap) {
        size_t cap = o->cap ? o->cap : 4096;
        while (cap < o->len + (size_t)n + 1)
            cap *= 2;
        char *p = realloc(o->s, cap);
        if (!p) {
            o->oom = 1;
            return;
        }
        o->s = p;
        o->cap = cap;
    }
    va_start(ap, fmt);
    vsnprintf(o->s + o->len, o->cap - o->len, fmt, ap);
    va_end(ap);
    o->len += (size_t)n;
}

static char *finish(Str *o, size_t *len)
{
    if (o->oom || !o->s) {
        free(o->s);
        return NULL;
    }
    *len = o->len;
    return o->s; /* ownership passes to the caller */
}

const WikiPage *wiki_find(const char *name)
{
    for (size_t i = 0; i < wiki_npages; i++)
        if (strcmp(wiki_pages[i].name, name) == 0)
            return &wiki_pages[i];
    return NULL;
}

/* "Title — summary" from the page's "# ..." first line. */
static const char *title(const WikiPage *p)
{
    const char *t = p->lines[0] ? p->lines[0] : "";
    while (*t == '#' || *t == ' ')
        t++;
    return t;
}

/* The part of the title after " — ", or the whole title. */
static const char *summary(const WikiPage *p)
{
    const char *t = title(p), *dash = strstr(t, " \xe2\x80\x94 ");
    return dash ? dash + 5 : t;
}

char *wiki_index_text(size_t *len)
{
    Str o = { 0 };
    putf(&o, "# soap wiki \xe2\x80\x94 offline help for using and changing soap\n"
             "Enter opens a page  \xc2\xb7  :wiki WORDS searches  \xc2\xb7  q goes back, then closes\n\n");
    for (size_t i = 0; i < wiki_npages; i++)
        putf(&o, "  %-14s %s\n", wiki_pages[i].name, summary(&wiki_pages[i]));
    putf(&o, "\nNew here? Open `:wiki start`. To add a page: `:wiki wiki`.\n");
    return finish(&o, len);
}

static const char *const mode_label[KM_COUNT] = { "NORMAL", "INSERT", "VISUAL", "SIDEBAR",
                                                  "TERMINAL" };

/* {{keys}}: every action of every mode with the keys bound right now. */
static void keys_table(const SoapEditor *ed, Str *o)
{
    const KeySchema *s = keymap_schema();
    for (int m = 0; m < KM_COUNT; m++) {
        putf(o, "%s  (section [%s] in keys.conf)\n", mode_label[m], keyconf_mode_name(m));
        for (size_t a = 0; a < s->nactions; a++) {
            char keys[128];
            if (!(s->actions[a].modes & KM_BIT(m)))
                continue;
            if (keymap_keys_for(ed, m, s->actions[a].name, " ", keys, sizeof keys) < 0)
                snprintf(keys, sizeof keys, "(none)");
            putf(o, "  %-16s = %-14s %s\n", s->actions[a].name, keys, s->actions[a].help);
        }
        putf(o, "\n");
    }
}

/* {{commands}}: the ':' command table. */
static void command_table(Str *o)
{
    size_t n;
    const Command *c = commands_table(&n);
    for (size_t i = 0; i < n; i++)
        putf(o, "  :%-12s %s\n", c[i].name, c[i].help);
}

char *wiki_page_text(const SoapEditor *ed, const WikiPage *p, size_t *len)
{
    Str o = { 0 };
    for (size_t i = 0; p->lines[i]; i++) {
        if (!p->lines[i + 1] && !p->lines[i][0])
            break; /* the empty "line" after the file's final newline */
        if (strcmp(p->lines[i], "{{keys}}") == 0)
            keys_table(ed, &o);
        else if (strcmp(p->lines[i], "{{commands}}") == 0)
            command_table(&o);
        else
            putf(&o, "%s\n", p->lines[i]);
    }
    return finish(&o, len);
}

/* ---- search ------------------------------------------------------------------------- */

/* Case-insensitive: does s[0..n) contain `word`? */
static int contains(const char *s, size_t n, const char *word)
{
    size_t w = strlen(word);
    for (size_t i = 0; i + w <= n; i++) {
        size_t k = 0;
        while (k < w && tolower((unsigned char)s[i + k]) == tolower((unsigned char)word[k]))
            k++;
        if (k == w)
            return 1;
    }
    return 0;
}

static int matches(const char *s, size_t n, char *const *words, size_t nwords)
{
    for (size_t i = 0; i < nwords; i++)
        if (!contains(s, n, words[i]))
            return 0;
    return 1;
}

/* Lines of one page that match, as "  name:ROW  text". */
static void search_page(const SoapEditor *ed, const WikiPage *p, char *const *words,
                        size_t nwords, Str *o, size_t *hits)
{
    size_t len;
    char *text = wiki_page_text(ed, p, &len); /* owned here */
    if (!text) {
        o->oom = 1;
        return;
    }
    size_t row = 0;
    for (char *l = text; *l && *hits < MAX_HITS; row++) {
        char *nl = strchr(l, '\n');
        size_t n = nl ? (size_t)(nl - l) : strlen(l);
        if (matches(l, n, words, nwords)) {
            char at[80];
            snprintf(at, sizeof at, "%s:%zu", p->name, row + 1);
            size_t skip = strspn(l, " ");
            putf(o, "  %-18s %.*s\n", at, (int)(n - skip > 100 ? 100 : n - skip), l + skip);
            (*hits)++;
        }
        l = nl ? nl + 1 : l + n;
    }
    free(text);
}

char *wiki_search_text(const SoapEditor *ed, const char *query, size_t *len, size_t *hits)
{
    char buf[256], *words[MAX_WORDS];
    size_t nwords = 0;
    snprintf(buf, sizeof buf, "%s", query);
    for (char *w = strtok(buf, " \t"); w && nwords < MAX_WORDS; w = strtok(NULL, " \t"))
        words[nwords++] = w;
    Str o = { 0 };
    *hits = 0;
    putf(&o, "# wiki search: %s\nEnter opens a result  \xc2\xb7  q goes back\n\n",
         query);
    putf(&o, "## Pages\n");
    for (size_t i = 0; i < wiki_npages && nwords; i++) {
        const WikiPage *p = &wiki_pages[i];
        char head[512];
        snprintf(head, sizeof head, "%s %s", p->name, title(p));
        if (matches(head, strlen(head), words, nwords)) {
            putf(&o, "  %-18s %s\n", p->name, summary(p));
            (*hits)++;
        }
    }
    putf(&o, "\n## Lines\n");
    for (size_t i = 0; i < wiki_npages && nwords; i++)
        search_page(ed, &wiki_pages[i], words, nwords, &o, hits);
    return finish(&o, len);
}

/* ---- links -------------------------------------------------------------------------- */

static const WikiPage *find_n(const char *name, size_t n)
{
    char buf[64];
    if (n == 0 || n >= sizeof buf)
        return NULL;
    memcpy(buf, name, n);
    buf[n] = '\0';
    return wiki_find(buf);
}

static size_t name_len(const char *s, size_t n)
{
    size_t i = 0;
    while (i < n && (islower((unsigned char)s[i]) || isdigit((unsigned char)s[i]) ||
                     s[i] == '-' || s[i] == '_'))
        i++;
    return i;
}

/* The first ":wiki name" mention of a page on the line. */
static const WikiPage *mention(const char *line, size_t len)
{
    for (size_t i = 0; i + 6 <= len; i++)
        if (memcmp(line + i, ":wiki ", 6) == 0) {
            const char *s = line + i + 6;
            const WikiPage *p = find_n(s, name_len(s, len - i - 6));
            if (p)
                return p;
        }
    return NULL;
}

const WikiPage *wiki_link(const char *line, size_t len, int is_list, size_t *row)
{
    *row = 0;
    if (!is_list || len < 3 || line[0] != ' ' || line[1] != ' ' || line[2] == ' ')
        return mention(line, len);
    size_t i = 2;
    while (i < len && line[i] == ' ')
        i++;
    size_t n = name_len(line + i, len - i);
    const WikiPage *p = find_n(line + i, n);
    size_t r = 0;
    for (size_t k = i + n + 1; p && i + n < len && line[i + n] == ':' && k < len &&
                               isdigit((unsigned char)line[k]) && r < 1000000; k++)
        r = r * 10 + (size_t)(line[k] - '0');
    *row = r ? r - 1 : 0;
    return p ? p : mention(line, len);
}
