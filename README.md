# soap-editor

A lean, zero-dependency modal text editor for the terminal, written in C11.
Vim-style modes, an always-available file sidebar, split panes, workspaces,
a file finder, syntax highlighting (C, Python, JS/TS, JSON, shell, Markdown),
git status, staging and changed-line marks, `:make` with jump-to-error,
embedded terminals that tell you when a coding agent or a build needs you, and
a review of what the agent changed, change by change (`Alt+r`).

## Build

```sh
make            # builds ./soap
make test       # tests under ASan + UBSan
make install    # installs to /usr/local/bin (PREFIX=... to change)
```

Needs only a C compiler and `make` (Linux, WSL, SSH). `:ai` also runs `curl`.

## Use

```sh
soap            # browse the current directory
soap src/main.c # edit a file
```

| Keys / command | Action |
|---|---|
| `h j k l`, `w b e`, `0 ^ $`, `gg G` | Move |
| `%`, `f t F T` + char, `; ,` | Matching bracket, jump to a character on the line |
| `i a I A o O`, `x dd yy p P u` | Edit, paste the last yank after / before, undo |
| `gp gP` | Paste what you deleted last |
| `r R`, `D C cc`, `J` | Replace a character / REPLACE mode, delete or change to end of line / the line, join lines |
| `d c y` + motion or `iw aw i" i( i{ ...` | Operators: `dw`, `cw`, `ciw`, `di"`, `da(`, `d3j` |
| `Ctrl+o` / `Ctrl+p` | Jump back / forward (after `gg G / n % gd`, `:grep`) |
| `10dd`, `5j`, `3x`, `10G` | Counts work on moves and edits (`10G` = line 10) |
| `v V` | Visual mode (`viw`, `c`, `p` over the selection); `J K` move the lines, `H L` shift them, `:s/old/new/g` replaces in the selection |
| `/ n N` | Search as you type, matches highlighted; `Esc` clears them |
| `Ctrl+f`, `:find` | Find a file by a few letters of its name |
| `.`, `:42` | Repeat the last change; go to line 42 |
| `]c` `[c` | Next / previous line changed since the last commit |
| `:grep text` | Search every file in the project (`:grep text -- *.c` only those); `n` / `p` in the list show the results, `Enter` opens one |
| `gr` | Every use of the word under the cursor, in all files |
| `Alt+n` / `Alt+p` | Next / previous result of `:grep`, `gr` or `:make`, from any window |
| `Up` / `Down` in `:` and `/` | Earlier commands and searches |
| `=` (visual), `==`, `5==` | Reindent lines (C and other brace languages) |
| `Alt+h j k l` (or `Ctrl+`) | Move between windows, from any mode (sidebar included); you arrive in NORMAL, `i` types (in a terminal too) |
| `Alt+o`, `Alt+z` | Previous window, zoom the window |
| `Alt+u` / `Alt+i`, `Alt+1`..`9` | Previous / next workspace, workspace 1..9, from any mode |
| `Alt+e`, `Alt+;` | Stop typing (in a terminal: again to type on); the `:` prompt, from any mode |
| `:needs`, `Alt+w` | What needs me? A popup with every workspace: waiting for you, finished, at work, and the last thing it said (`:wiki windows`) |
| `:tips [word]` | A popup with one tip at a time on how to get things done (`:wiki tips`) |
| `gcc`, `5gcc`, `gc` (visual) | Comment lines out, or back in |
| `:vibe [DIR] [agent]`, `Alt+m` | A workspace with your agent, the docs it writes and a shell, in DIR if given (`Tab` completes it); pick a doc (`:wiki vibe`) |
| `Tab` / `S-Tab` (or `gt` / `gT`) | Next / previous workspace |
| `:vs`, `:hs`, `Alt+Shift+h j k l` | Vertical / horizontal split (a file, or a terminal); move the focused window |
| `>` `<` `+` `-`, `g=` | Resize the window; make all windows equal |
| `:ws rename NAME`, `:ws new` | Name workspaces (shown in the top bar), add more |
| `:cd DIR`, `:cd`, `:tabterm DIR`, sidebar `C` `-` | Make this workspace work in another folder (sidebar, `Ctrl+f`, `:grep`, git, terminals); `:cd` alone takes the terminal's folder |
| `K`, `gd`, `:funcs` | man page, go to definition, list functions |
| `:w :wa :q :qa :e` | Save, save all, close the window, quit all (`!` discards), open (paths are relative to the window you are in) |
| Sidebar `a r d R`, `:create :rename :delete` | New file / folder, rename, delete, reread |
| Sidebar `c s v` | git: list the changes, stage / unstage, show the diff (`:wiki git`) |
| Yank, `p` / `Ctrl+Shift+V` | Yanks go to the system clipboard, and `p` pastes what another program copied since (`wl-clipboard`, `xclip`, `xsel`); terminal paste arrives as text |
| `:recover` | Bring back unsaved text after soap was cut off (closed terminal, lost connection); there are no swap files |
| `:%s/old/new/g` | Replace |
| `:make`, `:run <cmd>` | Build or run; `Enter` on an error jumps to it |
| `Ctrl+t`, `:term`, `:tabterm` | Terminal in a new window to run code; `Alt+h`/`Alt+l` leave it and come back, `i` types again, `:q` closes it |
| `Alt+e` (or `Ctrl+\`) then `/ v y p` | In NORMAL a terminal's output is searchable and yankable; `p` types the register into it |
| `Alt+r`, then `a x A L X u`, `n p` | Review what the agent in a terminal changed since you wrote to it: accept, reject, the file, everything, undo (`:wiki review`) |
| `Tab` in the `:` prompt | Complete commands, file names (`:e src/ma<Tab>`) and wiki pages |
| `:wiki`, `:wiki <words>` | Offline help and how-tos; search it, `Enter` follows links, `q` goes back |
| `:ai` | The rows from here to `gal` are its own AI mode: experimental, and paused for now |
| `:ai`, write, `Enter` (`\` `Enter` for a new line); `Ctrl+c` | Chat with a model (OpenRouter or a local server), send, stop; `/model`, `/compact`, `/term`, `/spawn`, `/land all`, `@all` and more in the Prompt; `:ai inspect` shows what is sent (`:wiki ai`, then `ai-setup`, `ai-brief`, `ai-review`, `ai-run`, `ai-squad`) |
| `@file` in the Prompt, `gac`, `gam`, `za` | Pin files, list the pins, switch RUN / SCOPE mode, open a tool call |
| `:ai diff`: `a` `x` `r` `A`, `]c` `[c`, `gf` | Review the model's edits: accept, reject, reject and say why, accept the file. It works in a git worktree of its own; what you accept is written to your files, not staged |
| `Enter` on an empty Prompt, `/go`; `/run <task>` | SCOPE mode answers and writes a Mission Brief (`:ai brief`) that you edit; Go launches it in RUN mode, where the model starts anew with just the Brief. `/run` launches a task at once |
| `gm` | Show or hide Mission & Map, left of the viewer, Transcript and Prompt (hidden below 120 columns); with several agents it lists the Squad, `1`–`6` puts one in focus |
| `gal`, `gax`; `:ai resume` | Accept all its edits, or drop them all; go on with those an earlier session left |
| `RUN?` at the bottom: `y` `s` `n` | The model asks to run a command line: once, add it to the mission's scope, no. It runs with /bin/sh in the model's copy; what may run without asking is in `~/.config/soap/ai.conf` and the Mission Brief, and the network, paths outside and secrets always ask. `Ctrl+c` stops it |
| `:keys` | Edit keybindings (`~/.config/soap/keys.conf`, applied on `:w`) |

To use `jj` as Escape, run `:keys`, find the `[insert]` section, set
`escape = Esc jj`, and `:w`.

Set `NO_COLOR=1` for a colour-free interface. The wiki pages live in
[docs/wiki](docs/wiki); [docs/HACKING.md](docs/HACKING.md) covers the
architecture.
