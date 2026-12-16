/* complete.h — Tab completion in the ':' prompt: command names, file names
 * for the commands that take a path (:e :vs :hs :tabnew :run), and wiki
 * pages for :wiki. One match is filled in; several are listed in the status
 * bar, filled in as far as they agree, and further Tabs step through them. */
#ifndef SOAP_COMPLETE_H
#define SOAP_COMPLETE_H

#include <stddef.h>

#include "soap.h"

void complete_prompt(SoapEditor *ed, int dir); /* Tab: dir 1, S-Tab: -1 */
void complete_reset(SoapEditor *ed);           /* forget the candidates */

/* Pure helpers. */
size_t complete_common_prefix(char *const *items, size_t n);
int complete_takes_path(const char *cmd, size_t len);
const char *complete_label(const char *item); /* "src/a.c" -> "a.c", "src/" -> "src/" */

/* Entries of `partial`'s directory starting with its last part, sorted,
 * directories with a trailing '/', dotfiles only when asked for ('.').
 * Relative to `base` (NULL = the current folder). Each item is as typed. 0 or -1 (out of memory). */
int complete_files(const char *base, const char *partial, char ***out, size_t *n);

#endif
