/* clipboard.h — copy text to the system clipboard, so a yank in soap can be
 * pasted into a browser or another terminal.
 *
 * Tries, in order: wl-copy (Wayland), xclip / xsel (X11), clip.exe (WSL).
 * When none of them works (for example over SSH), it sends the terminal an
 * OSC 52 sequence instead, which most modern terminals turn into a copy.
 * Reading it back (p) works with the first three tools only: terminals do not
 * let programs read it. Their own paste (Ctrl+Shift+V) always works, and
 * arrives as bracketed paste (term.c, act_paste_text).
 */
#ifndef SOAP_CLIPBOARD_H
#define SOAP_CLIPBOARD_H

#include <stddef.h>

/* Which route took a copy. The same one must read it, or p could get something
 * older than the yank. CLIP_NONE: nothing was copied yet. */
enum { CLIP_NONE, CLIP_WAYLAND, CLIP_XCLIP, CLIP_XSEL, CLIP_WRITE_ONLY };
int clipboard_copy(const char *text, size_t len);   /* CLIP_*, or -1 */
int clipboard_read(int tool, char **text, size_t *len); /* malloc'd; 0 or -1 */
/* The OSC 52 escape for `text` (malloc'd, caller frees), or NULL. */
char *clipboard_osc52(const char *text, size_t len, size_t *out_len);

#endif
