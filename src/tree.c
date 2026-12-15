/* tree.c — directory scanning and the flattened sidebar view. See tree.h. */
#define _XOPEN_SOURCE 700 /* realpath() is an XSI part of POSIX.1-2008 */

#include "tree.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

/* Free n's children recursively, keeping n itself. */
static void node_clear(TreeNode *n)
{
    for (size_t i = 0; i < n->nchildren; i++) {
        TreeNode *c = &n->children[i];
        node_clear(c);
        free(c->name);
        free(c->path);
    }
    free(n->children);
    n->children = NULL;
    n->nchildren = 0;
}

static int node_make(TreeNode *c, const TreeNode *parent, const char *name)
{
    size_t plen = strlen(parent->path), nlen = strlen(name);
    int has_slash = plen > 0 && parent->path[plen - 1] == '/';
    memset(c, 0, sizeof *c);
    c->name = strdup(name);
    c->path = malloc(plen + nlen + 2);
    if (!c->name || !c->path) {
        free(c->name);
        free(c->path);
        return -1;
    }
    snprintf(c->path, plen + nlen + 2, "%s%s%s", parent->path, has_slash ? "" : "/", name);
    struct stat st;
    c->is_dir = stat(c->path, &st) == 0 && S_ISDIR(st.st_mode);
    c->depth = parent->depth + 1;
    return 0;
}

/* Directories first, then by name. */
static int node_cmp(const void *a, const void *b)
{
    const TreeNode *x = a, *y = b;
    if (x->is_dir != y->is_dir)
        return y->is_dir - x->is_dir;
    return strcmp(x->name, y->name);
}

/* Clocks on files tick coarsely: a folder changed just now could change again
 * without a new mtime. Forget such a time, so tree_changed() looks again. */
static void remember_mtime(TreeNode *n)
{
    struct stat st;
    struct timespec now;
    n->mtime_sec = n->mtime_nsec = -1;
    if (stat(n->path, &st) < 0 || clock_gettime(CLOCK_REALTIME, &now) < 0)
        return;
    double age = difftime(now.tv_sec, st.st_mtim.tv_sec) +
                 (double)(now.tv_nsec - st.st_mtim.tv_nsec) / 1e9;
    if (age < 0.05)
        return;
    n->mtime_sec = (long long)st.st_mtim.tv_sec;
    n->mtime_nsec = st.st_mtim.tv_nsec;
}

static int node_scan(TreeNode *n)
{
    node_clear(n);
    remember_mtime(n); /* before reading: later changes then show as new */
    DIR *d = opendir(n->path);
    if (!d)
        return -1;
    size_t cap = 0;
    int rc = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        if (n->nchildren == cap) {
            size_t ncap = cap ? cap * 2 : 16;
            TreeNode *p = realloc(n->children, ncap * sizeof *p);
            if (!p) {
                rc = -1;
                break;
            }
            n->children = p;
            cap = ncap;
        }
        if (node_make(&n->children[n->nchildren], n, e->d_name) < 0) {
            rc = -1;
            break;
        }
        n->nchildren++;
    }
    closedir(d);
    if (n->nchildren > 1)
        qsort(n->children, n->nchildren, sizeof *n->children, node_cmp);
    return rc;
}

int tree_open(Tree *t, const char *dir)
{
    memset(t, 0, sizeof *t);
    t->root.path = realpath(dir, NULL);
    if (!t->root.path)
        return -1;
    const char *slash = strrchr(t->root.path, '/');
    t->root.name = strdup(slash && slash[1] ? slash + 1 : t->root.path);
    t->root.is_dir = 1;
    t->root.expanded = 1;
    t->root.depth = -1;
    if (!t->root.name || node_scan(&t->root) < 0 || tree_refresh(t) < 0) {
        int saved = errno;
        tree_free(t);
        errno = saved;
        return -1;
    }
    return 0;
}

void tree_free(Tree *t)
{
    node_clear(&t->root);
    free(t->root.name);
    free(t->root.path);
    free(t->visible);
    memset(t, 0, sizeof *t);
}

static int push_visible(Tree *t, TreeNode *n)
{
    if (t->nvisible == t->cap_visible) {
        size_t cap = t->cap_visible ? t->cap_visible * 2 : 64;
        TreeNode **p = realloc(t->visible, cap * sizeof *p);
        if (!p)
            return -1;
        t->visible = p;
        t->cap_visible = cap;
    }
    t->visible[t->nvisible++] = n;
    return 0;
}

static int flatten(Tree *t, TreeNode *n)
{
    for (size_t i = 0; i < n->nchildren; i++) {
        TreeNode *c = &n->children[i];
        if (!t->show_hidden && c->name[0] == '.')
            continue;
        if (push_visible(t, c) < 0)
            return -1;
        if (c->is_dir && c->expanded && flatten(t, c) < 0)
            return -1;
    }
    return 0;
}

