/* commands.c — ':' commands. To add one: write cmd_xxx(), add a table row. */
#include "commands.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "editor.h"
#include "editor_rescue.h"
#include "review.h"
#include "editor_paths.h"
#include "editor_term.h"
#include "keymap.h"
#include "settings.h"
#include "syntax.h"

/* ---- keys.conf glue: :keys, :keys reset, reload on save ------------------------------ */

static int keys_path(SoapEditor *ed, char *out, size_t cap)
{
    if (keymap_config_path(out, cap) < 0) {
        editor_error(ed, "Cannot locate keys.conf: %s", strerror(errno));
        return -1;
    }
    return 0;
}

/* Is `b` the user's keys.conf? (Buffer paths are already normalized.) */
static int is_keys_file(const Buffer *b)
{
    char path[1024];
    if (keymap_config_path(path, sizeof path) < 0)
        return 0;
    char *norm = layout_normalize_path(path); /* owned here */
    int same = norm && strcmp(norm, b->path) == 0;
    free(norm);
    return same;
}

/* Hot-reload: validate the saved text into a temporary keymap, then swap. */
static int reload_keys(SoapEditor *ed, const Buffer *b)
{
    KeyConfError err;
    size_t len;
    const Line *last = buffer_line(b, b->nlines - 1);
    char *text = buffer_get_range(b, (Pos){ 0, 0 }, (Pos){ b->nlines - 1, last->len }, &len);
    int rc = text ? keymap_apply_text(ed, text, &err) : -1;
    if (!text)
        err = (KeyConfError){ 0, "out of memory" };
    free(text);
    if (rc < 0)
        keymap_report_error(ed, &err);
    else
        editor_msg(ed, "Keybindings reloaded");
    return rc;
}

/* Save the current file; saving keys.conf also applies it. */
static int save_current(SoapEditor *ed, int force)
{
    if (editor_save(ed, force) < 0)
        return -1;
    Buffer *b = editor_buf(ed);
    return is_keys_file(b) ? reload_keys(ed, b) : 0;
}

static int write_default_keys(SoapEditor *ed, const char *path);

static int keys_reset(SoapEditor *ed, const char *path)
{
    if (write_default_keys(ed, path) < 0)
        return -1;
    keymap_init(ed);
    char *norm = layout_normalize_path(path); /* owned here */
    Buffer *b = norm ? layout_find_buffer(&ed->layout, norm) : NULL;
    free(norm);
    if (b && buffer_load(b, b->path) < 0) { /* refresh the open keys.conf tab */
        editor_error(ed, "Cannot reload %s: %s", path, strerror(errno));
        return -1;
    }
    editor_msg(ed, "Keybindings reset to defaults");
    return 0;
}

static int cmd_keys(SoapEditor *ed, const CmdArgs *a)
{
    char path[1024];
    struct stat st;
    size_t n = strlen(a->args);
    while (n && a->args[n - 1] == ' ')
        n--;
    if (keys_path(ed, path, sizeof path) < 0)
        return -1;
    if (n == 5 && strncmp(a->args, "reset", 5) == 0)
        return keys_reset(ed, path);
    if (n) {
        editor_error(ed, "Usage: :keys  or  :keys reset");
        return -1;
    }
    int upgraded = 0;
    if (stat(path, &st) < 0 ? write_default_keys(ed, path) < 0
                            : keymap_upgrade_file(path, &upgraded) < 0) {
        editor_error(ed, "Cannot update %s: %s", path, strerror(errno));
        return -1;
    }
    Buffer *open = layout_find_buffer(&ed->layout, path);
    if (upgraded && open && !open->dirty)
        buffer_load(open, open->path);           /* show the added sections */
    if (editor_open(ed, path, 0) < 0)
        return -1;
    editor_set_mode(ed, MODE_NORMAL);
    if (upgraded)
        editor_msg(ed, "Added new sections (e.g. [insert]) to keys.conf  ·  :w applies edits");
    else
        editor_msg(ed, "Edit, then :w to apply  ·  :keys reset restores the defaults");
    return 0;
}

/* ---- file commands ------------------------------------------------------------------- */

