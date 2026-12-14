/* lookup.h — C lookups: man pages (K), go-to-definition (gd), :funcs.
 *
 * The matchers are pure string functions; lookup_man() and lookup_find_def()
 * do the I/O (running `man` through runner.c, scanning files). Heuristics
 * are line-based and deliberately simple: they find typical C definitions
 * (function bodies at column 0, struct/enum/union, typedefs, #define).
 */
#ifndef SOAP_LOOKUP_H
#define SOAP_LOOKUP_H

#include <stddef.h>

#include "buffer.h"

/* Copy the C identifier under the cursor column into out. 1 if found. */
int lookup_word_at(const Line *l, size_t col, char *out, size_t cap);

/* Remove man/groff overstrikes ("a\ba" bold, "_\ba" underline) and SGR escapes
 * in place. Returns the new length. */
size_t lookup_strip_overstrike(char *s, size_t len);

/* Run `man 3 word`, then `man 2 word`, then `man word`. On success *text is
 * the cleaned page (malloc'd; caller frees). Returns 0 or -1. */
int lookup_man(const char *word, int width, char **text, size_t *len);

/* Is this line a C function definition? Puts its name in `name`. */
int lookup_func_name(const char *line, size_t len, char *name, size_t cap);

/* Does this line define `name` (function, struct/union/enum, typedef,
 * #define)? If so, *col is where the name starts. */
int lookup_def_col(const char *line, size_t len, const char *name, size_t *col);

/* Search `first` (may be NULL), then every .c/.h under `root`, for a
 * definition of name. *path is malloc'd (caller frees); row/col 0-based. */
int lookup_find_def(const char *root, const char *first, const char *name, char **path,
                    size_t *row, size_t *col);

/* ":funcs" listing for a buffer: "  12  int main(void)" per function,
 * malloc'd; caller frees. *count is the number of functions found. */
char *lookup_funcs_text(const Buffer *b, size_t *len, size_t *count);

#endif
