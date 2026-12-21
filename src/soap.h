/* soap.h — core types: the one SoapEditor struct that holds all runtime state.
 *
 * Every subsystem receives `SoapEditor *ed` explicitly; there are no global
 * editor variables. (The only file-static state in soap is term.c's terminal
 * state, which signal handlers need in order to restore the terminal.)
 */
#ifndef SOAP_H
#define SOAP_H

#include "buffer.h"
#include "git.h"
#include "keyconf.h"
#include "layout.h"
#include "project.h"
#include "runner.h"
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
    MODE_FIND,     /* typing in the file finder */
    MODE_TERM,     /* keys go to the terminal tab's program */
    MODE_TIPS,     /* the :tips popup (tips.c) */
    MODE_NEEDS,    /* the :needs popup (needs.c) */
    MODE_COUNT
} Mode;

/* Text to paste: the last yank, or the last delete (editor_register.c). */
typedef struct {
    char *text;
    size_t len;
    int linewise;  /* paste as whole lines below the cursor */
} Register;

/* Earlier ':' commands and '/' searches, oldest first (history.c). */
#define SOAP_HIST_MAX 100
typedef struct {
    char *items[SOAP_HIST_MAX];  /* malloc'd strings */
    size_t n;
    size_t pos;                  /* Up/Down position; n = the line being typed */
    char draft[SOAP_PROMPT_MAX]; /* what was typed before Up: also the filter */
} History;

/* Jump list for Ctrl+o / Ctrl+p (jumps.c): where big moves started. */
#define SOAP_JUMPS_MAX 100
typedef struct {
    char *path;   /* malloc'd absolute path of the file */
    Pos pos;
} Jump;

/* An operator waiting for its motion: d, c, y (operator.c). */
typedef enum { OP_NONE, OP_DELETE, OP_CHANGE, OP_YANK } OpKind;

/* Tab completion in the ':' prompt (complete.c). */
typedef struct {
    char **items;   /* candidates, sorted; NULL when none are shown */
    size_t n, idx;
    size_t start;   /* where the completed word starts in the prompt */
    int cycling;    /* Tab steps through items instead of recomputing */
    int noted;      /* ed->msg holds a completion note ("No match") */
} Completion;

/* The file finder (editor_find.c). Only filled while it is open. */
#define FIND_HITS_MAX 200
typedef struct {
    size_t file;        /* index in files */
    int score;
} FindHit;

typedef struct {
    ProjectFiles files;
    FindHit hits[FIND_HITS_MAX]; /* the best matches, best first */
    size_t nhits, total;
    size_t sel;
    int docs;           /* only Markdown files: Alt+m */
} Finder;

/* What git says about the sidebar's folder, and the sidebar's list of
 * changes (editor_git.c). */
typedef struct {
    char *top;          /* the repository's top folder; NULL = not in one */
    GitStatus st;
    int ok;             /* st holds an answer from git */
    RunnerJob job;      /* `git status` running in the background */
    int again;          /* something changed meanwhile: run it once more */
    long long started;  /* ms, when the job started */
    int show_changes;   /* the sidebar lists st.changes instead of the tree */
    size_t sel, scroll; /* ...its selection and first visible row */
} GitPanel;

