/* syntax.h — table-driven syntax highlighting.
 *
 * A SyntaxDef is pure data (file patterns, word lists, comment markers).
 * syntax_tokenize_line() turns one line into a token type per byte and is
 * pure, so it is unit-tested directly. Multi-line block comments are tracked
 * with one byte of state per line (Line.in_comment), recomputed lazily from
 * the first edited row by syntax_update().
 */
#ifndef SOAP_SYNTAX_H
#define SOAP_SYNTAX_H

#include "buffer.h"

typedef enum {
    TOK_NORMAL,
    TOK_KEYWORD,
    TOK_TYPE,
    TOK_STRING,
    TOK_NUMBER,
    TOK_COMMENT,
    TOK_PREPROC,
    TOK_HEADING,  /* Markdown */
    TOK_LINK,
    TOK_CODE,
    TOK_ADD,      /* diffs */
    TOK_DEL,
    TOK_BOLD,     /* Markdown again */
    TOK_ITALIC,
    TOK_QUOTE,
    TOK_COUNT
} TokType;

typedef struct SyntaxDef {
    const char *name;
    const char *const *match;     /* ".c" = extension, "Makefile" = basename */
    const char *const *keywords;  /* NULL-terminated */
    const char *const *types;     /* NULL-terminated; C also treats *_t as a type */
    const char *line_comment;     /* "//" or "#" (a '#' must start a word) */
    const char *block_open;       /* "/" "*" pair, or NULL */
    const char *block_close;
    int c_preproc;                /* lines starting with '#' are preprocessor */
    const char *const *multi;     /* delimiters of strings that span lines, or NULL */
    int decorators;               /* @name is coloured */
    int key_strings;              /* a string before ':' is a key (JSON) */
    int rules;                    /* SYN_*: whole-line rules instead of the above */
} SyntaxDef;

enum { SYN_MD_FILE = 1, SYN_MD_WIKI_LIST = 2, SYN_DIFF = 3, SYN_MD_WIKI = 4, SYN_MD_CHAT = 5,
       SYN_RESULTS = 6 };
#define SYNTAX_LANGS_MAX 14

const SyntaxDef *syntax_for_path(const char *path);
const SyntaxDef *syntax_named(const char *name);   /* "markdown", "chat", ... */
const SyntaxDef *syntax_at(size_t i);              /* the i-th language, or NULL */
long syntax_fence_language(const char *info, size_t len); /* ```js -> its index, or -1 */

/* Text to read, whose long lines wrap at words: Markdown and the wiki. */
static inline int syntax_is_prose(const SyntaxDef *d)
{
    return d && d->rules && d->rules != SYN_DIFF && d->rules != SYN_RESULTS;
}

/* syntax_md.c: one Markdown line. `state` is carried from line to line like
 * in_comment: lists, tables and ``` blocks (with the code inside them). */
int syntax_md_line(const SyntaxDef *d, const char *s, size_t len, int state,
                   unsigned char *out);

/* Classify s[0..len) into out[0..len) (out may be NULL to only track state).
 * `in_comment` is the state at line start; returns the state at line end. */
int syntax_tokenize_line(const SyntaxDef *d, const char *s, size_t len, int in_comment,
                         unsigned char *out);

/* Make lines[0..upto] carry a valid in_comment for b->syntax. */
void syntax_update(Buffer *b, size_t upto);

#endif
