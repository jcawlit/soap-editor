/* editor_paths.h — which folder a typed path is relative to.
 *
 * A path typed in a window means that window's folder: a file's own folder,
 * or where a terminal's shell is now. What is not found there is looked up in
 * the folder soap was started in, so project paths like src/main.c work from
 * everywhere. "~/" is your home folder.
 */
#ifndef SOAP_EDITOR_PATHS_H
#define SOAP_EDITOR_PATHS_H

#include "soap.h"

/* The focused window's folder. 0 if it has none (empty, a tool, the sidebar). */
int window_dir(const SoapEditor *ed, char *out, size_t cap);

typedef enum {
    PATH_EXISTING, /* prefer a place where it exists (:e, :rename's old name) */
    PATH_NEW,      /* prefer a place where its folder exists (:create) */
} PathUse;

/* The full path for `typed`. -1 + message if it is too long. */
int path_resolve(SoapEditor *ed, const char *typed, PathUse use, char *out, size_t cap);

/* Where `typed` lives for Tab: the candidates' folder, as path_resolve()
 * would choose it. `second` = 1 asks for the fallback. 0 if there is none. */
int path_base(const SoapEditor *ed, int second, char *out, size_t cap);

#endif
