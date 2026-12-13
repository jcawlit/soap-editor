/* trim.h — core types: the one TrimEditor struct that holds all runtime state.
 *
 * Every subsystem receives `TrimEditor *ed` explicitly; there are no global
 * editor variables. (The only file-static state in trim is term.c's terminal
 * state, which signal handlers need in order to restore the terminal.)
 */
#ifndef TRIM_H
#define TRIM_H

#include "buffer.h"
#include "keyconf.h"
#include "layout.h"
#include "theme.h"
#include "tree.h"

#define TRIM_VERSION "0.1.0"
#define TRIM_TAB_WIDTH 4       /* display width of '\t'; Tab inserts spaces */
#define TRIM_SIDEBAR_WIDTH 26
#define TRIM_PROMPT_MAX 256
#define TRIM_MSG_MAX 256
#define TRIM_KEYSEQ_MAX KEYCONF_SEQ_MAX /* longest key sequence, e.g. "gg" */

typedef enum {
    MODE_NORMAL,
    MODE_INSERT,
    MODE_VISUAL,   /* v: character-wise */
    MODE_VLINE,    /* V: line-wise */
    MODE_TREE,     /* sidebar focused */
    MODE_COMMAND,  /* typing after ':' */
    MODE_SEARCH,   /* typing after '/' */
    MODE_TERM,     /* keys go to the terminal tab's program */
    MODE_COUNT
} Mode;

/* The unnamed register used by yank, delete and paste. */
typedef struct {
    char *text;
    size_t len;
    int linewise;  /* paste as whole lines below the cursor */
} Register;

typedef struct TrimEditor {
    Layout layout;
    Tree tree;
    const Theme *theme;
    char *cwd;                         /* for showing paths relative to it */

    Mode mode;
    Mode prompt_return;                /* mode to resume after ':' or '/' */
    int sidebar_visible;
    int quit;
    int screen_rows, screen_cols;

    Register reg;
    Pos vanchor;                       /* fixed end of a visual selection */
    int snap_pending;                  /* undo snapshot due before next insert edit */

    char prompt[TRIM_PROMPT_MAX];      /* ':' / '/' input, NUL-terminated */
    size_t prompt_len;
    char last_search[TRIM_PROMPT_MAX];
    char msg[TRIM_MSG_MAX];            /* bottom message line */
    int msg_error;

    KeyConf keys;                      /* live NORMAL/VISUAL/TREE bindings */
    int pending[TRIM_KEYSEQ_MAX];      /* multi-key sequence in progress */
    size_t npending;
    size_t count;                      /* NORMAL/VISUAL count prefix (10dd); 0 = none */
    size_t ins_typed;                  /* INSERT: keys of a pending sequence already typed */
    size_t ins_undo_len;               /*   ...and the state to restore if it completes */
    int ins_dirty, ins_snap_pending;

    const void *last_focus;            /* tab content focused last (see editor_term_sync) */

    /* Set by main.c; NULL in tests. Used while :make / :run block. */
    void (*redraw)(struct TrimEditor *ed);     /* draw a frame right now */
    int (*cancelled)(struct TrimEditor *ed);   /* 1 if the user pressed Ctrl+C */
} TrimEditor;

#endif
