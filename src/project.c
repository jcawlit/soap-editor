/* project.c — the files of a project. See project.h. */
#include "project.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "runner.h"

int project_add(ProjectFiles *p, const char *path)
{
    if (p->n >= PROJECT_FILES_MAX)
        return -1;
    if (p->n == p->cap) {
        size_t cap = p->cap ? p->cap * 2 : 256;
        char **grown = realloc(p->path, cap * sizeof *grown);
        if (!grown)
            return -1;
        p->path = grown;
        p->cap = cap;
    }
    if (!(p->path[p->n] = strdup(path)))
        return -1;
    p->n++;
    return 0;
}

void project_free(ProjectFiles *p)
{
    for (size_t i = 0; i < p->n; i++)
        free(p->path[i]);
    free(p->path);
    *p = (ProjectFiles){ 0 };
}

/* What git tracks (less what was deleted), and new files it does not ignore.
 * 0 if it answered. */
static int list_git(ProjectFiles *p, const char *root)
{
    char *argv[] = { "git", "-c", "core.fsmonitor=false", "ls-files", "-z", "--cached", "--others",
                     "--exclude-standard", NULL };
    char *out = NULL, full[4096];
    size_t len = 0;
    int code = -1;
    struct stat st;
    if (runner_capture(argv, root, NULL, NULL, NULL, &out, &len, &code) < 0)
        return -1;
    for (size_t i = 0; code == 0 && i < len; i += strlen(out + i) + 1) {
        int n = snprintf(full, sizeof full, "%s/%s", root, out + i);
        if (n > 0 && (size_t)n < sizeof full && stat(full, &st) == 0 && S_ISREG(st.st_mode) &&
            !(p->n && strcmp(p->path[p->n - 1], out + i) == 0) && /* in a conflict */
            project_add(p, out + i) < 0)
            break;
    }
    free(out);
    return code == 0 ? 0 : -1;
}

static int skip_dir(const char *name)
{
    return strcmp(name, ".git") == 0 || strcmp(name, "node_modules") == 0 ||
           strcmp(name, "build") == 0 || strcmp(name, ".cache") == 0;
}

/* No git: walk the folders. `rel` is "" at the root. */
static void list_walk(ProjectFiles *p, const char *root, const char *rel, int depth)
{
    char full[4096], path[4096];
    struct stat st;
    snprintf(full, sizeof full, "%s/%s", root, rel);
    DIR *d = depth < 24 ? opendir(full) : NULL;
    if (!d)
        return;
    for (struct dirent *e; (e = readdir(d)) && p->n < PROJECT_FILES_MAX;) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        int n = snprintf(path, sizeof path, "%s%s%s", rel, *rel ? "/" : "", e->d_name);
        int m = snprintf(full, sizeof full, "%s/%s", root, path);
        if (n < 0 || (size_t)n >= sizeof path || m < 0 || (size_t)m >= sizeof full ||
            lstat(full, &st) < 0)
            continue;
        if (S_ISDIR(st.st_mode) && !skip_dir(e->d_name))
            list_walk(p, root, path, depth + 1);
        else if (S_ISREG(st.st_mode) && project_add(p, path) < 0)
            break;
    }
    closedir(d);
}

static int by_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

void project_list(ProjectFiles *p, const char *root)
{
    if (list_git(p, root) < 0) {
        project_free(p);
        list_walk(p, root, "", 0);
    }
    if (p->n)
        qsort(p->path, p->n, sizeof *p->path, by_name);
}
