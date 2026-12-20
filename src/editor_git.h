/* editor_git.h — git in the sidebar: its status, the list of changes,
 * staging and diffs. git.c understands git's output; this runs git. */
#ifndef SOAP_EDITOR_GIT_H
#define SOAP_EDITOR_GIT_H

#include "soap.h"

/* The closest folder at or above `dir` with a .git (a file in worktrees and
 * submodules); "" stands for "/". malloc'd, or NULL. */
char *git_find_top(const char *dir);

int git_panel_start(SoapEditor *ed);  /* run `git status`; 1 if the panel changed now */
int git_panel_pump(SoapEditor *ed);   /* its output is readable; 1 when it is done */
void git_panel_free(SoapEditor *ed);

/* The state of an absolute path, for the file tree. */
GitMark git_panel_mark(const SoapEditor *ed, const char *path, int is_dir);

/* The list of changes (ed->git.show_changes). */
const GitEntry *git_panel_selected(const SoapEditor *ed);
void git_panel_move(SoapEditor *ed, long delta);

/* Absolute path of the sidebar's selection, in either view. Returns 0 if
 * there is none; *is_dir may be NULL. */
int sidebar_selection(const SoapEditor *ed, char *out, size_t cap, int *is_dir);

#endif