int tree_refresh(Tree *t)
{
    t->nvisible = 0;
    int rc = flatten(t, &t->root);
    if (t->sel >= t->nvisible)
        t->sel = t->nvisible ? t->nvisible - 1 : 0;
    return rc;
}

TreeNode *tree_selected(const Tree *t)
{
    return t->sel < t->nvisible ? t->visible[t->sel] : NULL;
}

void tree_move(Tree *t, long delta)
{
    if (t->nvisible == 0)
        return;
    if (delta < 0)
        t->sel = (size_t)-delta > t->sel ? 0 : t->sel - (size_t)-delta;
    else
        t->sel = t->sel + (size_t)delta >= t->nvisible ? t->nvisible - 1 : t->sel + (size_t)delta;
}

int tree_toggle(Tree *t)
{
    TreeNode *n = tree_selected(t);
    if (!n || !n->is_dir)
        return -1;
    if (n->expanded) {
        n->expanded = 0;
        node_clear(n);
    } else {
        if (node_scan(n) < 0) {
            int saved = errno;
            node_clear(n);
            errno = saved;
            return -1;
        }
        n->expanded = 1;
    }
    return tree_refresh(t);
}

int tree_toggle_hidden(Tree *t)
{
    TreeNode *keep = tree_selected(t);
    t->show_hidden = !t->show_hidden;
    if (tree_refresh(t) < 0)
        return -1;
    for (size_t i = 0; keep && i < t->nvisible; i++)
        if (t->visible[i] == keep)
            t->sel = i;
    return 0;
}

int tree_select_path(Tree *t, const char *path)
{
    for (size_t i = 0; i < t->nvisible; i++) {
        if (strcmp(t->visible[i]->path, path) == 0) {
            t->sel = i;
            return 1;
        }
    }
    return 0;
}

/* ---- rescan: after files are created, renamed or deleted ---------------------------- */

typedef struct {
    char **paths;
    size_t n, cap;
} PathList;

static int collect_expanded(const TreeNode *n, PathList *l)
{
    for (size_t i = 0; i < n->nchildren; i++) {
        const TreeNode *c = &n->children[i];
        if (!c->is_dir || !c->expanded)
            continue;
        if (l->n == l->cap) {
            size_t cap = l->cap ? l->cap * 2 : 16;
            char **p = realloc(l->paths, cap * sizeof *p);
            if (!p)
                return -1;
            l->paths = p;
            l->cap = cap;
        }
        if (!(l->paths[l->n] = strdup(c->path)))
            return -1;
        l->n++;
        if (collect_expanded(c, l) < 0)
            return -1;
    }
    return 0;
}

static void reexpand(TreeNode *n, const PathList *l)
{
    for (size_t i = 0; i < n->nchildren; i++) {
        TreeNode *c = &n->children[i];
        for (size_t k = 0; c->is_dir && k < l->n; k++) {
            if (strcmp(l->paths[k], c->path) != 0)
                continue;
            if (node_scan(c) == 0) {
                c->expanded = 1;
                reexpand(c, l);
            }
            break;
        }
    }
}

int tree_rescan(Tree *t)
{
    PathList l = { 0 };
    TreeNode *sel = tree_selected(t);
    char *keep = sel ? strdup(sel->path) : NULL; /* freed below */
    int rc = collect_expanded(&t->root, &l);
    if (rc == 0 && (rc = node_scan(&t->root)) == 0)
        reexpand(&t->root, &l);
    for (size_t i = 0; i < l.n; i++)
        free(l.paths[i]);
    free(l.paths);
    if (tree_refresh(t) < 0)
        rc = -1;
    if (keep)
        tree_select_path(t, keep);
    free(keep);
    return rc;
}

static int node_changed(const TreeNode *n)
{
    struct stat st;
    if (stat(n->path, &st) < 0 || st.st_mtim.tv_nsec != n->mtime_nsec ||
        (long long)st.st_mtim.tv_sec != n->mtime_sec)
        return 1;
    for (size_t i = 0; i < n->nchildren; i++)
        if (n->children[i].expanded && node_changed(&n->children[i]))
            return 1;
    return 0;
}

/* Cheap: one stat() per open folder. */
int tree_changed(const Tree *t) { return node_changed(&t->root); }

/* Open the folders on the way to `path` and select it. 1 if it is shown. */
int tree_reveal(Tree *t, const char *path)
{
    TreeNode *n = &t->root;
    for (;;) {
        TreeNode *next = NULL;
        for (size_t i = 0; i < n->nchildren && !next; i++) {
            TreeNode *c = &n->children[i];
            size_t len = strlen(c->path);
            if (c->is_dir && strncmp(path, c->path, len) == 0 && path[len] == '/')
                next = c;
        }
        if (!next || (!next->expanded && node_scan(next) < 0))
            break;
        next->expanded = 1;
        n = next;
    }
    if (tree_refresh(t) < 0)
        return 0;
    return tree_select_path(t, path);
}
