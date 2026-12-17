/* ai_shell.c — read a command line as sh would, as far as it is checked.
 * See ai_shell.h. */
#include "ai_shell.h"

#include <stdlib.h>
#include <string.h>

#include "ai_policy.h" /* AI_CMD_MAX */
#include "ai_strbuf.h"

/* ---- characters that are refused anywhere ------------------------------------------------ */

/* Characters that change or hide what the user sees in the approval bar. */
static int is_hidden(unsigned long cp)
{
    static const struct {
        unsigned long from, to;
    } list[] = {
        { 0x80, 0x9F }, { 0xAD, 0xAD }, { 0x61C, 0x61C }, { 0x115F, 0x1160 },
        { 0x180B, 0x180F }, { 0x200B, 0x200F }, { 0x2028, 0x202E }, { 0x2060, 0x206F },
        { 0x3164, 0x3164 }, { 0xFE00, 0xFE0F }, { 0xFEFF, 0xFEFF }, { 0xFFA0, 0xFFA0 },
        { 0xFFF9, 0xFFFB }, { 0xE0000, 0xE0FFF },
    };
    for (size_t i = 0; i < sizeof list / sizeof list[0]; i++)
        if (cp >= list[i].from && cp <= list[i].to)
            return 1;
    return 0;
}

/* Asked about the raw text, so quotes and backslashes make no difference. */
static const char *bad_text(const char *s, size_t len)
{
    if (len > AI_CMD_MAX)
        return "the command is too long";
    for (size_t i = 0; i < len;) {
        unsigned char c = (unsigned char)s[i];
        unsigned long cp;
        if ((c < 32 && c != '\n' && c != '\t') || c == 127)
            return "the command has a control character in it";
        size_t n = ai_utf8_decode(s + i, len - i, &cp);
        if (!n || is_hidden(cp))
            return "the command has a character that cannot be shown";
        i += n;
    }
    return NULL;
}

/* ---- the reader ---------------------------------------------------------------------------- */

typedef struct {
    AiShell *sh;
    const char *s;
    size_t len, i;
    AiStrBuf word;   /* the word so far */
    int started;     /* there is a word, maybe "" */
    int globbed;
    int redir;       /* 0, or the next word is a file: '<' or '>' */
    const char *why;
} Reader;

static AiShellSeg *seg(Reader *r) { return &r->sh->segs[r->sh->n]; }

static void odd(Reader *r, const char *what)
{
    if (!r->sh->odd)
        r->sh->odd = what;
}

static int add_word(Reader *r)
{
    AiShellSeg *g = seg(r);
    char *w = malloc(r->word.len + 1);
    char **words = realloc(g->words, (g->nwords + 2) * sizeof *words);
    if (words)
        g->words = words;
    unsigned char *gl = realloc(g->globbed, g->nwords + 1);
    if (gl)
        g->globbed = gl;
    if (!w || !words || !gl || r->word.oom) {
        free(w);
        r->why = "out of memory";
        return -1;
    }
    memcpy(w, ai_strbuf_str(&r->word), r->word.len + 1);
    g->globbed[g->nwords] = (unsigned char)r->globbed;
    g->words[g->nwords++] = w;
    g->words[g->nwords] = NULL;
    return 0;
}

/* The word is complete: an argument, or the file of a redirection. */
static int end_word(Reader *r)
{
    if (!r->started)
        return 0;
    int rc = 0;
    if (r->redir) {
        AiShellSeg *g = seg(r);
        AiShellRedir *d = &g->redirs[g->nredirs - 1];
        if (r->globbed)
            odd(r, "a pattern after > or <");
        d->target = malloc(r->word.len + 1);
        if (d->target)
            memcpy(d->target, ai_strbuf_str(&r->word), r->word.len + 1);
        else
            r->why = "out of memory", rc = -1;
        r->redir = 0;
    } else {
        rc = add_word(r);
    }
    ai_strbuf_clear(&r->word);
    r->started = r->globbed = 0;
    return rc;
}

/* The segment is complete; the next one comes after `join`. */
static int end_seg(Reader *r, AiShellJoin join, int newline)
{
    if (end_word(r) < 0)
        return -1;
    AiShellSeg *g = seg(r);
    if (r->redir) {
        r->why = "a redirection has no file";
        return -1;
    }
    if (!g->nwords) {
        if (g->nredirs) {
            r->why = "a redirection has no command";
            return -1;
        }
        if (g->join == AI_SH_AND || g->join == AI_SH_OR || g->join == AI_SH_PIPE ||
            (join != AI_SH_SEQ && join != AI_SH_START) || (join == AI_SH_SEQ && !newline)) {
            r->why = "an operator has no command on one side";
            return -1;
        }
        return 0; /* blank lines, or a ; at the end */
    }
    if (r->sh->n + 1 == AI_SHELL_SEGS) {
        r->why = "the command has too many parts";
        return -1;
    }
    r->sh->segs[++r->sh->n].join = join;
    return 0;
}

static int is_name(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_';
}

/* A $ in a word or in double quotes. */
static void dollar(Reader *r)
{
    char next = r->i + 1 < r->len ? r->s[r->i + 1] : '\0';
    if (next == '(')
        odd(r, "$( )");
    else if (is_name(next) || (next && strchr("{@*#?$!-", next)))
        odd(r, "a variable");
    ai_strbuf_add(&r->word, "$", 1);
    r->started = 1;
}

