/* grep.h — what :grep and gr look for, and finding it in a text. Pure.
 *
 * The text is literal (no regex). :grep ignores case unless the text has a
 * capital, like '/'; gr wants the whole word, exactly.
 */
#ifndef SOAP_GREP_H
#define SOAP_GREP_H

#include <stddef.h>
#include <stdint.h>

#include "ai_strbuf.h"
#include "buffer.h"

#define GREP_TEXT_MAX 256
#define GREP_NONE SIZE_MAX

typedef struct GrepQuery {
    char pat[GREP_TEXT_MAX];
    char files[GREP_TEXT_MAX];  /* patterns separated by spaces; "" = every file */
    size_t len;                 /* of pat, 1..255 */
    int word;                   /* only as a whole word */
    unsigned long id;           /* which search this is (editor_grep.c) */
    unsigned char fold[256];    /* a byte as it is compared */
    unsigned char skip[256];    /* how far to go on after this byte */
} GrepQuery;

/* ":grep" arguments: "text" or "text -- *.c src/". 0, or -1 if there is no
 * text. A final " --" alone lets the text itself contain " -- ". */
int grep_parse(GrepQuery *q, const char *args);
int grep_word(GrepQuery *q, const char *word);       /* gr; -1 if it is too long */

/* Where the first match in s[from..n) starts, or GREP_NONE. */
size_t grep_find(const GrepQuery *q, const char *s, size_t n, size_t from);
int grep_wants_file(const GrepQuery *q, const char *path);

/* The word under the cursor: letters, digits, _ and anything not ASCII. */
int grep_word_at(const Line *l, size_t col, char *out, size_t cap);

/* Add a file's heading and matching lines to a results list ("name  (2)",
 * then "    12  the line"). Returns how many lines match; lists at most
 * `most`. The text must have no NUL bytes. */
size_t grep_text(const GrepQuery *q, const char *name, const char *s, size_t n, size_t most,
                 AiStrBuf *out);
/* A line of that list: is it a match? Then *line is its number in the file,
 * and the file's text starts at the returned index; else GREP_NONE. */
size_t grep_row(const char *s, size_t n, size_t *line);
/* mask[i] = 1 on the matches in a line of the list; the rest is left alone. */
void grep_mark_row(const GrepQuery *q, const char *s, size_t n, unsigned char *mask);

#endif
