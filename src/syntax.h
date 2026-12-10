/* syntax.h — table-driven syntax highlighting.
 *
 * A SyntaxDef is pure data (file patterns, word lists, comment markers).
 * syntax_tokenize_line() turns one line into a token type per byte and is
 * pure, so it is unit-tested directly. Multi-line block comments are tracked
 * with one byte of state per line (Line.in_comment), recomputed lazily from
 * the first edited row by syntax_update().
 */
#ifndef TRIM_SYNTAX_H
#define TRIM_SYNTAX_H

#include "buffer.h"

typedef enum {
    TOK_NORMAL,
    TOK_KEYWORD,
    TOK_TYPE,
    TOK_STRING,
    TOK_NUMBER,
    TOK_COMMENT,
    TOK_PREPROC,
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
} SyntaxDef;

const SyntaxDef *syntax_for_path(const char *path);

/* Classify s[0..len) into out[0..len) (out may be NULL to only track state).
 * `in_comment` is the state at line start; returns the state at line end. */
int syntax_tokenize_line(const SyntaxDef *d, const char *s, size_t len, int in_comment,
                         unsigned char *out);

/* Make lines[0..upto] carry a valid in_comment for b->syntax. */
void syntax_update(Buffer *b, size_t upto);

#endif
