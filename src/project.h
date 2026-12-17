/* project.h — the files of a project, for the finder and :grep.
 *
 * In a git repository: what git tracks and new files it does not ignore.
 * Elsewhere every file, except in .git, node_modules, build and .cache.
 */
#ifndef SOAP_PROJECT_H
#define SOAP_PROJECT_H

#include <stddef.h>

#define PROJECT_FILES_MAX 100000

typedef struct {
    char **path;      /* malloc'd, relative to the project's folder, sorted */
    size_t n, cap;
} ProjectFiles;

/* List the files below `root`; waits for git. `p` must be zeroed. */
void project_list(ProjectFiles *p, const char *root);
int project_add(ProjectFiles *p, const char *path); /* at the end; 0, or -1 = full */
void project_free(ProjectFiles *p);

#endif
