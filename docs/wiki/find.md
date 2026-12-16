# Find — open files by name, search in a file, search the project

    Ctrl+f     find a file by a few letters of its name (also :find)
    /text      search in this file; n next, N previous
    :grep text search every file in the project (:wiki commands)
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

## Change it yourself

- Other keys: `:keys`, find_file, search, search_next, search_prev and
  clear_search (:wiki keybindings). The keys inside the finder are
  fixed: find_keys[] in src/keymap.c.
- What ranks first: the enum at the top of src/fuzzy.c (a run of
  letters, the start of a word, a match in the file's name).
- Folders skipped without git: skip_dir() in src/editor_find.c.
- How many rows it shows: LIST_ROWS in src/editor_find.c; how a row
  looks: src/render_find.c.
- Colours: search and find_match in src/theme.h.
- When search ignores case: search_ignores_case() in src/search.c.
