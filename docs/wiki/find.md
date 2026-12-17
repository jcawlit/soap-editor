# Find — open files by name, search in a file or in the whole project

    Ctrl+f     find a file by a few letters of its name (also :find)
    /text      search in this file; n next, N previous
    :grep text search every file in the project
    gr         every use of the word under the cursor, in all files
    Alt+n      next result of :grep, gr or :make; Alt+p the previous
    :42        go to line 42 (:$ the last line)

## Ctrl+f — the file finder

Type letters that appear in the path in that order; they need not be
next to each other: "edgit" finds src/editor_git.c. Matches in the
file's own name come first. Capitals only match capitals; small letters
match both. Spaces are ignored.

    Enter            open it in this window
    Ctrl+v           open it in a new window to the right
    Ctrl+s           open it in a new window below
    Down Up          choose another match (Tab / S-Tab, Ctrl+n / Ctrl+p
                     and Ctrl+j / Ctrl+k too)
    Esc              cancel

It lists the files under the sidebar's top folder: in a git repository
the ones git knows plus new ones it does not ignore, elsewhere all of
them except .git, node_modules, build and .cache. The list is made each
time you open the finder. `:find text` opens it with text filled in.

## / — search as you type

The cursor moves to the first match while you type, and every match on
the screen is highlighted. Enter keeps it, Esc goes back to where you
were.

    /word      small letters match any case: word Word WORD
    /Word      with a capital it must match exactly
    n  N       next / previous match
    Esc        (in NORMAL) stop highlighting; n shows it again

The search is plain text, not a regex. It works in terminal windows
too (Ctrl+\ first). :s always matches exactly.

## :grep and gr — search the whole project

`:grep needle` looks for text (`:grep needle -- *.c` only in those
files, see :wiki commands). gr looks for the word under the cursor: the
whole word, in exactly this case, in any language. The results:

    uses of needle
    src/a.c  (2)
         1  int needle;
         3    needle();
    [2 matches in 1 file]

In the list:

    n  p       show the next / previous result in the code window; you
               stay in the list. 5n goes five on
    Enter      go there (on a file's name: to its first result)
    Ctrl+o     back to where you were
    q          close the list

In any window, also in the code:

    Alt+n      go to the next result
    Alt+p      go to the previous one

These work for the errors of :make and :run too. ▸ marks the result you
are at. After a / search in the list, n and N belong to that search
until Esc. The list belongs to its workspace; a new search replaces it.

Where it looks: the same files as Ctrl+f, so nothing .gitignore names.
Files that are open are searched as you see them, saved or not. Left
out are binary files, links and files over 4 MiB; the last line says so
if there was a big one. It stops at 5000 matches and 100000 files.

You can go on working while it searches a big project: results appear
as they are found, and Ctrl+c stops it.

## Change it yourself

- Other keys: `:keys`, find_file, search, search_next, search_prev and
  clear_search (:wiki keybindings). The keys inside the finder are
  fixed: find_keys[] in src/keymap.c.
- What ranks first: the enum at the top of src/fuzzy.c (a run of
  letters, the start of a word, a match in the file's name).
- Folders skipped without git: skip_dir() in src/project.c.
- Keys for results: find_uses, result_next and result_prev in `:keys`;
  what n and p do in the list: results_view_action() in src/results.c.
- Limits of :grep: the top of src/editor_grep.c; how a result looks:
  add_row() in src/grep.c, results_line() in src/syntax.c.
- How many rows it shows: LIST_ROWS in src/editor_find.c; how a row
  looks: src/render_find.c.
- Colours: search and find_match in src/theme.h.
- When search ignores case: search_ignores_case() in src/search.c.
