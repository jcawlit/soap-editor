/* ai_diff.h — two texts as hunks, hunks as a unified diff, and back.
 *
 * A hunk says: these lines of the old text become those of the new one. It
 * has up to 3 unchanged lines on each side, as in `diff -u`. Nothing but the
 * diff's text remembers where a hunk is on screen: ai_diff_next() reads it.
 * Every line of a text ends with \n (ai_text_whole() adds the last one), and an
 * empty text is "". Lines of the diff that start with \ are notes. Pure.
 */
#ifndef SOAP_AI_DIFF_H
#define SOAP_AI_DIFF_H

#include "ai_strbuf.h"

#define AI_DIFF_CONTEXT 3

/* Add the last \n if it is missing: 1 if it was. */
int ai_text_whole(AiStrBuf *text);

typedef struct {
    size_t old_at, old_n; /* lines, from 0 */
    size_t new_at, new_n;
} AiHunk;

typedef struct {
    AiHunk *h; /* owned, first line first; the ranges do not overlap */
    size_t n, cap;
    int oom;
} AiHunks;

int ai_diff_hunks(const AiStrBuf *from, const AiStrBuf *to, AiHunks *out); /* 0 or -1 */
void ai_hunks_free(AiHunks *hs);

/* `from` with some of its hunks applied: h[0..n), in order. Taking a hunk out
 * of `to` is the same with the texts and ai_hunk_reversed(). */
void ai_diff_apply(const AiStrBuf *from, const AiStrBuf *to, const AiHunk *h, size_t n,
                   AiStrBuf *out);
/* One hunk of two texts as they are in their files: the last \n, which a hunk
 * cannot show, goes with the hunk that has the last line. */
void ai_diff_apply_one(const AiStrBuf *from, const AiStrBuf *to, AiHunk h, AiStrBuf *out);
AiHunk ai_hunk_reversed(AiHunk h);
/* Lines at..at+n of a text: where they start, their length in *len. */
const char *ai_text_lines(const AiStrBuf *text, size_t at, size_t n, size_t *len);

/* One file's part of a diff: "--- a/path", "+++ b/path", the hunks. */
void ai_diff_text(const char *path, int is_new, const AiStrBuf *from, const AiStrBuf *to,
                  const AiHunks *hs, AiStrBuf *out);

/* The same for a model, with line numbers instead of the header: "- 21 | old". */
int ai_diff_numbered(const AiStrBuf *from, const AiStrBuf *to, AiStrBuf *out); /* 0 or -1 */

/* A hunk found in a diff's text. */
typedef struct {
    const char *path; /* in the text, not NUL-terminated */
    size_t path_len;
    AiHunk h;
    size_t row, rows; /* where its @@ line is, and how many lines it has with it */
    const char *body; /* behind the @@ line */
    size_t body_len;
    int note;         /* no hunk: all that the diff has of this file is a \ line */
} AiDiffPart;

typedef struct {
    const char *s;
    size_t len, at, row; /* where the next line is */
    const char *path;
    size_t path_len;
} AiDiffReader;

/* The next hunk, or note without one: 1, 0 at the end, -1 if the text is no proper diff. Start
 * with { .s = text, .len = len }. */
int ai_diff_next(AiDiffReader *r, AiDiffPart *p);
/* The hunk to which a row belongs; the rows above a file's first hunk belong
 * to that one. 1 or 0. */
int ai_diff_at(const char *s, size_t len, size_t row, AiDiffPart *p);
/* The line of the old text, from 0, that a row of this hunk is about. An
 * added line is about the one that will come after it. */
size_t ai_diff_old_line(const AiDiffPart *p, size_t row);
size_t ai_diff_new_line(const AiDiffPart *p, size_t row); /* the same in the new text */

#endif