static int path_arg(SoapEditor *ed, const CmdArgs *a, char *out, size_t cap);

static int cmd_write(SoapEditor *ed, const CmdArgs *a)
{
    if (!*a->args)
        return save_current(ed, a->bang);
    Buffer *b = editor_buf(ed);
    if (!b || b->kind != BUF_FILE) {
        editor_error(ed, "No file buffer to write");
        return -1;
    }
    char path[4096];
    if (path_arg(ed, a, path, sizeof path) <= 0)
        return -1;
    char *full = layout_normalize_path(path);
    if (!full) {
        editor_error(ed, "Out of memory");
        return -1;
    }
    struct stat st;
    if (!a->bang && strcmp(full, b->path) != 0 && stat(full, &st) == 0) {
        editor_error(ed, "File exists: %s  (:w! to overwrite)", path);
        free(full);
        return -1;
    }
    if (buffer_set_path(b, full) < 0) {
        free(full);
        editor_error(ed, "Out of memory");
        return -1;
    }
    free(full);
    b->syntax = syntax_for_path(b->path);
    b->hl_valid = 0;
    buffer_detect_indent(b);
    if (save_current(ed, 1) < 0)
        return -1;
    tree_rescan(&ed->tree);
    tree_select_path(&ed->tree, b->path);
    return 0;
}

/* :wa — save every changed file in every window and workspace. */
static int cmd_write_all(SoapEditor *ed, const CmdArgs *a)
{
    size_t saved = 0, failed = 0;
    size_t it = 0;
    for (Buffer *b; (b = layout_next_buffer(&ed->layout, &it));) {
        if (b->kind != BUF_FILE || !b->dirty)
            continue; /* also skips a buffer shown twice, once saved */
        if (editor_write(ed, b, a->bang) < 0) {
            failed++; /* the message says why */
            continue;
        }
        saved++;
        if (is_keys_file(b) && reload_keys(ed, b) < 0)
            return -1;
    }
    if (failed)
        return -1;
    editor_msg(ed, "%zu file%s written", saved, saved == 1 ? "" : "s");
    return 0;
}

/* :wqa — save everything, then quit. */
static int cmd_write_quit_all(SoapEditor *ed, const CmdArgs *a)
{
    if (cmd_write_all(ed, a) < 0)
        return -1;
    return editor_quit_all(ed, a->bang);
}

static int cmd_quit(SoapEditor *ed, const CmdArgs *a)
{
    return editor_close_view(ed, a->bang);
}

static int cmd_review(SoapEditor *ed, const CmdArgs *a)
{
    if (strcmp(a->args, "start") == 0)
        return review_start(ed);
    return review_open(ed);
}

static int cmd_recover(SoapEditor *ed, const CmdArgs *a) { return rescue_recover(ed, a->bang); }

static int cmd_quit_all(SoapEditor *ed, const CmdArgs *a)
{
    return editor_quit_all(ed, a->bang);
}

/* A keys.conf that fails to apply stays open so the error can be fixed. */
static int cmd_write_quit(SoapEditor *ed, const CmdArgs *a)
{
    if (editor_buf(ed) && save_current(ed, a->bang) < 0)
        return -1;
    return editor_close_view(ed, a->bang);
}

/* The path in `a`, resolved from the focused window. 1 if there is one, 0 if
 * nothing was typed, -1 on error. :e! alone means the current file. */
static int path_arg(SoapEditor *ed, const CmdArgs *a, char *out, size_t cap)
{
    char typed[SOAP_PROMPT_MAX];
    size_t n = strlen(a->args);
    while (n && a->args[n - 1] == ' ')
        n--;
    const Buffer *cur = editor_buf(ed);
    if (n == 0 && a->bang && cur && cur->kind == BUF_FILE)
        return (size_t)snprintf(out, cap, "%s", cur->path) < cap ? 1 : -1;
    if (n == 0)
        return 0;
    snprintf(typed, sizeof typed, "%.*s", (int)n, a->args);
    return path_resolve(ed, typed, PATH_EXISTING, out, cap) < 0 ? -1 : 1;
}

static int open_path(SoapEditor *ed, const char *path, int bang)
{
    if (editor_open(ed, path, bang) < 0)
        return -1;
    editor_set_mode(ed, MODE_NORMAL);
    return 0;
}

