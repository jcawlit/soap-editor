/* ai_ignore.h — .gitignore patterns, as git reads them.
 *
 * Known: "*", "?", "[a-z]", "**" for any folders, "!" in front to allow again,
 * a slash at the end for folders only, one elsewhere to mean a whole path, "#"
 * for comments.
 *
 * An AiIgnore is a list of patterns in the order they were added; the last
 * one that matches decides. Paths are relative to the folder where the first
 * ignore file is, without a / at either end. Pure.
 */
#ifndef SOAP_AI_IGNORE_H
#define SOAP_AI_IGNORE_H

#include <stddef.h>

typedef struct {
    char *line;          /* as written, for messages; owned */
    size_t at, len;      /* the pattern in it: no !, no / at either end */
    char *base;          /* the folder it counts in: "" or "src/"; owned */
    const char *file;    /* ".gitignore": which file it is from; static */
    unsigned char negate, dir_only;
    unsigned char anchored; /* has a / : matches the path, not the last name */
} AiIgnoreRule;

typedef struct {
    AiIgnoreRule *rules; /* owned */
    size_t n, cap;
} AiIgnore;

/* Add the patterns of one file. `base` is its folder: "" or "src/". 0 or -1. */
int ai_ignore_add(AiIgnore *ig, const char *base, const char *file, const char *text,
                  size_t len);
/* The rule that decides about this one path (not about its parents), or
 * NULL. It ignores the path unless rule->negate. */
const AiIgnoreRule *ai_ignore_match(const AiIgnore *ig, const char *path, size_t len,
                                    int is_dir);
void ai_ignore_truncate(AiIgnore *ig, size_t n); /* forget all but the first n */
void ai_ignore_free(AiIgnore *ig);

/* Does the pattern match all of s? * and ? stop at a /, ** does not. The
 * time is bounded by the product of the lengths, whatever the pattern. */
int ai_glob(const char *pat, size_t plen, const char *s, size_t n);
/* For a tool's `glob` argument: "*.c" matches names in any folder,
 * one with a slash matches paths, "src" all in that folder, "" everything. */
int ai_glob_path(const char *glob, const char *path);

#endif
