/* tree.h — the sidebar's directory scanner and collapsible file tree.
 *
 * Directories are scanned lazily (on expand) and rescanned on every expand,
 * so the tree stays fresh without file watchers. `visible` is the flattened,
 * on-screen order of nodes; the renderer only ever walks that list.
 */
#ifndef SOAP_TREE_H
#define SOAP_TREE_H

#include <stddef.h>

typedef struct TreeNode {
    char *name;               /* entry name, e.g. "main.c" */
    char *path;               /* absolute path */
    int is_dir;
    int expanded;
    int depth;                /* 0 for entries directly under the root */
    long long mtime_sec;      /* a folder's modification time when scanned */
    long mtime_nsec;
    struct TreeNode *children;
    size_t nchildren;
} TreeNode;

typedef struct {
    TreeNode root;
    TreeNode **visible;
    size_t nvisible, cap_visible;
    size_t sel;               /* index into visible */
    size_t scroll;            /* first visible index on screen */
    int show_hidden;          /* dotfiles (incl. .git) are hidden by default */
} Tree;

int tree_open(Tree *t, const char *dir);   /* 0, or -1 with errno set */
void tree_free(Tree *t);
int tree_refresh(Tree *t);                 /* rebuild `visible` */

TreeNode *tree_selected(const Tree *t);
void tree_move(Tree *t, long delta);
int tree_toggle(Tree *t);                  /* expand/collapse selected dir */
int tree_toggle_hidden(Tree *t);
int tree_select_path(Tree *t, const char *path); /* 1 if found among visible */
int tree_rescan(Tree *t);                  /* reread every open folder from disk */
int tree_changed(const Tree *t);            /* 1 if an open folder changed on disk */
int tree_reveal(Tree *t, const char *path); /* open folders down to path, select it */

#endif