static int cmd_edit(SoapEditor *ed, const CmdArgs *a)
{
    char path[4096];
    int r = path_arg(ed, a, path, sizeof path);
    if (r == 0)
        editor_error(ed, "Usage: :e <path>  (or :e! to reread this file)");
    return r > 0 ? open_path(ed, path, a->bang) : -1;
}

/* :vs / :hs [path] — a new window to the right / below showing path, or a
 * terminal when no path is given. */
static int split(SoapEditor *ed, const CmdArgs *a, SplitDir dir)
{
    if (!*a->args)
        return editor_term_open(ed, dir == SPLIT_RIGHT ? TERM_RIGHT : TERM_BELOW);
    char path[4096]; /* before the split: relative to the window we are in */
    CmdArgs plain = { .args = a->args };
    if (path_arg(ed, &plain, path, sizeof path) <= 0)
        return -1;
    if (layout_split(&ed->layout, dir) < 0) {
        editor_error(ed, "%d windows is the most: :q one first", LAYOUT_MAX_PANES);
        return -1;
    }
    editor_set_mode(ed, MODE_NORMAL);
    if (open_path(ed, path, a->bang) == 0)
        return 0;
    char err[sizeof ed->msg];
    snprintf(err, sizeof err, "%s", ed->msg); /* keep the reason, drop the new window */
    editor_close_view(ed, 1);
    editor_error(ed, "%s", err);
    return -1;
}

static int cmd_vsplit(SoapEditor *ed, const CmdArgs *a) { return split(ed, a, SPLIT_RIGHT); }
static int cmd_hsplit(SoapEditor *ed, const CmdArgs *a) { return split(ed, a, SPLIT_BELOW); }

static int cmd_tabnew(SoapEditor *ed, const CmdArgs *a)
{
    char path[4096];
    CmdArgs plain = { .args = a->args };
    int has_path = path_arg(ed, &plain, path, sizeof path);
    if (has_path < 0)
        return -1;
    if (layout_tabnew(&ed->layout) < 0) {
        editor_error(ed, "At most %d workspaces", LAYOUT_MAX_WORKSPACES);
        return -1;
    }
    editor_set_mode(ed, MODE_NORMAL);
    if (has_path)
        return open_path(ed, path, a->bang);
    editor_msg(ed, "Workspace %zu  ·  :e <path> or pick a file in the sidebar",
               ed->layout.active + 1);
    return 0;
}

