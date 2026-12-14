# Changes — what changed in soap, newest first

Each entry says what changed and where to read more. Add one whenever
you change something you can see or use (:wiki wiki shows how).

## 2026-12-13 — Tab completion; copy and paste with terminals

- :wiki hacking is now a full developer guide: debugging, how a key
  press flows, the core types, an API cheat sheet, recipes (keys,
  commands, tool windows, programs, languages, colours, drawing,
  windows, terminals, wiki pages, tests) and gotchas

- Tab in the : prompt completes command names, file names (:e :vs :hs
  :tabnew :run) and wiki pages; several matches are listed in the status
  bar and Tab steps through them. See :wiki commands
- In NORMAL a terminal's output works like a read-only file: move, /
  search, v / V / yy to yank, and the view scrolls back with the cursor.
  p types the yanked text into the program, and yanks paste into file
  windows, so copying works across windows. See :wiki terminal
- Enter on a "file:line:" error in a terminal opens that spot

## 2026-12-13 — jj leaves a terminal

- [term] keys can be sequences: `term_leave = C-\ jj` leaves a terminal
  with jj, erasing the first j with Backspace. See :wiki keybindings
- The keybindings wiki page is back in the repository (it was left out
  by mistake)

## 2026-12-13 — renamed to soap; Tab switches workspaces

- trim is now soap: the command is `soap`, the repository is
  github.com/jcawlit/soap-editor, and keys are read from
  ~/.config/soap/keys.conf (copy your old ~/.config/trim one there)
- Tab / S-Tab go to the next / previous workspace, like gt / gT.
  window_next / window_prev (and the old tab_next / tab_prev names)
  still exist, with no key by default. See :wiki windows

## 2026-12-13 — one thing per window, :vs / :hs, :qa

- Windows no longer have tabs: each window shows one file, terminal
  or tool. :e replaces it, but never over unsaved changes (:e! to
  discard) and never over a running terminal. See :wiki windows
- Tab / S-Tab cycle windows (changed again in the entry above)
- :vs [path] (vertical split, a window to the right) and :hs [path]
  (horizontal split, below). No path: a terminal. :sp is gone
- :tabterm always opens a new workspace with a terminal; Ctrl+t and
  :term open a new window, or a new workspace when 6 are open
- :qa quits soap (refuses with unsaved changes); :qa! discards them
- Tools (wiki, K, :funcs, :run / :make output) get a window of their
  own, reused per kind; q closes it
- This page

## 2026-12-13 — tiling windows, workspaces, Alt keys, wiki colours

- Up to 6 windows per workspace in up to 3 columns; Ctrl+t adds one
  beside, then below. See :wiki windows
- Resize: > < (wider / narrower), + - (taller / shorter), g= (equal)
- Alt+h/j/k/l moves the focused window; Ctrl+h/j/k/l moves focus,
  the sidebar included, from terminals too
- :ws rename NAME (:ws rn) names a workspace in the top bar; :ws new,
  :ws N, :ws close
- Markdown colours in .md files and the wiki: headings, `code`, and
  underlined blue links. In the wiki, q goes back a page
- soap inside a soap terminal keeps its 24-bit colours
- keys.conf: M-x names Alt keys; :keys adds missing sections (such as
  [insert], which jj needs) to an older file

## 2026-12-13 — the wiki

- :wiki: offline pages compiled into soap, search (:wiki WORDS), and
  how-tos for changing keys and adding pages. See :wiki wiki

## 2026-12-13 — counts, INSERT keys, reindent, Ctrl+t

- Counts: 10dd, 3x, 5j, 12G
- keys.conf [insert] section: escape = Esc jj
- = in VISUAL and == in NORMAL reindent C-style code
- Ctrl+t opens a terminal

## 2026-12-10 — first release

- Modal editing (NORMAL, INSERT, VISUAL), sidebar file tree, undo
- :keys remappable keybindings, syntax highlighting
- K man pages, gd go to definition, :funcs
- :make / :run with jump-to-error, :term terminal
