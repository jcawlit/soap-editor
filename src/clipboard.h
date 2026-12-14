/* clipboard.h — copy text to the system clipboard, so a yank in soap can be
 * pasted into a browser or another terminal.
 *
 * Tries, in order: wl-copy (Wayland), xclip / xsel (X11), clip.exe (WSL).
 * When none of them works (for example over SSH), it sends the terminal an
 * OSC 52 sequence instead, which most modern terminals turn into a copy.
 * Pasting the other way needs nothing: the terminal's own paste
 * (Ctrl+Shift+V) arrives as bracketed paste (term.c, act_paste_text).
 */
#ifndef SOAP_CLIPBOARD_H
#define SOAP_CLIPBOARD_H

#include <stddef.h>

int clipboard_copy(const char *text, size_t len);   /* 0 if some route took it */
/* The OSC 52 escape for `text` (malloc'd, caller frees), or NULL. */
char *clipboard_osc52(const char *text, size_t len, size_t *out_len);

#endif
