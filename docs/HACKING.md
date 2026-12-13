# Hacking on trim

trim keeps all of its runtime state in one `TrimEditor` struct (`src/trim.h`) and
passes it to every function as `TrimEditor *ed`. Each module has one job, and
dependencies run in one direction only:

```
main.c ─► keymap.c ─► actions_*.c ─► commands.c ─► editor.c ─► layout.c ─► buffer.c / undo.c
   │          │            │             │                │                  ▲
   │          └─► keyconf.c ◄────────────┘ (via keymap.h)  │   motion.c, search.c
   │                       ├─► lookup.c ─► runner.c        │   tree.c, syntax.c (standalone)
   │                       └─► editor_term.c ──────────────┴─► termpane.c ─► vterm.c
   ├─► render.c, render_text.c, render_term.c ─► editor.c, syntax.c, vterm.c
   └─► term.c
```

| File | Owns | Never touches |
|---|---|---|
| `buffer.c`, `buffer_cursor.c`, `undo.c` | Lines, cursor, dirty flag, load/save, undo/redo snapshots | Terminal, layout, modes |
| `motion.c` | `h j k l w b 0 $ gg G` on a Buffer | Modes, screen |
| `search.c` | Literal `/` search, `:s` parsing and replacing | Editor state |
| `tree.c` | Directory scanning, the collapsible tree, the flattened `visible` list | Editing, terminal |
| `layout.c` | Workspaces → panes → tabs, ref-counted buffers, per-tab cursors. A tab holds a `Buffer` or a `TermPane` and owns its terminal | ANSI, drawing |
| `editor.c` | Editor lifecycle, open/save/close, messages, geometry, scrolling | Key decoding |
| `commands.c`, `commands_tools.c` | The `:` command table. `commands_tools.c` holds `:funcs`, `:make`, `:run`, `:term` and `:tabterm` | Key handling |
| `keymap.c`, `keymap_conf.c` | The remappable action table, fixed prompt keys, dispatch (counts, INSERT sequences); `keymap_conf.c` does the `keys.conf` file I/O | What actions do |
| `keyconf.c`, `keyconf_write.c` | `keys.conf` format: key names, parsing, validation, lockout rules, serializing (pure, no I/O) | Files, terminal, editor state |
| `actions_motion.c`, `actions_edit.c`, `actions_ui.c`, `actions_tools.c` | What each key does (`actions_tools.c`: `K`, `gd`, `Enter`, `q`, `term_leave`) | Which key triggers it |
| `indent.c`, `actions_indent.c` | Brace-based reindenting for `=` / `==` (`indent.c` is pure) | Files, terminal |
| `syntax.c` | Highlighting: one `SyntaxDef` table per language, a pure line tokenizer, and the per-line `in_comment` state | Drawing, files |
| `lookup.c` | Man pages, C definition search, the `:funcs` list. The matchers are pure string functions | Editor state |
| `runner.c` | Runs programs with `fork` + `pipe` + `execvp` (never a shell), captures output, splits argv, parses `file:line:col:` | Editor state, terminal |
| `vterm.c`, `vterm_csi.c` | The VT100/xterm emulator: byte parser, cell grid, scrollback ring, resize (pure, no I/O) | Processes, files, drawing |
| `termpane.c` | A shell on a pty: `forkpty`, non-blocking reads, key encoding, `TIOCSWINSZ`, SIGHUP + reaping | Editor state |
| `editor_term.c` | Terminal tabs in the editor: where `:term` opens, TERM-mode switching on focus, scrollback | Drawing, the pty |
| `theme.h` | Every colour | Everything else |
| `term.c` | Raw mode, alternate screen, key decoding, signal cleanup, the SIGWINCH self-pipe | Editor state |
| `render.c`, `render_text.c`, `render_term.c` | Turns state into one ANSI string per frame (read-only). `render_text.c` draws buffer text, highlighting and selection; `render_term.c` draws terminal cells | Mutating state |
| `main.c` | Argument parsing and the `poll()` event loop | Everything else |

The rules: use bounded `snprintf` (never `strcpy`, `sprintf` or `strcat`), check
every allocation and syscall, and keep functions short. Every build uses
`-Wall -Wextra -Werror -Wpedantic`, and `make test` must pass cleanly under
ASan and UBSan.

## How to add a `:` command

Say you want `:upper`, which upper-cases the current line.

