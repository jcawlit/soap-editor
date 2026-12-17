/* ai_worktree.h — where the AI works: a git worktree, apart from the user's files.
 *
 * git is the staging area: the AI's tools and commands work in a checkout of
 * their own, under ~/.cache/soap/wt, and nothing of it is in the user's tree
 * until the user lands it:
 *
 *   open    HEAD, or with uncommitted changes `git stash create`, which makes
 *           a commit of them and changes nothing
 *   changes the worktree against that commit, the base
 *   land    the difference goes into the user's files with `git apply --3way`:
 *           not staged, and the user's index is never written. A part that was
 *           landed goes into the base too, so it is no change any more
 *   drop    the worktree and its manifest are gone
 *
 * A manifest (*.ini) beside each worktree says what it is, so that the next
 * soap finds what a crash left. It is locked as long as its soap runs.
 *
 * Without git (or without a commit) the AI changes the user's files directly.
 * Then `snaps` keeps each file as it was before: the same changes can be
 * looked at and taken back, but only until soap closes.
 *
 * Nothing here knows the editor. What needs time is done at once, not in the
 * background. 0, or -1 + why, unless it says otherwise.
 */
#ifndef SOAP_AI_WORKTREE_H
#define SOAP_AI_WORKTREE_H

#include "ai_strbuf.h"

#define AI_CHANGE_BYTES (4u << 20) /* a larger file is not shown line by line */

typedef enum { AI_WT_NONE, AI_WT_GIT, AI_WT_SNAPSHOT } AiWorkKind;

/* One file: as it was, and as the AI left it. */
typedef struct {
    char *path;          /* below AiWorktree.top; owned */
    AiStrBuf base, now;  /* empty if it is not there, or opaque */
    int is_new, gone;    /* it was not there before; it is not there now */
    int opaque;          /* binary, a link, too large: only as a whole */
    int mixed;           /* a snapshot: somebody else changed the file too */
    unsigned long long wrote; /* a snapshot: a hash of what the AI left */
} AiChange;

typedef struct {
    AiChange *c;         /* owned */
    size_t n, cap;
} AiChanges;

typedef struct {
    AiWorkKind kind;
    char *top;           /* the user's tree; its git top. All of these: owned, real paths */
    char *path;          /* the worktree; with snapshots the same as top */
    char *root;          /* the project in it: where the tools work */
    char *manifest;
    AiStrBuf base;       /* the commit that changes are against */
    AiStrBuf title;      /* what the user asked for */
    AiStrBuf missing;    /* just opened: files the user has that are not in it; a list */
    int dirty;           /* the base has changes the user has not committed */
    long long created;
    int lock;            /* the manifest, open and locked; only while kind is GIT */
    AiChanges snaps;     /* AI_WT_SNAPSHOT */
} AiWorktree;

/* ---- ai_worktree.c: open, drop ---- */

/* Start one for the project at `root`. `links` are folders of the user's tree
 * that are linked into it, if git ignores them (node_modules). */
int ai_worktree_open(AiWorktree *w, const char *root, const char *title,
                     char (*links)[64], size_t nlinks, AiStrBuf *why);
int ai_worktree_drop(AiWorktree *w, AiStrBuf *why); /* only AI_WT_GIT */
void ai_worktree_free(AiWorktree *w); /* forget it: a worktree stays on disk */
/* The top of root's repository if it has a commit: 1; 0 = use snapshots. */
int ai_worktree_top(const char *root, AiStrBuf *top);

/* ---- ai_manifest.c: what earlier sessions left ---- */

typedef struct {
    char **manifests;    /* oldest first; owned */
    size_t n;
} AiSaved;

/* The worktrees of root's repository that no running soap has, nor `own`. */
void ai_saved_find(const char *root, const AiWorktree *own, AiSaved *out);
void ai_saved_free(AiSaved *s);
int ai_saved_resume(AiWorktree *w, const char *root, const char *manifest, AiStrBuf *why);

int ai_manifest_write(AiWorktree *w, AiStrBuf *why);   /* and lock it */
int ai_worktree_folder(const char *top, AiStrBuf *out, AiStrBuf *why); /* made if needed */
int ai_worktree_set_root(AiWorktree *w, const char *root); /* 0 or -1 */

/* ---- ai_changes.c: what the AI did, in either kind ---- */

int ai_changes_read(AiWorktree *w, AiChanges *out, AiStrBuf *why);
void ai_changes_free(AiChanges *cs);
AiChange *ai_changes_add(AiChanges *cs, const char *path); /* NULL = no memory */
/* Is the file still as it is in `c`? */
int ai_change_holds(const AiWorktree *w, const AiChange *c);

/* ---- ai_land.c: into the user's tree, and back ---- */

/* Everything. 0: it is all in the user's files. 1: it is, but some files have
 * conflict markers now; `names` lists them. -1 + why: nothing has changed. */
int ai_land_all(AiWorktree *w, AiStrBuf *names, AiStrBuf *why);
/* One file: `text` is the base with some of its changes; NULL = as it is now. */
int ai_land_file(AiWorktree *w, const AiChange *c, const AiStrBuf *text, AiStrBuf *names,
                 AiStrBuf *why);
/* Undo changes where the AI works: the file becomes `text`, or with NULL
 * what it was in the base. */
int ai_unchange(AiWorktree *w, const AiChange *c, const AiStrBuf *text, AiStrBuf *why);

/* ---- ai_snapshot.c: without git ---- */

/* The AI is about to write the file, which has this text (NULL = none yet)... */
int ai_snapshot_before(AiWorktree *w, const char *path, const AiStrBuf *text);
void ai_snapshot_after(AiWorktree *w, const char *path, const AiStrBuf *text); /* ...has */
int ai_snapshot_changes(const AiWorktree *w, AiChanges *out);
void ai_snapshot_take(AiWorktree *w, const char *path, const AiStrBuf *text); /* a new base */
/* All files as they were, but not one that others changed too: `names`. */
int ai_snapshot_revert(AiWorktree *w, AiStrBuf *names, AiStrBuf *why);

#endif
