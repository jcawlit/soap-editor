# trim-editor

A lean, zero-dependency modal text editor for the terminal, written in C11.
Vim-style modes, an always-available file sidebar, split panes, workspaces,
C syntax highlighting, `:make` with jump-to-error, and an embedded terminal.

## Build

```sh
make            # builds ./trim
make test       # tests under ASan + UBSan
make install    # installs to /usr/local/bin (PREFIX=... to change)
```

Needs only a C compiler and `make` (Linux, WSL, SSH).

## Use

```sh
trim            # browse the current directory
trim src/main.c # edit a file
```

| Keys / command | Action |
|---|---|
| `h j k l`, `w b`, `gg G` | Move |
| `i a o`, `x dd yy p u` | Edit, undo |
| `v V`, `/ n N` | Visual mode, search |
| `Ctrl+h` / `Ctrl+l`, `Tab`, `gt` | Sidebar/panes, file tabs, workspaces |
| `K`, `gd`, `:funcs` | man page, go to definition, list functions |
| `:w :q :e :vs :tabnew` | Save, close, open, split, new workspace |
| `:%s/old/new/g` | Replace |
| `:make`, `:run <cmd>` | Build or run; `Enter` on an error jumps to it |
| `:term`, `:tabterm` | Terminal; `Ctrl+\` returns to NORMAL |
| `:keys` | Edit keybindings (`~/.config/trim/keys.conf`, applied on `:w`) |

Set `NO_COLOR=1` for a colour-free interface. See
[docs/HACKING.md](docs/HACKING.md) to extend it.