1. In `src/commands.c`, write the handler:

   ```c
   static int cmd_upper(TrimEditor *ed, const CmdArgs *a)
   {
       (void)a;
       Buffer *b = editor_buf(ed);
       if (!b || buffer_snapshot(b) < 0)   /* snapshot first = undoable */
           return -1;
       Line *l = &b->lines[b->cur.row];
       for (size_t i = 0; i < l->len; i++)
           l->s[i] = (char)toupper((unsigned char)l->s[i]);
       b->dirty = 1;
       editor_msg(ed, "Upper-cased line %zu", b->cur.row + 1);
       return 0;
   }
   ```

2. Add one row to the `commands[]` table:

   ```c
   { "upper", cmd_upper, "Upper-case the current line", 0 },
   ```

`CmdArgs` already gives you `args` (the text after the name), `bang` (set for
`:upper!`) and `whole_file` (set for `:%upper`, but only if the row's last
field is `1`).

## How to add a keybinding

Say you want `J` to join the next line onto the current one.

1. Declare `void act_join(TrimEditor *ed);` in `src/actions.h`, then implement
   it in `src/actions_edit.c`:

   ```c
   void act_join(TrimEditor *ed)
   {
       Buffer *b = editor_buf(ed);
       if (!b || b->cur.row + 1 >= b->nlines || buffer_snapshot(b) < 0)
           return;
       b->cur.col = buffer_line(b, b->cur.row)->len;
       buffer_delete_char(b, 1);          /* deleting at EOL joins */
   }
   ```

2. Add one row to the `actions[]` table in `src/keymap.c`:

   ```c
   /* name     function   modes  keys  help */
   { "join",   act_join,  N,     "J",  "Join lines" },
   ```

`modes` is any combination of `N` (NORMAL), `V` (VISUAL) and `T` (sidebar).
`keys` uses the same names as `keys.conf` (`"gg"`, `"C-r"`, `"S-Tab"`,
`"h Left"` for two keys). Dispatch waits while the keys typed so far are a
prefix of some binding, so sequences like `"gx"` work automatically.

That's all. The action shows up in newly generated `keys.conf` files (`:keys`,
`:keys reset`). Existing user files pick it up too, because actions missing
from the file keep their default keys. A test asserts that every row has a
unique name, a function, modes and help text, and that the defaults pass the
same validation as user files (duplicates, keys that block a longer sequence,
lockout).

INSERT-mode and `:`/`/` prompt keys are not remappable. They live in the
fixed `insert_keys` and `prompt_keys` tables in the same file.

## How keys.conf is wired

- `keyconf.c` is pure. `keyconf_load(schema, text, &out, &err)` binds the
  defaults from the action table, applies `text` on top, then validates.
  `keyconf_serialize()` writes the file back out. Both can be unit-tested with
  plain strings.
- `keymap.c` owns the schema (the action table plus the lockout `required[]`
  rules), the live `ed->keys`, and the file I/O. `keymap_apply_text()` loads into a
  temporary `KeyConf` and copies it into `ed->keys` only if validation passes.
- `commands.c` implements `:keys` and `:keys reset`. After `:w`/`:wq` it also
  calls `reload_keys()` when the saved file is `keys.conf`.
  The `[commands]` reference section is generated from the `commands[]` table,
  so new `:` commands are listed automatically.

## How syntax highlighting works

- `syntax_for_path()` picks a `SyntaxDef` by file name when a file is opened
  (`editor_open`) and stores it in `Buffer.syntax`.
- Each `Line` has a one-byte `in_comment`: is the line's start inside a `/* */`
  comment? `Buffer.hl_valid` counts how many leading lines have a correct
  value. Every edit lowers it to the edited row (`touched()` in `buffer.c`),
  and undo/reload reset it to 0.
- `editor_scroll()` calls `syntax_update(b, last_visible_row)`, which
  recomputes only the stale lines up to the screen bottom.
- `render_text.c` calls `syntax_tokenize_line()` on each visible row to get one
  `TokType` per byte, then maps it to a `theme->syn_*` colour.

To add a language, add a keyword list and a `SyntaxDef` row in `syntax.c`
(`match` holds file names or `.ext` suffixes), then a `test_syntax_*` case.

## Read-only tool tabs

`editor_scratch(ed, kind, name, text, len, link)` shows text in a read-only
buffer (`BufKind` `BUF_MAN`, `BUF_FUNCS`, `BUF_OUTPUT`), reusing a tab with the
same name. `link` stores context for `Enter`: the source file for `:funcs`, the
working directory for `*output*`. Editing actions get their buffer from
`editor_edit_buf()`, which returns NULL and shows "read-only" for these tabs.
`:w` refuses any buffer that isn't `BUF_FILE`.

## How :make and :run work

`commands_tools.c` splits the argument with `runner_split_args()`. That
function handles quotes and backslashes but never expands `$VAR`, `;` or
globs. It then calls `runner_capture()`, which:

