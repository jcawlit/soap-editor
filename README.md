# soap-editor

A lean, zero-dependency modal text editor for the terminal, written in C11.
Vim-style modes, an always-available file sidebar, split panes, workspaces,
C syntax highlighting, `:make` with jump-to-error, and an embedded terminal.

## Build

```sh
make            # builds ./soap
make test       # tests under ASan + UBSan
make install    # installs to /usr/local/bin (PREFIX=... to change)
```

Needs only a C compiler and `make` (Linux, WSL, SSH).

## Use

```sh
soap            # browse the current directory
soap src/main.c # edit a file
```

| Keys / command | Action |
|---|---|
| `h j k l`, `w b`, `gg G` | Move |
| `i a I A o O`, `x dd yy p u` | Edit, undo |
| `10dd`, `5j`, `3x`, `10G` | Counts work on moves and edits (`10G` = line 10) |
| `v V`, `/ n N` | Visual mode, search |
| `=` (visual), `==`, `5==` | Reindent lines (C and other brace languages) |
| `Ctrl+h j k l` | Move between windows (sidebar included, works in terminals) |
| `Tab` / `S-Tab` (or `gt` / `gT`) | Next / previous workspace |
| `:vs`, `:hs`, `Alt+h j k l` | Vertical / horizontal split (a file, or a terminal); move the focused window |
| `>` `<` `+` `-`, `g=` | Resize the window; make all windows equal |
| `:ws rename NAME`, `:ws new` | Name workspaces (shown in the top bar), add more |
| `K`, `gd`, `:funcs` | man page, go to definition, list functions |
| `:w :q :qa :e` | Save, close the window, quit all (`!` discards), open |
| `:%s/old/new/g` | Replace |
| `:make`, `:run <cmd>` | Build or run; `Enter` on an error jumps to it |
| `Ctrl+t`, `:term`, `:tabterm` | Terminal in a new window to run code; `Ctrl+h`/`Ctrl+l` leave it, `:q` closes it |
| `Ctrl+\` then `/ v y p` | In NORMAL a terminal's output is searchable and yankable; `p` types the register into it |
| `Tab` in the `:` prompt | Complete commands, file names (`:e src/ma<Tab>`) and wiki pages |
| `:wiki`, `:wiki <words>` | Offline help and how-tos; search it, `Enter` follows links, `q` goes back |
| `:keys` | Edit keybindings (`~/.config/soap/keys.conf`, applied on `:w`) |

To use `jj` as Escape, run `:keys`, find the `[insert]` section, set
`escape = Esc jj`, and `:w`.

Set `NO_COLOR=1` for a colour-free interface. The wiki pages live in
[docs/wiki](docs/wiki); [docs/HACKING.md](docs/HACKING.md) covers the
architecture.
