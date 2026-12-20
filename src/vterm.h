/* vterm.h — a small VT100/xterm screen emulator. Pure: bytes in, grid out.
 *
 * It understands the subset that shells, ls/grep colours, less, man, top
 * and simple full-screen programs use: C0 controls, cursor movement
 * (CUU/CUD/CUF/CUB/CUP/HVP/CHA/VPA), erase (ED/EL/ECH), insert/delete
 * (ICH/DCH/IL/DL), scroll regions (DECSTBM), SGR colours (16, 256, RGB),
 * save/restore cursor, the alternate screen (?1049) and cursor-key mode.
 * Lines that scroll off the top go into a scrollback ring.
 */
#ifndef SOAP_VTERM_H
#define SOAP_VTERM_H

#include <stddef.h>

#define VT_SCROLLBACK 2000  /* lines kept */

enum {
    VT_BOLD = 1,
    VT_UNDERLINE = 2,
    VT_REVERSE = 4,
    VT_FG = 8,   /* fg holds a colour; otherwise default colour */
    VT_BG = 16,
    VT_WRAPPED = 32, /* on a line's last cell: the next line is the rest of it */
};

/* A cell colour: an xterm palette index 0..255, or VT_RGB | 0xRRGGBB. */
#define VT_RGB 0x1000000u

typedef struct {
    char ch[4];               /* UTF-8 bytes, NUL-padded; "" = blank */
    unsigned int fg, bg;      /* palette index or VT_RGB colour */
    unsigned char attr;       /* VT_* flags */
} VtCell;

typedef struct {
    VtCell *cells;            /* malloc'd, trailing blanks trimmed */
    int len;
} VtLine;

typedef struct {
    int rows, cols;
    VtCell *grid;             /* rows * cols, malloc'd */
    VtCell *alt_saved;        /* main screen while the alternate one is shown */
    int cx, cy, wrap_pending;
    int saved_cx, saved_cy;
    int top, bot;             /* scroll region, inclusive */
    VtCell pen;               /* attributes for new characters */
    int app_cursor;           /* DECCKM: arrows send ESC O x */
    int cursor_hidden;
    int sync;                 /* ?2026: the program is in the middle of an update */
    int bell;                 /* BEL or a notification (OSC 9 / 777); the reader clears it */
    int bracketed_paste;      /* ?2004: the program wants pastes marked */

    VtLine sb[VT_SCROLLBACK]; /* scrollback ring; sb_count valid lines */
    int sb_head, sb_count;

    /* parser */
    int state;
    int params[16], nparams;
    char priv;                /* '?' or '>' after CSI */
    char interm;              /* '$' before the final byte (DECRQM) */
    char osc_head[2];         /* first bytes of an OSC text */
    int osc_len;
    char utf[4];
    int utf_len, utf_need;
    char title[64];           /* from OSC 0/2 */
    int title_len;

    char reply[128];          /* answers to queries (DSR, DA), for the pty */
    size_t reply_len;
} VTerm;

int vterm_init(VTerm *vt, int rows, int cols);   /* 0 or -1 (OOM) */
void vterm_free(VTerm *vt);
void vterm_feed(VTerm *vt, const char *data, size_t len);
int vterm_resize(VTerm *vt, int rows, int cols); /* keeps the bottom of the screen */

const VtCell *vterm_cell(const VTerm *vt, int row, int col);
/* Row `r` of the view scrolled back by `back` lines (0 = live screen).
 * Returns the cells and sets *len (may be shorter than cols). */
const VtCell *vterm_view_row(const VTerm *vt, int back, int r, int *len);

#endif