1. creates a pipe and `fork()`s. The child puts itself in its own process group,
   points stdin at `/dev/null` and stdout/stderr at the pipe, `chdir`s to the
   tree root, then `execvp()`s;
2. reads the pipe with `poll()` (100 ms ticks, 8 MiB cap) until EOF;
3. calls the cancel callback each tick. `main.c` installs `ed->cancelled`,
   which reports Ctrl+C, and cancelling sends `SIGTERM` to the whole group;
4. `waitpid()`s, so no zombies are left.

`ed->redraw` (also installed by `main.c`) paints "Running…" before the editor
blocks. Both hooks are NULL in tests. To add another tool command, build an argv
and call `run_tool()`.

## Counts and INSERT sequences

- **Counts.** `dispatch()` in `keymap.c` collects digits into `ed->count`
  (a lone `0` stays "line start"). Actions listed in `repeats()` run
  `count` times. Every other action reads the count itself with
  `act_count(ed)` (`dd`, `yy`, `x`, `==`) or `ed->count` (`gg`/`G`
  as "go to line"), or ignores it. To make a new action count-aware, either
  add it to `repeats()` or read `act_count(ed)` in it.
- **INSERT sequences** (`escape = Esc jj`). While a sequence is incomplete, its
  printable keys are typed into the buffer immediately, so plain typing never
  lags. If the sequence completes, `untype_prefix()` backspaces them out,
  restores the dirty flag and drops the undo snapshot they caused. If it
  breaks (`jk`), the typed keys stay and the last key is dispatched alone.

## How terminal tabs work

```
keys ─► keymap_handle ─► MODE_TERM? ─ [term] binding? ─► action (term_leave)
                                     └ otherwise ──────► termpane_send_key ─► pty
pty output ─► main.c poll() ─► termpane_pump ─► vterm_feed ─► grid ─► render_term.c
```

- **Event loop.** `main.c` blocks in `poll()` on stdin, the SIGWINCH
  self-pipe (`term_resize_fd()`) and every live terminal's pty master, with
  no timeout, so idle trim uses no CPU. `term_key_pending()` covers a byte
  that `term.c` pushed back after a lone `Esc`.
- **Ownership.** `layout.c` owns each `TermPane`. `layout_close_tab()` and
  `layout_free()` call `termpane_free()`, which sends SIGHUP to the session,
  closes the master and reaps the child, escalating to SIGKILL after ~1 s.
- **Modes.** `editor_term_sync()` runs after every key and every pty event.
  When focus lands on a different tab (or comes back from the sidebar) and
  that tab is a live terminal, it enters TERM. If the terminal's program
  exits, it drops back to NORMAL.
- **Size.** `editor_scroll()` resizes each visible terminal to its pane
  (`termpane_resize()` → `vterm_resize()` + `TIOCSWINSZ`, and the kernel
  signals the program).
- **Keys.** The `[term]` section holds single keys only (enforced in
  `keyconf.c`), and `term_leave` is a lockout requirement. The status bar
  reads the live binding with `keymap_key_for()`, so a remap shows up there
  automatically.
- **Extending the emulator.** Add a case to `vt_csi()` in `vterm_csi.c`
  (or `esc()` in `vterm.c`), then a `test_vterm_*` check that feeds the
  bytes and inspects cells with `vterm_cell()`.

## How to add a theme

1. In `src/theme.h`, copy `theme_warm()` to a new function, say `theme_dusk()`,
   and change the values. Each field is a full SGR sequence built with
   `SGR(FG(r,g,b) ";" BG(r,g,b))`, and the comment next to each field
   says where it's drawn.
2. Return it from `theme_select()`, for example based on an environment variable:

   ```c
   const char *t = getenv("TRIM_THEME");
   if (t && strcmp(t, "dusk") == 0)
       return theme_dusk();
   ```

   (Add `#include <string.h>` to `theme.h`.) `NO_COLOR` should still win.

   The `syn_*` fields colour code. `color = 0` tells terminal panes to drop
   colours too.

`render.c` reads colours only through `ed->theme`, so nothing else needs to change.

## Testing

`tests/test_main.c` is a single, dependency-free file. Write a
`static void test_x(void)` that uses `CHECK(cond)` / `CHECK_STR(got, want)`, then add
`RUN(test_x);` to `main`. Tests that drive the whole editor use
`editor_in(path)` plus `type(ed, "keys")` and `command(ed, "wq")`, which go
through the same `keymap_handle()` path as real keystrokes. A temp-dir fixture
(`make_fixture()`) supplies files and folders. Process tests (`:run`, man,
PTYs) spawn real `sh`/`make`/`man` and end with `no_children()`, which checks
that nothing was left unreaped.
