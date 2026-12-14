/* soap.h — core types: the one SoapEditor struct that holds all runtime state.
 *
 * Every subsystem receives `SoapEditor *ed` explicitly; there are no global
 * editor variables. (The only file-static state in soap is term.c's terminal
 * state, which signal handlers need in order to restore the terminal.)
 */
#ifndef SOAP_H
#define SOAP_H

#include "buffer.h"
#include "keyconf.h"
#include "layout.h"
#include "theme.h"
#include "tree.h"

#define SOAP_VERSION "0.1.0"
#define SOAP_TAB_WIDTH 4       /* display width of '\t'; Tab inserts spaces */
#define SOAP_SIDEBAR_WIDTH 26
#define SOAP_WIKI_TOPIC 128    /* a wiki page name or search */
#define SOAP_WIKI_BACK 16      /* wiki pages remembered for q (back) */
#define SOAP_PROMPT_MAX 256
#define SOAP_MSG_MAX 256
#define SOAP_KEYSEQ_MAX KEYCONF_SEQ_MAX /* longest key sequence, e.g. "gg" */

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

/* Tab completion in the ':' prompt (complete.c). */
typedef struct {
    char **items;   /* candidates, sorted; NULL when none are shown */
    size_t n, idx;
    size_t start;   /* where the completed word starts in the prompt */
    int cycling;    /* Tab steps through items instead of recomputing */
    int noted;      /* ed->msg holds a completion note ("No match") */
} Completion;

typedef struct SoapEditor {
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

    char prompt[SOAP_PROMPT_MAX];      /* ':' / '/' input, NUL-terminated */
    size_t prompt_len;
    Completion comp;
    char last_search[SOAP_PROMPT_MAX];
    char msg[SOAP_MSG_MAX];            /* bottom message line */
    int msg_error;

    KeyConf keys;                      /* live NORMAL/VISUAL/TREE bindings */
    int pending[SOAP_KEYSEQ_MAX];      /* multi-key sequence in progress */
    size_t npending;
    size_t count;                      /* NORMAL/VISUAL count prefix (10dd); 0 = none */
    size_t ins_typed;                  /* INSERT: keys of a pending sequence already typed */
    size_t ins_undo_len;               /*   ...and the state to restore if it completes */
    int ins_dirty, ins_snap_pending;

    const void *last_focus;            /* tab content focused last (see editor_term_sync) */

    /* NORMAL on a terminal: a read-only copy of its text (editor_term_copy.c) */
    Buffer *term_copy;
    const struct TermPane *term_copy_of; /* compared only, never dereferenced */
    unsigned long term_copy_gen;         /* its TermPane.gen when copied */

    /* :wiki: what the wiki tab shows, and the pages to go back to with q */
    char wiki_topic[SOAP_WIKI_TOPIC];
    struct {
        char topic[SOAP_WIKI_TOPIC];
        size_t row;
    } wiki_back[SOAP_WIKI_BACK];
    size_t wiki_nback;

    /* Set by main.c; NULL in tests. Used while :make / :run block. */
    void (*redraw)(struct SoapEditor *ed);     /* draw a frame right now */
    int (*cancelled)(struct SoapEditor *ed);   /* 1 if the user pressed Ctrl+C */
} SoapEditor;

#endif