static int quoted(Reader *r, char q)
{
    r->started = 1;
    for (r->i++; r->i < r->len && r->s[r->i] != q; r->i++) {
        char c = r->s[r->i];
        if (q == '"' && c == '\\' && r->i + 1 < r->len) {
            char next = r->s[r->i + 1];
            if (next == '\n')
                odd(r, "a backslash at the end of a line");
            if (strchr("$`\"\\", next))
                c = r->s[++r->i]; /* else the backslash stays */
        } else if (q == '"' && c == '$') {
            dollar(r);
            continue;
        } else if (q == '"' && c == '`') {
            odd(r, "backquotes");
        }
        ai_strbuf_add(&r->word, &c, 1);
    }
    if (r->i == r->len) {
        r->why = "a quote is not closed";
        return -1;
    }
    return 0;
}

/* After 2>&1 or <&0: only a number or - can follow. */
static int duplicate(Reader *r)
{
    size_t from = ++r->i;
    while (r->i < r->len && ((r->s[r->i] >= '0' && r->s[r->i] <= '9') || r->s[r->i] == '-'))
        r->i++;
    if (r->i == from || (r->i < r->len && !strchr(" \t\n;&|<>", r->s[r->i])))
        odd(r, ">& with a file");
    r->i--;
    seg(r)->nredirs--; /* it opens no file */
    return 0;
}

static int redirect(Reader *r, char c)
{
    AiShellSeg *g = seg(r);
    const char *w = ai_strbuf_str(&r->word);
    int fd = r->started && r->word.len && w[strspn(w, "0123456789")] == '\0' && !r->globbed;
    if (fd) { /* 2> : the number belongs to it */
        ai_strbuf_clear(&r->word);
        r->started = 0;
    } else if (end_word(r) < 0) {
        return -1;
    }
    if (r->redir || g->nredirs == AI_SHELL_REDIRS) {
        r->why = r->redir ? "a redirection has no file" : "the command has too many redirections";
        return -1;
    }
    char next = r->i + 1 < r->len ? r->s[r->i + 1] : '\0';
    g->redirs[g->nredirs++] = (AiShellRedir){ .writes = c == '>' };
    if (next == '&') {
        r->i++;
        return duplicate(r);
    }
    if (c == '<' && (next == '<' || next == '>'))
        odd(r, next == '<' ? "a here-document" : "<>");
    if ((c == '>' && (next == '>' || next == '|')) || (c == '<' && (next == '<' || next == '>')))
        r->i++;
    r->redir = c;
    return 0;
}

/* Outside quotes. 1 = the character was an operator, 0 = part of a word. */
static int operator(Reader *r, char c)
{
    char next = r->i + 1 < r->len ? r->s[r->i + 1] : '\0';
    switch (c) {
    case ' ': case '\t':
        return end_word(r) < 0 ? -1 : 1;
    case '\n': case ';':
        return end_seg(r, AI_SH_SEQ, c == '\n') < 0 ? -1 : 1;
    case '&':
        if (next != '&') {
            odd(r, "&");
            return 0;
        }
        r->i++;
        return end_seg(r, AI_SH_AND, 0) < 0 ? -1 : 1;
    case '|':
        if (next == '&')
            odd(r, "|&");
        r->i += next == '|';
        return end_seg(r, next == '|' ? AI_SH_OR : AI_SH_PIPE, 0) < 0 ? -1 : 1;
    case '<': case '>':
        return redirect(r, c) < 0 ? -1 : 1;
    case '(': case ')':
        odd(r, "( )");
        return 0;
    case '`':
        odd(r, "backquotes");
        return 0;
    case '#':
        if (!r->started)
            odd(r, "a # comment");
        return 0;
    default:
        return 0;
    }
}

static int one_char(Reader *r)
{
    char c = r->s[r->i];
    int op = operator(r, c);
    if (op)
        return op < 0 ? -1 : 0;
    if (c == '\'' || c == '"')
        return quoted(r, c);
    if (c == '$') {
        dollar(r);
        return 0;
    }
    if (c == '\\') {
        if (r->i + 1 == r->len) {
            r->why = "the command ends with a backslash";
            return -1;
        }
        c = r->s[++r->i];
        if (c == '\n')
            odd(r, "a backslash at the end of a line");
    } else if (c == '*' || c == '?' || c == '[') {
        r->globbed = 1;
    }
    ai_strbuf_add(&r->word, &c, 1);
    r->started = 1;
    return 0;
}

int ai_shell_parse(AiShell *sh, const char *cmd, size_t len, const char **why)
{
    Reader r = { .sh = sh, .s = cmd, .len = len };
    memset(sh, 0, sizeof *sh);
    r.why = bad_text(cmd, len);
    while (!r.why && r.i < len && one_char(&r) == 0)
        r.i++;
    if (!r.why)
        end_seg(&r, AI_SH_START, 1);
    ai_strbuf_free(&r.word);
    if (!r.why && sh->n == 0)
        r.why = "the command is empty";
    if (r.why) {
        ai_shell_free(sh);
        *why = r.why;
        return -1;
    }
    return 0;
}

void ai_shell_free(AiShell *sh)
{
    for (size_t i = 0; i <= sh->n && i < AI_SHELL_SEGS; i++) {
        AiShellSeg *g = &sh->segs[i];
        for (size_t k = 0; k < g->nwords; k++)
            free(g->words[k]);
        for (size_t k = 0; k < g->nredirs; k++)
            free(g->redirs[k].target);
        free(g->words);
        free(g->globbed);
    }
    memset(sh, 0, sizeof *sh);
}

int ai_shell_primary(const AiShell *sh, size_t i)
{
    return sh->segs[i].join != AI_SH_PIPE;
}