typedef struct SoapEditor {
    Layout layout;
    Tree tree;
    GitPanel git;
    Finder find;
    struct {
        RunnerJob job;                 /* git prints a committed file */
        char *path;                    /* ...of this one */
        unsigned long long head;       /* changes when HEAD moves */
    } changes;                         /* marks beside lines (editor_changes.c) */
    struct {
        long long due;                 /* ms; 0 = nothing to do */
        long long last;                /* when it ran last */
        long long spacing;             /* least ms between automatic ones */
    } refresh;                         /* looking at the disk (editor_refresh.c) */
    const Theme *theme;
    char *cwd;                         /* for showing paths relative to it */
    char *start_root;                  /* the sidebar's first folder: a workspace's root
                                        * unless it has its own (editor_root.c) */

    Mode mode;
    Mode prompt_return;                /* mode to resume after ':' or '/' */
    int sidebar_visible;
    int quit;
    int screen_rows, screen_cols;

    Register reg, del;                 /* p pastes reg, gp del */
    struct Turns *turns;               /* what agents changed (turn.h); NULL until needed */
    int del_newer;                     /* the delete came after the yank */
    struct {                           /* a fresh yank, lit for a moment */
        const Buffer *buf;             /* compared only; NULL = none */
        unsigned long edits;
        Pos from, to;                  /* [from, to) */
        int linewise;
        long long until;               /* ms */
    } flash;
    Pos vanchor;                       /* fixed end of a visual selection */
    struct {                           /* mouse drag confined to one pane (mouse.c) */
        int active;
        size_t pane;
        int moved;
        Pos anchor;
    } mouse;
    int snap_pending;                  /* undo snapshot due before next insert edit */

    char prompt[SOAP_PROMPT_MAX];      /* ':' / '/' input, NUL-terminated */
    size_t prompt_len;
    Completion comp;
    char last_search[SOAP_PROMPT_MAX];
    int search_on;                     /* its matches are highlighted (Esc: off) */
    int search_back;                   /* 1 = started with '?' or '#' */
    struct {                           /* where / was pressed: typing previews matches */
        Pos cur;
        size_t rowoff, coloff, partoff;
    } search_from;
    struct {                           /* ':' over a selection, until its command is done */
        int on, linewise;
    } prompt_sel;
    History hist[2];                   /* [0] ':' commands, [1] '/' searches */
    char msg[SOAP_MSG_MAX];            /* bottom message line */
    int msg_error;

    KeyConf keys;                      /* live NORMAL/VISUAL/TREE bindings */
    int pending[SOAP_KEYSEQ_MAX];      /* multi-key sequence in progress */
    size_t npending;
    size_t count;                      /* NORMAL/VISUAL count prefix (10dd); 0 = none */

    /* A key waiting for one more character: r x, f x, t x, di( ... The next
     * key goes to `await` instead of the keymap (Esc cancels). */
    void (*await)(struct SoapEditor *ed, int key);
    size_t await_count;                /* the count typed before it */
    int await_key;                     /* the key that is waiting, for the status bar */
    int replacing;                     /* INSERT came from R: typing overwrites */

    OpKind op;                         /* operator waiting for a motion (d c y) */
    KeyAction op_fn;                   /* its action, so dd / cc / yy repeat it */
    size_t op_count;                   /* count typed before the operator (3dw) */
    Pos op_from;                       /* cursor when the motion started */
    KeyAction op_motion;               /* motion still waiting for a char (df x) */

    struct {
        int ch;                        /* last f/t/F/T target; 0 = none */
        int forward, till;
    } last_find;                       /* repeated by ; and , */

    Jump jumps[SOAP_JUMPS_MAX];
    size_t njumps, jump_idx;           /* jump_idx == njumps: not travelling */
    size_t ins_typed;                  /* INSERT: keys of a pending sequence already typed */
    size_t ins_undo_len;               /*   ...and the state to restore if it completes */
    int ins_dirty, ins_snap_pending;

    struct GrepJob *grep;              /* :grep running (editor_grep.c), or NULL */
    unsigned long grep_id;             /* the last search's number */
    size_t alert_ws;                   /* the workspace on screen (editor_alert.c) */
    struct {                           /* "." (repeat.c): the keys of a change */
        int *keys;                     /* the last complete one */
        size_t n;
        int *rec;                      /* the one being typed */
        size_t nrec, cap;
        const Buffer *buf;             /* where it started, and buf->edits then */
        unsigned long edits;
        int off, replaying;
    } repeat;
    unsigned long block_edits;         /* buf->edits after J / K moved a block */
    unsigned long win_ids;             /* the last Pane.id given out (actions_focus.c) */
    unsigned long win_now, win_last;   /* Pane.id of the focused window, and the one before */
    const void *last_focus;            /* tab content focused last (see editor_term_sync) */

    /* NORMAL on a terminal: a read-only copy of its text (editor_term_copy.c) */
    Buffer *term_copy;
    const struct TermPane *term_copy_of; /* compared only, never dereferenced */
    unsigned long term_copy_gen;         /* its TermPane.gen when copied */
    Pos term_copy_at;                    /* where the copy put the cursor: still there = follow */

    /* :wiki: what the wiki tab shows, and the pages to go back to with q */
    char wiki_topic[SOAP_WIKI_TOPIC];
    struct {
        char topic[SOAP_WIKI_TOPIC];
        size_t row;
    } wiki_back[SOAP_WIKI_BACK];
    size_t wiki_nback;

    struct {                             /* :tips (tips.c) */
        size_t at;                       /* the tip shown, or shown last */
        int seen;                        /* there was one */
    } tips;
    struct {                             /* :needs (needs.c) */
        size_t sel;                      /* the workspace selected */
        long long drawn;                 /* ms, when it was last drawn again */
    } needs;
    Mode popup_back;                     /* mode to resume after a popup (popup.h) */

    struct {                           /* editor options (:set / settings.conf) */
        int relnum;                    /* 1 = hybrid relative line numbers */
        int nonum;                     /* 1 = hide line numbers */
        int tab_width;                 /* default tab width (4) */
        int use_tabs;                  /* default literal tab mode */
        int wrap;                      /* 0 = auto, 1 = on, -1 = off */
    } opts;
    struct {                           /* macros: q<a-z> records, @<a-z> replays */
        int rec;                       /* 0 = not recording, else 'a'..'z' */
        int last;                      /* last replayed register, for @@ */
        int replaying;                 /* recursion guard */
        int *buf[26];                  /* malloc'd key arrays */
        size_t len[26], cap[26];
    } macro;
    struct Painter *painter;           /* main.c: what the terminal shows; NULL in tests */
    /* Set by main.c; NULL in tests. Used while :make / :run block. */
    void (*redraw)(struct SoapEditor *ed);     /* draw a frame right now */
    int (*cancelled)(struct SoapEditor *ed);   /* 1 if the user pressed Ctrl+C */
    /* Copy yanked text to the system clipboard (clipboard.c); NULL in tests. */
    void (*clip_copy)(struct SoapEditor *ed, const char *text, size_t len);
    /* What it holds now, malloc'd: 0, or -1 if that cannot be told. */
    int (*clip_read)(struct SoapEditor *ed, char **text, size_t *len);
    int clip_tool;                     /* CLIP_*: the tool that took the last copy */
} SoapEditor;

#endif