/* name, handler, help, accepts '%' */
static const Command commands[] = {
    { "w",      cmd_write,      "Save (:w! overwrites a file changed on disk)", 0 },
    { "q",      cmd_quit,       "Close the window (:q! discards changes)",    0 },
    { "qa",     cmd_quit_all,   "Quit soap (:qa! discards unsaved changes)",  0 },
    { "wq",     cmd_write_quit, "Save and close the window",                  0 },
    { "x",      cmd_write_quit, "Save and close the window (alias for :wq)",  0 },
    { "wa",     cmd_write_all,  "Save every changed file",                    0 },
    { "wqa",    cmd_write_quit_all, "Save every changed file and quit soap",  0 },
    { "e",      cmd_edit,       "Show a file in this window: :e path (:e! rereads)", 0 },
    { "vs",     cmd_vsplit,     "Vertical split: window to the right, :vs [path]", 0 },
    { "vsplit", cmd_vsplit,     "Vertical split (alias for :vs)",             0 },
    { "hs",     cmd_hsplit,     "Horizontal split: window below, :hs [path]", 0 },
    { "sp",     cmd_hsplit,     "Horizontal split (alias for :hs)",           0 },
    { "split",  cmd_hsplit,     "Horizontal split (alias for :hs)",           0 },
    { "tabnew", cmd_tabnew,     "Open a new, empty workspace",                0 },
    { "workspace", cmd_workspace, "Workspaces: :ws rename NAME, new, N, close", 0 },
    { "ws",     cmd_workspace,  "Short for :workspace",                       0 },
    { "vibe",   cmd_vibe,       "Work through an agent: it, its docs and a shell, :vibe [DIR] [program]", 0 },
    { "cd",     cmd_cd,         "This workspace works in DIR: :cd DIR, :cd (the terminal's folder), :cd -", 0 },
    { "s",      cmd_substitute, "Replace on the line / selection; :%s whole file", 1 },
    { "grep",   cmd_grep,       "Search all files: :grep text, :grep text -- *.c",  0 },
    { "find",   cmd_find,       "Find a file by a few letters: :find [text]", 0 },
    { "review", cmd_review,     "What the agent changed (:review start: count from now on)", 0 },
    { "recover", cmd_recover,   "Unsaved edits from when soap was cut off (:recover! drops them)", 0 },
    { "create", cmd_create,     "New file (or folder/): :create path",        0 },
    { "rename", cmd_rename,     "Rename or move: :rename old new",            0 },
    { "delete", cmd_delete,     "Delete a file or empty folder: :delete path", 0 },
    { "funcs",  cmd_funcs,      "List C functions in the file; Enter jumps",  0 },
    { "make",   cmd_make,       "Run make [args] in the workspace root",      0 },
    { "run",    cmd_run,        "Run a program, output in a window",          0 },
    { "term",   cmd_term,       "Open a terminal ($SHELL) in a new window",   0 },
    { "tabterm", cmd_tabterm,   "A terminal in a new workspace; :tabterm DIR works in DIR", 0 },
    { "keys",   cmd_keys,       "Edit keybindings (:keys reset restores them)", 0 },
    { "theme",  cmd_theme,      "Switch colour theme (:theme to list)",       0 },
    { "set",    cmd_set,        "Options: nu/nonu rnu/nornu wrap/nowrap ts=N et/noet", 0 },
    { "needs",  cmd_needs,      "Which workspace waits for you, has finished, is at work", 0 },
    { "tips",   cmd_tips,       "How to get things done, one tip at a time: :tips [word]", 0 },
    { "wiki",   cmd_wiki,       "Offline help: :wiki, :wiki PAGE, :wiki WORDS", 0 },
};

/* Write default keys.conf, with this table as its [commands] reference. */
static int write_default_keys(SoapEditor *ed, const char *path)
{
    KeyConfNote notes[sizeof commands / sizeof commands[0]];
    for (size_t i = 0; i < sizeof commands / sizeof commands[0]; i++)
        notes[i] = (KeyConfNote){ commands[i].name, commands[i].help };
    if (keymap_write_defaults(path, notes, sizeof notes / sizeof notes[0]) < 0) {
        editor_error(ed, "Cannot write %s: %s", path, strerror(errno));
        return -1;
    }
    return 0;
}

const Command *commands_table(size_t *count)
{
    *count = sizeof commands / sizeof commands[0];
    return commands;
}

const Command *commands_find(const char *name)
{
    for (size_t i = 0; i < sizeof commands / sizeof commands[0]; i++)
        if (strcmp(commands[i].name, name) == 0)
            return &commands[i];
    return NULL;
}

/* Parse "['<,'>][%]name[!] [args]" and dispatch through the table. */
int commands_execute(SoapEditor *ed, const char *line)
{
    CmdArgs a = { 0 };
    char name[32];
    size_t n = 0;
    while (*line == ' ' || *line == ':')
        line++;
    if (commands_skip_range(ed, &line) < 0)
        return -1;
    if (commands_goto_line(ed, line))
        return 0;
    if (*line == '%') {
        a.whole_file = 1;
        line++;
    }
    while (isalpha((unsigned char)*line) && n + 1 < sizeof name)
        name[n++] = *line++;
    name[n] = '\0';
    if (*line == '!') {
        a.bang = 1;
        line++;
    }
    while (*line == ' ')
        line++;
    a.args = line;
    if (n == 0 && !a.whole_file && !*line)
        return 0; /* empty command line */

    const Command *c = commands_find(name);
    if (!c) {
        editor_error(ed, "Not an editor command: %s", name[0] ? name : line);
        return -1;
    }
    if (a.whole_file && !c->allows_range) {
        editor_error(ed, ":%s does not take a range", c->name);
        return -1;
    }
    return c->fn(ed, &a);
}
