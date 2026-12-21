# Hacking on soap

Step-by-step recipes (a new key, a key that waits for a character, a motion
for operators, a text object, a `:` command, a tool window, a language, a
colour, a test), debugging tips and an API cheat sheet are in the offline wiki:
`:wiki hacking` (source: `docs/wiki/hacking.md`). This file is the architecture.

soap keeps all of its runtime state in one `SoapEditor` struct (`src/soap.h`) and
passes it to every function as `SoapEditor *ed`. Each module has one job, and
dependencies run in one direction only:

```
main.c ─► keymap.c ─► actions_*.c, operator.c ─► commands*.c ─► editor.c ─► layout.c ─► buffer.c / undo.c
   │          │            │             │                │                  ▲
   │          └─► keyconf.c ◄────────────┘ (via keymap.h)  │   motion.c, textobj.c, search.c
   │                       ├─► lookup.c ─► runner.c        │   tree.c, syntax.c (standalone)
   │                       └─► editor_term.c ──────────────┴─► termpane.c ─► vterm.c
   ├─► editor_refresh.c ─► editor_git.c ─► git.c, runner.c (background job)
   ├─► editor_changes.c ─► linediff.c, runner.c (background job)     editor_alert.c
   ├─► render*.c ─► editor.c, syntax.c, wrap.c, fuzzy.c, vterm.c;  paint.c (what changed on screen)
   ├─► ai.c ─► ai_ui.c, ai_text.c, ai_files.c, ai_chat.c, ai_transport.c ─► ai_proc.c (curl), ai_sse.c ─► ai_event.c ─► ai_json.c
   │     ├─► ai_poll.c (pipes, ticks);  ai_run.c, ai_approve.c (commands) ─► ai_proc.c
   │     ├─► ai_agent.c ─► ai_tools.c ─► ai_search.c, ai_edit.c, ai_exec.c ─► ai_fs.c, ai_walk.c ─► ai_policy*.c ─► ai_shell.c, ai_brief.c, ai_ignore.c
   │     └─► ai_review.c, ai_work.c ─► ai_review_text.c ─► ai_diff.c ─► linediff.c
   │           └─► ai_worktree.c, ai_changes.c, ai_land.c, ai_snapshot.c, ai_manifest.c ─► ai_git.c ─► ai_proc.c;  ai_fs.c
   ├─► turn_watch.c ─► turn.c ─► ai_git.c, runner.c (background job);  review.c ─► turn.c
   ├─► editor_rescue.c (cut off);  editor_register.c (yanks, deletes)
   ├─► clipboard.c (yanks, p), act_paste_text (bracketed paste)
   └─► term.c
```

| File | Owns | Never touches |
|---|---|---|
| `buffer.c`, `buffer_cursor.c`, `undo.c` | Lines, cursor, dirty flag, load/save, undo/redo snapshots | Terminal, layout, modes |
| `motion.c`, `textobj.c` | `h j k l w b e 0 ^ $ gg G % f t F T` and the text objects (`iw`, `i"`, `i(` ...) on a Buffer | Modes, screen |
| `search.c` | Literal `/` search (ignores case unless the pattern has a capital), marking matches on a line, `:s` parsing and replacing in a range | Editor state |
| `repeat.c` | `.`: records the keys between two rests in NORMAL; if `Buffer.edits` moved, they are the last change. Replays them through `keymap_handle()` | What the keys do |
| `fuzzy.c`, `linediff.c`, `wrap.c` | Scoring a path against typed letters; which lines differ between two texts (Myers); where prose wraps. All pure | Editor state |
| `editor_find.c` | The file finder: lists files (`git ls-files`, or a walk), keeps the best matches, opens the chosen one | Drawing (`render_find.c`) |
| `editor_paths.c` | `path_resolve()`: typed paths relative to the window's folder, then the workspace's folder | Opening files |
| `editor_root.c` | The folder each workspace works in (`Workspace.root`, NULL = `start_root`); `editor_root_sync()` reopens the one Tree after a switch (called after every key and in the event loop) | Commands, drawing |
| `editor_changes.c` | The committed text of each shown file (`git cat-file`, background), the line marks, `]c` / `[c` | Comparing, drawing |
| `editor_alert.c` | Alerts for terminals in other workspaces (bell, finished, went quiet) and for AI turns that ended there | Drawing, the pty |
| `paint.c` | Compares a frame with the last one row by row and returns the bytes to send | What is drawn |
| `git.c` | Parsing `git status --porcelain=v2 -z`, the mark of a path or folder, and which file and line a diff row shows. Pure | Processes, editor state |
| `editor_git.c` | Runs git: `git status` as a background job, stage / unstage, diffs, the sidebar's list of changes (`ed->git`) and its keys `c s v` | Parsing, drawing |
| `editor_refresh.c` | When to look at the disk again (`ed->refresh`): reloads clean buffers that changed, warns about dirty ones, rescans the tree, starts `git status` | Key decoding, drawing |
| `tree.c` | Directory scanning, the collapsible tree, the flattened `visible` list, rescanning (keeping open folders open) and revealing a path | Editing, terminal |
| `layout.c` | Workspaces → panes (windows), each showing one `View`: a ref-counted `Buffer` with its own cursor, or a `TermPane` it owns. `editor_files.c` decides where things open (never over unsaved changes or a live terminal) | ANSI, drawing |
| `layout_tile.c` | How a workspace's panes tile: columns of stacks, weights, split / move / resize, pane rectangles. Pure | Buffers, screen |
| `editor.c` | Editor lifecycle, messages, geometry, scrolling | Key decoding |
| `editor_files.c` | Where files and tools open (`editor_open`, `editor_scratch`), save, `:q` / `:qa`. Never drops unsaved changes or a live terminal unless forced | Key decoding, drawing |
| `editor_register.c` | The last yank and the last delete, which one `p` / `gp` paste, the yank that lights up | Running clipboard tools |
| `editor_rescue.c` | Writing unsaved files to `~/.local/state/soap/rescue` when soap is cut off, `:recover` | Anything while soap runs: no swap files |
| `turn.c` | For each repository an agent works in: the baseline index, counting, diffs, applying a patch to the baseline or the files, undo | Windows, keys, the user's index |
| `turn_watch.c` | Which terminal program starts a turn, when it has finished, the message | git commands |
| `review.c` | The `BUF_REVIEW` window: finds the change under the cursor in the diff's own text; accept, reject, undo keys | Running git itself |
| `popup.h`, `render_popup.c` | The popup box: a title, lines, the keys. It is drawn into the body rows, so `paint.c` needs to know nothing | What is in it |
| `tips.c` | `:tips`: the `## ` sections of `docs/wiki/tips.md` in a popup (`MODE_TIPS`, fixed keys) | Windows, drawing |
| `needs.c` | `:needs`: a popup with each workspace's state and last words (`MODE_NEEDS`, fixed keys), redrawn every second while open | When something waits (`editor_alert.c`), drawing |
| `actions_comment.c` | `gcc`, `gc`: comment signs by file name (`styles[]`) | Syntax colours |
| `vibe.c` | `:vibe`: arranges agent, docs and shell; `vibe_tick()` (from `editor_refresh_tick()`) shows the doc changed last in the window `Workspace.docs` names; `Alt+m` | Listing files (`editor_find.c`) |
| `commands.c`, `commands_tools.c` | The `:` command table (and `:w`, `:wa`, `:q`, `:e`, `:vs`, `:keys` ...). `commands_tools.c` holds `:funcs`, `:wiki`, `:make`, `:run`, `:term` and `:tabterm` | Key handling |
| `commands_files.c` | `:create`, `:rename`, `:delete` and the sidebar keys `a r d R` that pre-fill them in the `:` prompt | Drawing |
| `commands_text.c` | `:s` (line, selection or whole file), `:42`, skipping `'<,'>` | Key handling |
| `project.c` | The project's files: `git ls-files`, or a walk without git | Who asks (finder, `:grep`) |
| `grep.c` | The query of `:grep` / `gr`, finding it (Horspool), writing and reading the lines of the results list. Pure | Files, windows |
| `editor_grep.c` | The search job (`ed->grep`): reads open Buffers or the disk, a slice per turn of the event loop, adds results to its window | Moving through them |
| `results.c` | Going through a `BUF_OUTPUT` list: `Enter`, `n p` in it, `Alt+n` / `Alt+p` from anywhere | Searching |
| `keymap_table.c` | The remappable action table and the lockout `required[]` rules (the keys.conf "schema") | Dispatch |
| `keymap.c`, `keymap_conf.c` | Dispatch: counts, INSERT/TERM sequences, operator-pending (`ed->op`), keys that wait for a character (`ed->await`), the jump list hook, the fixed prompt keys; `keymap_conf.c` does the `keys.conf` file I/O | What actions do |
| `operator.c` | `d c y` + a motion or text object, `D`, `C`, and `operator_apply()` used by visual `c` | Key lookup |
| `history.c`, `jumps.c` | `:` / `/` prompt history (Up/Down); the jump list (`Ctrl+o` / `Ctrl+p`) | Drawing |
| `clipboard.c` | Copying yanks to the system clipboard: `wl-copy`, `xclip`, `xsel`, `clip.exe` via fork + execvp, else an OSC 52 escape (always OSC 52 over SSH) | Editor state |
| `mouse.c` | SGR mouse clicks (workspace bar, sidebar, panes), pane-confined drag-to-yank, and wheel scrolling | Terminal I/O, ANSI escapes |
| `settings.c` | `:theme`, `:set`, and `~/.config/soap/settings.conf` persistence | Rendering |
| `keyconf.c`, `keyconf_write.c` | `keys.conf` format: key names, parsing, validation, lockout rules, serializing (pure, no I/O) | Files, terminal, editor state |
| `actions_motion.c`, `actions_edit.c`, `actions_change.c`, `actions_search.c`, `actions_block.c`, `actions_ui.c`, `actions_focus.c`, `actions_tools.c` | What each key does (`actions_change.c`: `r R J P`, visual `c p`, bracketed paste; `actions_focus.c`: windows, workspaces, zoom; `actions_tools.c`: `K`, `gd`, `Enter`, `q`, `term_leave`) | Which key triggers it |
| `indent.c`, `actions_indent.c` | Brace-based reindenting for `=` / `==` (`indent.c` is pure) | Files, terminal |
| `syntax.c`, `syntax_langs.c` | Highlighting: one `SyntaxDef` row per language (`syntax_langs.c`), a pure line tokenizer, and the per-line `in_comment` state | Drawing, files |
| `wiki.c` | `:wiki` text: page index, pages (with live `{{keys}}` / `{{commands}}` tables), search, links. Pages are `docs/wiki/*.md`, compiled in by `tools/wikigen.c` | Editor state, I/O |
| `syntax_md.c` | Markdown colours (headings, emphasis, lists, tables, code blocks in their own language) for `.md` files and the wiki. Pure | Editor state |
| `commands_ws.c` | `:workspace` / `:ws` and its subcommands, `:cd` | Drawing |
| `lookup.c` | Man pages, C definition search, the `:funcs` list. The matchers are pure string functions | Editor state |
| `runner.c` | Runs programs with `fork` + `pipe` + `execvp` (never a shell), captures output (blocking, or as a `RunnerJob` in the background), splits argv, parses `file:line:col:` | Editor state, terminal |
| `vterm.c`, `vterm_csi.c` | The VT100/xterm emulator: byte parser, cell grid, scrollback ring, resize (pure, no I/O) | Processes, files, drawing |
| `term_color.c` | xterm palette → RGB, and the minimum contrast terminal text gets on the theme's background (pure) | Drawing, state |
| `termpane.c` | A shell on a pty: `forkpty`, non-blocking reads, key encoding, `TIOCSWINSZ`, SIGHUP + reaping; children get `SOAP_LEVEL` (main.c hides the sidebar when it is set) | Editor state |
| `editor_term_copy.c` | NORMAL on a terminal: the read-only text copy (`ed->term_copy`, `BUF_TERM`) of its scrollback + screen that `editor_buf()` returns, the view following its cursor, the selection overlay, and `p` into the pty | Drawing, the pty |
| `complete.c` | Tab completion in the `:` prompt: command, file and wiki-page candidates, the shared prefix, stepping through | Drawing |
| `editor_term.c` | Terminal windows in the editor: where `:term` / `:vs` / `:tabterm` open (`TermWhere`), leaving TERM when focus moves away, scrollback | Drawing, the pty |
| `ai.c` | The AI session (`ed->ai`, NULL until `:ai`): its states, sending, stopping | Windows, the wire format |
| `ai_poll.c` | AI mode in `main.c`'s loop: which pipes (three for each agent: curl's or the command's, never both), how long to sleep, what to do next; each agent's part is put in place for its turn, the focused one's back after | Drawing |
| `ai_run.c` | `run_cmd`: starts the checked command, collects its output, its result, the deadline, stopping it | Whether it may run |
| `ai_approve.c` | `MODE_AI_APPROVE`: when the question may appear, its fixed keys, the view of a long command | Processes |
| `ai_agent.c` | What comes back: text and tool calls; runs one call per loop of `main.c`, sends the results, until an answer has none | Files, windows |
| `ai_mention.c` | Pins: looks up `@mentions`, copies selections and terminals, reads pinned files for each message and adds what the model does not have yet | Policy |
| `ai_review.c` | The diff window: draws what the AI changed, finds the hunk under the cursor by reading the diff's own text, the keys `a A x r gf ]c`, `:ai diff` | Writing files itself |
| `ai_review_text.c` | All changes as one diff, and back from a place in it to the change. Pure | Files, editor state |
| `ai_work.c` | Where the AI works, for the editor: opens it before the first edit or command, tells what is not in it, `:ai land drop resume cleanup` | git |
| `ai_outline.c`, `ai_match.c` | What a source file defines, guessed line by line from a table of languages; literal and regular patterns, refusing those that could take very long. Pure | Files, editor state |
| `ai_replace.c`, `ai_diff.c` | Exact, unique replacement; two texts as hunks, unified diff text and its parser, applying and reversing hunks. All pure | Files, editor state |
| `ai_slash.c` | `/commands` in the Prompt: `/go`, `/run`, `/land`, `/drop`, `/compact`, `/model`, `/term`, `/spawn`, and `@all`; any other `/word` is text | Talking to the model |
| `ai_orch.c` | Several agents: the first part of `AiSession` is one agent's (conversation, curl, command, worktree, Brief, Transcript); the focused one's is in the session, the others' in `bench[]`. `ai_orch_use()` moves them as bytes, so nothing may point into that part; `ai_orch_focus()` shows another one's windows | Who works on what |
| `ai_squad_cmd.c` | `/land`, `/drop`, `/term` with `#N` or a name, `/land all` (each agent in turn, the first failure stops it), `@all NOTE` (queued for each agent at work) | Talking to one model |
| `ai_squad.c` | Who works: Go with `[agent.NAME]` sections, `/spawn` (a role, the lead's scope with another title, the collision check of builders); `ai_squad_tick()` starts one with `after` once those are done well, with their diffs as its message | The mechanics |
| `ai_steer.c` | Live steering: a send while the AI streams, runs a command or uses tools is queued in `ai->steer`, taken by `ai_agent_step()` as a user message, starts the next turn if the turn ends first, and goes back to the Prompt on Ctrl+c or an error | Building requests |
| `ai_launch.c` | Go and `/run`: the clean slate (`AiChat.from`: older blocks stay in the Transcript but are not sent), the first message with the Brief, the mission's budget, which model RUN uses | The Brief's text |
| `ai_mission.c` | The Brief's window: its text read into `ai->brief` before use (`ai_brief_sync()`), the model's changes written back once the user stops typing, the Brief as context; `:ai scope`, `:ai brief`, `:ai run` | What the Brief means |
| `ai_views.c` | The context drawer, the log, `za`, and keys that differ there (`ai_view_action()`, asked by `keymap.c`) | Processes |
| `ai_tools.c`, `ai_read.c`, `ai_search.c`, `ai_edit.c`, `ai_exec.c` | The model's tools: a table with their arguments and modes; `read_file` and `file_outline`; `search_grep` and `list_files`; `edit_file`, `write_file` and `delete_file`, below `AiToolEnv.root`; `run_cmd`'s check. Before there is a worktree a file is read from an edited open Buffer, else the disk. An error is a result too | Opening files itself, changing Buffers, running anything |
| `ai_worktree.c`, `ai_manifest.c`, `ai_changes.c`, `ai_land.c`, `ai_snapshot.c` | The AI's git worktree: making and removing it; the `.ini` beside it, its lock, what was left; the difference to its base; bringing that into the user's tree or undoing it; the same without git | Editor state |
| `ai_git.c` | One git command, waited for: no shell, hooks or prompts; stdin, and another index file | What it is for |
| `ai_brief.c`, `ai_brief_update.c`, `ai_brief_scope.c` | The Mission Brief: its text, read and written; `update_brief`'s changes, which in RUN mode may only move steps and add to the map; whether a path is in `write` and a command in `run`. Pure | Files, editor state |
| `ai_brief_agents.c` | `[agent.NAME]` sections: each an `AiBrief` in `agents[]` that takes from the Brief what it does not say; `after` checked for unknown names and cycles; `ai_brief_overlap()`, whether two builders that do not compete may write the same file (patterns compared by their fixed start). Pure | Launching them |
| `ai_brief_tool.c` | `update_brief` as a tool: changes `AiToolEnv.mission`, tells the model how far it is | The window |
| `ai_fs.c`, `ai_walk.c` | The only way to the disk for tools and mentions: `realpath()` jail, ignore files, no links, no FIFOs | What is blocked (`ai_policy.c` says) |
| `ai_ui.c` | The AI workspace's buffers, finding it and its windows, the mark | Processes |
| `ai_roster.c` | Mission & Map (`*ai:mission*`): its text from the Brief, the tokens and the trail (`R`/`M`/`T`), made anew in `ai_tick()` when its hash changes; with several agents the Squad above it, and `1`–`6` (`ai_squad_key()`, before counts in `keymap.c`) or Enter on a line put one in focus; Enter elsewhere parses the line under the cursor for the Spotlight | Following the AI |
| `ai_spotlight.c` | The Spotlight: after `read_file`, `file_outline`, `edit_file` and `write_file`, the file from the worktree at that line, the intent in the title, `Buffer.base` = the user's file for the gutter; paused once its cursor moved (`spot_at`), `f` follows again | Choosing windows (`ai_ui_place()` in `ai_deck.c`) |
| `ai_deck.c` | The Flight Deck: Mission & Map on the left, the viewer over the Transcript and the Prompt; the narrow layout and `gm`; where files and tools go | Processes |
| `ai_text.c` | What the Transcript and the Prompt hold, and which cursors follow a growing answer (those on its last screen row) | Processes, windows |
| `ai_bars.c` | AI mode's part of the title bars (keys, streaming) and of the status bar. Read-only | Mutating state |
| `ai_cmd.c`, `ai_files.c` | `:ai` with its subcommands and keys; reading and creating `ai.conf` / `.soap-ai.conf` | The config format |
| `ai_transport.c` | One request: curl's arguments and config, `AiMiddleware`, bytes → events, why it failed | Editor state |
| `ai_proc.c` | A child in its own process group with non-blocking stdin / stdout / stderr and a secret on fd 3; SIGTERM, then SIGKILL, then reaping | What the child is |
| `ai_shell.c` | A command line as sh reads it: segments, words, redirections; refuses hidden characters; marks what sh would expand. Pure | Whether it may run |
| `ai_policy_exec.c`, `ai_policy_filter.c` | Which command lines run, ask or are refused: network, privileges, paths, secrets, run scope, read-only pipe filters; what `[s]` adds to the scope. Pure | Files, processes |
| `ai_policy.c`, `ai_ignore.c` | Which paths are blocked: built-in list, `.gitignore`, `.aiignore`; matching in bounded time. `[exec]`'s deny / ask / allow is in `ai_config.c`. Pure | Files, processes |
| `ai_chat.c`, `ai_chat_text.c`, `ai_request.c`, `ai_request_claude.c`, `ai_age.c`, `ai_context.c`, `ai_config.c`, `ai_settings.c`, `ai_models.c`, `ai_sse.c`, `ai_event.c`, `ai_json.c`, `ai_strbuf.c` | The conversation as request and as text; `ai.conf`: the file, what each setting accepts, which model on which server a role stands for; the event stream; JSON; growing strings and cleaning untrusted text. All pure | Files, processes, editor state |
| `theme.h` | Every colour | Everything else |
| `term.c` | Raw mode, alternate screen, bracketed paste (`KEY_PASTE`, `term_read_paste()`), key decoding, signal cleanup, the SIGWINCH self-pipe | Editor state |
| `render.c`, `render_sidebar.c`, `render_find.c`, `render_text.c`, `render_term.c`, `render_status.c` | Turns state into one ANSI string per frame (read-only). `render.c` lays out the bars and windows; `render_sidebar.c` draws the file tree with git's marks or the list of changes; `render_text.c` draws buffer text, highlighting and selection; `render_term.c` draws terminal cells (24-bit colour kept, made readable by `term_color.c`); `render_status.c` the bottom two rows; `render_fade.c` pales the finished rows of windows without focus (`Theme.fade`) | Mutating state |
| `main.c` | Argument parsing and the `poll()` event loop | Everything else |

The rules: use bounded `snprintf` (never `strcpy`, `sprintf` or `strcat`), check
every allocation and syscall, and keep functions short. Every build uses
`-Wall -Wextra -Werror -Wpedantic`, and `make test` must pass cleanly under
ASan and UBSan.

## How to add a command, a keybinding, or a wiki page

The step-by-step guides are wiki pages, so they can be read offline inside
soap and are kept in one place:

| Task | In soap | File |
|---|---|---|
| Add a `:` command | `:wiki commands` | [docs/wiki/commands.md](wiki/commands.md) |
| Add or change a keybinding | `:wiki keybindings` | [docs/wiki/keybindings.md](wiki/keybindings.md) |
| Add a wiki page | `:wiki wiki` | [docs/wiki/wiki.md](wiki/wiki.md) |
| Build, test, house rules | `:wiki hacking` | [docs/wiki/hacking.md](wiki/hacking.md) |

Every new feature gets a line in the right wiki page. A test asserts that
every action row has a unique name, a function, modes and help text, and that
the defaults pass the same validation as user files (duplicates, keys that
block a longer sequence, lockout). Only the `:`/`/` prompt keys are not
remappable; they live in the fixed `prompt_keys` table in `keymap.c`.

## How windows tile

A workspace holds up to `LAYOUT_MAX_PANES` (6) panes in up to
`LAYOUT_MAX_COLS` (3) columns. Each `Pane` has a `col`, and `panes[]` is
kept in column order, top to bottom, so a pane's index is also its reading
order. Sizes are weights: `Workspace.width[col]` per column and
`Pane.weight` within a column, so they scale when the terminal is resized.

`layout_tile.c` is pure and does all the arranging: `tile_insert()` (where
a new pane goes; `SPLIT_AUTO` = beside while there is one column, else
below), `tile_move()` (Alt+Shift+h/j/k/l), `tile_resize()` (`< > + -`, one step
= 1/20, nothing below 1/8), `tile_remove()` and `tile_rects()`.
`editor_geometry()` turns the rectangles into `Geometry.pane_x/y/w/h`; the
renderer draws row by row, and on each row every column shows the pane
whose rectangle covers it, so a stacked pane's title bar is the divider.
`focus_dir()` (Alt or Ctrl + h/j/k/l) only looks at rectangles, so it needs no
knowledge of columns. `Workspace.zoom` makes `editor_geometry()` give the
active pane the whole screen and the others 0 x 0; any change of the
arrangement clears it.

Alt keys: `term.c` reports ESC+key as `KEY_ALT(key)` only when both bytes
arrive together (a person typing Esc then a key leaves a gap). An Alt key
with no binding in the current mode is replayed as Esc + key.

## How the wiki is built

`docs/wiki/NAME.md` files are the pages. During `make`, `tools/wikigen.c`
(built first, as `build/wikigen`) turns them into NULL-terminated arrays of
line strings in `build/wiki_pages.c`, which is linked like any other source,
so the binary needs no files at run time. `src/wiki.c` is pure: it builds the
index, a page (expanding `{{keys}}` from the live `ed->keys` and
`{{commands}}` from the command table) and search results.
`wiki_show()` in `commands_tools.c` puts the text in the workspace's
`BUF_WIKI` window, coloured by `syntax_md.c`, and `Enter` (`act_follow`) uses
`wiki_link()` to open the page or `page:line` under the cursor. Each jump
pushes the previous page onto `ed->wiki_back`; `q` (`act_close_tool`)
pops it, and closes the window when the history is empty.

## How soap notices changes on disk

There are no file watchers and no timers while idle. `editor_refresh_soon()`
(saves, file operations, `:make` / `:run`, staging) and
`editor_refresh_later()` (terminal output, rate-limited) set
`ed->refresh.due`; the event loop passes the time left to `poll()` and calls
`editor_refresh_tick()`. A tick

1. compares each open file with its `Buffer.disk` stamp (size and mtime,
   recorded by `buffer_load()` and `buffer_save()`). A clean buffer is
   reloaded with `buffer_reload()`, which keeps undo; a dirty one gets one
   warning, and `editor_write()` refuses to save over it unless forced;
2. rescans the tree if an open folder's mtime changed (`tree_changed()`);
3. starts `git status` as a `RunnerJob`. Its pipe is in the `poll()` set, and
   `git_panel_pump()` swaps in the new `GitStatus` when it ends. A request
   during a run sets `again`, so the last state always wins.

Automatic refreshes are at least 2 s apart, or 20 times what `git status`
took. Status runs with `--no-optional-locks`, so it never blocks git in a
terminal, and with `core.fsmonitor=false`, because a repository's own config
could name a program there. `GitStatus` entries are sorted and point into git's
output, so the mark of a row is a few binary searches.

## How keys.conf is wired

- `keyconf.c` is pure. `keyconf_load(schema, text, &out, &err)` binds the
  defaults from the action table, applies `text` on top, then validates.
  `keyconf_serialize()` writes the file back out, and `keyconf_upgrade()`
  adds sections that are new since an older file was written (`:keys` runs
  it, so e.g. `[insert]` appears without a reset). All are unit-tested with
  plain strings.
- `keymap_table.c` owns the schema (the action table plus the lockout
  `required[]` rules); `keymap.c` and `keymap_conf.c` own the live
  `ed->keys` and the file I/O. Rows whose modes include `KM_OPERATOR`
  (`d c y`) may be a prefix of other bindings (`dd`): `check_conflicts()`
  skips them, because the operator itself handles the next key. `keymap_apply_text()` loads into a
  temporary `KeyConf` and copies it into `ed->keys` only if validation passes. At startup `apply_good_lines()`
  blanks a line that fails and tries again. A new row needs `KM_LATER`, so that its
  default keys yield to keys an older file already uses.
- `commands.c` implements `:keys` and `:keys reset`. After `:w`/`:wq` it also
  calls `reload_keys()` when the saved file is `keys.conf`.
  The `[commands]` reference section is generated from the `commands[]` table,
  so new `:` commands are listed automatically.

## How syntax highlighting works

- `syntax_for_path()` picks a `SyntaxDef` by file name when a file is opened
  (`editor_open`) and stores it in `Buffer.syntax`.
- Each `Line` has a one-byte `in_comment`: is the line's start inside a `/* */`
  comment (1) or a string that spans lines (2 + which)? In Markdown it says
  list, table or code block, with the block's language and that language's
  own state packed in (`syntax_md.c`). `Buffer.hl_valid` counts how many leading lines have a correct
  value. Every edit lowers it to the edited row (`touched()` in `buffer.c`),
  and undo/reload reset it to 0.
- `editor_scroll()` calls `syntax_update(b, last_visible_row)`, which
  recomputes only the stale lines up to the screen bottom.
- `render_text.c` calls `syntax_tokenize_line()` on each visible row to get one
  `TokType` per byte, then maps it to a `theme->syn_*` colour.

To add a language, add a keyword list and a `SyntaxDef` row in `syntax_langs.c`
(`match` holds file names or `.ext` suffixes), then lines in `test_languages`.

## How drawing avoids flicker

`render_frame()` always builds the whole screen as a string; every row starts
with its own cursor move. `paint_update()` finds the rows, compares them with
the frame on screen and returns only the changed ones plus the cursor, inside
`?2026` (synchronized update) marks.

When to draw is decided in `main.c`. A key or a git answer sets `Redraw.now`.
Terminal output only notes the time, and `redraw_wait()` gives it a few
milliseconds: until output pauses, until the program shows its cursor again,
or until it ends its own `?2026` update, each with a limit. Output from a
terminal that is not on screen never causes a frame, unless its title or its
alert mark changed.

## Read-only tool windows

`editor_scratch(ed, kind, name, text, len, link)` shows text in a read-only
buffer (`BufKind` `BUF_MAN`, `BUF_FUNCS`, `BUF_OUTPUT`, `BUF_WIKI`, `BUF_REVIEW`) in a window of its
own: the workspace's window of that kind if there is one, else the active window if it is
empty, else a new split. In the AI workspace `ai_ui_tool_window()` chooses instead:
always a viewer, never the Mission, the Transcript or the Prompt: tools share one window below the file (`ai_deck.c`). `link` stores context for `Enter`: the source file for `:funcs`, the
working directory for `*output*`. Editing actions get their buffer from
`editor_edit_buf()`, which returns NULL and shows "read-only" for these.
`:w` refuses any buffer that isn't `BUF_FILE`.

## How a review works

`turn_key()` sees every key sent to a terminal. Enter in a program that is not
the shell (or the first output of a known agent) starts a turn: the user's
index is copied to `~/.cache/soap/review/PID-N` and `git add -A` runs on that
copy through `GIT_INDEX_FILE`. Enter waits up to 150 ms for it, so even a quick
program cannot edit before the baseline exists. A turn with unreviewed changes,
or one somebody is still working in, keeps its baseline.

`done_at()` says when the program counts as finished; then `git ls-files -m -o`
counts in the background. The window shows `git diff` against a second copy that
also has the new files (`add --intent-to-add`). Accepting applies the shown patch
to the baseline (`apply --cached`), rejecting applies it in reverse to the files.
The patch is taken from the window, so what you decide on is what you saw; git
refuses if the file no longer fits. `editor_write()` puts a file of your own into
the baseline if nobody else had changed it.

## When soap is cut off

The first SIGHUP or SIGTERM only sets a flag and wakes `poll()`; `run()` returns
without `ed->quit`, and `main()` calls `rescue_save_all()`. A second signal ends
soap at once. A handler for SIGSEGV would have to trust broken memory, so there
is none.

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

## Operators, keys that wait for a character, jumps

- **Waiting for a character.** `r`, `f t F T`, and the `i`/`a` of a text
  object set `ed->await` to a function (plus `await_count`, since
  `ed->count` is reset after every action, and `await_key` for the status
  bar). `dispatch()` hands the next key to `give_char()`, which calls it;
  `Esc` / `Ctrl+c` cancel.
- **Operators.** `act_op_delete/change/yank` only set `ed->op`,
  `ed->op_fn` and `ed->op_count`. The next resolved action goes to
  `operator_motion()` instead of running normally: the same operator again
  means whole lines (`dd`, `3cc`); an action listed in `motion_kind()`
  runs (with the combined count) from `ed->op_from`, then
  `operator_finish()` turns start and end into a range (exclusive,
  inclusive or linewise, plus Vim's `cw` = `ce` and "`dw` stops at the end
  of the line" rules) and calls `operator_apply()`. A motion that waits for
  a character (`df x`) finishes from `give_char()`. Any other key cancels.
  `i`/`a` right after an operator start a text object
  (`motion_text_object()` in `textobj.c`); in VISUAL they select one.
- **Jumps.** `keymap_run()` records the start of `is_jump()` actions
  (`gg G n N % /`) when the row really changed; `jumps_go_to()`
  (gd, results of `:grep` / `:make`) records before opening. Entries are a path + position, so `Ctrl+o` reopens files.
- **Searching.** `grep_start()` works for 80 ms, so a small project is done
  before the command returns and a search without a match opens no window.
  The rest runs in `grep_tick()`, 10 ms per turn of the loop (`sleep_ms()`
  is 0 meanwhile). The results Buffer owns a copy of its `GrepQuery`
  (`b->query`): its `id` tells the job whether the window still shows its
  list, and the renderer marks the matches with it. Rows hold no column;
  `results.c` finds it again in the line when it opens one.
- **History.** `act_prompt_submit()` adds the line to `ed->hist[0]` (`:`)
  or `[1]` (`/`); `Up` / `Down` are fixed prompt keys (history.c).
- **Clipboard and paste.** Yank paths call `editor_yanked()`, which calls
  the `ed->clip_copy` hook (`main.c` sets it to `clipboard_copy()`; tests set
  their own); deletes call `editor_deleted()`. `editor_paste_source()` picks
  what to paste, after asking `ed->clip_read` whether another program copied
  something since: only the tool that took our copy is asked, or an older
  text could win over the yank. `term.c` enables bracketed paste (`?2004h`), so a
  paste arrives as `KEY_PASTE`; `main.c` reads the text with
  `term_read_paste()` and calls `act_paste_text()`, never the keymap.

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

## How terminal windows work

```
keys ─► keymap_handle ─► MODE_TERM? ─ [term] binding? ─► action (term_leave, focus_*)
                                     └ otherwise ──────► termpane_send_key ─► pty
pty output ─► main.c poll() ─► termpane_pump ─► vterm_feed ─► grid ─► render_term.c
```

- **Event loop.** `main.c` blocks in `poll()` on stdin, the SIGWINCH
  self-pipe (`term_resize_fd()`) and every live terminal's pty master, with
  no timeout, so idle soap uses no CPU. `term_key_pending()` covers a byte
  that `term.c` pushed back after a lone `Esc`.
- **Ownership.** `layout.c` owns each `TermPane`. `layout_close_view()` and
  `layout_free()` call `termpane_free()`, which sends SIGHUP to the session,
  closes the master and reaps the child, escalating to SIGKILL after ~1 s.
- **Modes.** `editor_term_sync()` runs after every key and every pty event.
  `actions_focus.c` wraps every move of the focus in `focus_leave()` and
  `focus_arrive()`: INSERT ends as with Esc, and the window you get to is in
  NORMAL, a terminal too (`i` types). Other jumps (`gd`, results) end in NORMAL. A new
  terminal (`editor_term_open()`) starts in TERM. If the focused terminal's
  program exits, or focus leaves it, TERM drops back to NORMAL.
- **Size.** `editor_scroll()` resizes each visible terminal to its pane
  (`termpane_resize()` → `vterm_resize()` + `TIOCSWINSZ`, and the kernel
  signals the program).
- **NORMAL on a terminal.** `editor_term_copy_sync()` (run from
  `editor_term_sync()`, so after every key and every pty update) rebuilds
  `ed->term_copy` when the focused terminal's `TermPane.gen` changes, and
  `editor_buf()` returns it while that terminal is focused outside TERM.
  Every motion, `/`, `v`/`V` and `y` therefore works unchanged; edits are
  refused by `editor_edit_buf()` (`BUF_TERM`). `editor_scroll()` calls
  `editor_term_follow()` to set `TermPane.back` so the copy's cursor stays on
  screen (until you move it, `following()` keeps it on the program's cursor, so
  new output stays in view), and `render_term.c` asks `editor_term_selected()` /
  `editor_term_copy_cursor()` for the overlay. `p` calls `termpane_paste()`
  (newlines become CR; wrapped in bracketed-paste markers if the program
  enabled `?2004`). The copy maps one cell to one character, a blank cell
  to a space.
- **Keys.** `[term]` sequences (`term_leave = C-\ jj`) work like `[insert]` ones:
  `dispatch()` sends their printable keys to the pty at once and, if the
  sequence completes, sends one DEL per key to erase them
  (`term_untype_prefix()`). `term_leave` is a lockout requirement. `focus_left` /
  `_down` / `_up` / `_right` (Ctrl+h/j/k/l) and `window_*` (Alt) are bound in `[term]` too, so
  focus can always leave a terminal.
- **Window focus.** `focus_dir()` in `actions_focus.c` treats the sidebar and
  every pane as a screen rectangle (from `editor_geometry()`) and picks the
  nearest one wholly on that side that overlaps on the other axis, so it
  keeps working if panes ever stack vertically. The status bar
  reads the live binding with `keymap_key_for()`, so a remap shows up there
  automatically.
- **Extending the emulator.** Add a case to `vt_csi()` in `vterm_csi.c`
  (or `esc()` in `vterm.c`), then a `test_vterm_*` check that feeds the
  bytes and inspects cells with `vterm_cell()`.

## How the AI runs a command

```
run_cmd ─► ai_exec_check(): ai_shell_parse() ─► ai_policy_exec() ─► hidden files, patterns
             │ refused: an error is the result
             ▼
        ai_run_call() ─► AI_APPROVE ─ y, s ─► ai_run_start() ─► AI_RUNNING ─► deliver() ─► AI_TOOLS
```

- **A scoped shell.** The line runs as `/bin/sh -c LINE` in the AI's worktree: the one
  place where soap hands a string to a shell, so it is read first as sh would read it.
  `ai_shell_parse()` refuses control characters (but tab and line break) and characters
  that cannot be seen, quoted or not, then splits outside quotes at `;`, `&&`, `||`, `|`
  and line breaks into segments of words and redirections. Whatever sh would expand or
  treat specially (`$VAR`, `$(`, backquotes, `( )`, a lone `&`, here-documents, `#`)
  sets `odd`: then the words cannot be trusted and the line asks. The test fuzzes it:
  what is read, written out again with `ai_policy_show()`, reads the same.
- **The policy** (`ai_policy_exec.c`, pure) looks at each segment: the network,
  privileges and publishing (`hard()`, also behind `env`, `xargs`, `timeout`), words and
  redirection files that lead outside or look like secrets, then whether the program is
  in scope: `[exec]` allow, or a run entry of the Brief (`ai_brief_may_run()`). A
  downstream filter of a pipe that only reads (`safe_filter()`) needs neither. The
  strictest verdict wins; `scopable` marks an ASK whose only reason is the scope, which
  `[s]` fixes with `ai_policy_scope()` → `ai_brief_add_run()`. `ai_exec.c` adds what
  needs the disk: files hidden from the AI, links that lead out, and what a pattern
  stands for (`glob()` in the AI's folder).
- **Tiers.** `ai_config_tier()` takes the strictest match, and a project's
  `.soap-ai.conf` can only make it stricter. `ai_run_start()` asks the policy again,
  because the mode may have changed while the question was open.
- **The process** is an `AiProc`: `fork()`, `setpgid(0, 0)`, `execvp("/bin/sh")`, no
  API key in the environment, stdin closed, and one
  `O_NONBLOCK` pipe for stdout and stderr. It uses curl's slots in `main.c`'s `poll()`;
  the two never run together. While a command runs, `poll()` wakes every 100 ms to see
  whether it ended, since a child of it may hold the pipe open. The question itself
  needs no timer.
- **Ending.** `Ctrl+c` and the deadline send SIGTERM to the group, then SIGKILL after
  500 ms. When the command is gone, SIGKILL goes to what is left of the group before it
  is reaped. If a signal ends soap, `term.c` kills the groups of every agent's command (`term_kill_with_us()`). A
  program that leaves the group with `setsid()` is not followed.
- **The question** takes all keys in `keymap_handle()`, before counts, `.` and the
  keymap. It appears only in the AI workspace, in NORMAL, with nothing half typed.

## Where the AI works

`AiSession.work` (`ai_worktree.h`) is opened by `have_place()` in `ai_agent.c` right before
the first call of a tool that changes something. From then on `ai_tool_env()` points all
tools to the worktree, also in SCOPE mode; pins are still read from the user's files.

- **Base.** `HEAD`, or the commit of `git stash create` if tracked files have changes.
  Nothing is remembered about single edits: `ai_changes_read()` compares the worktree with
  the base, so what a command wrote is an edit like the others.
- **Landing.** `git diff base | git apply --3way` in the user's tree. `--3way` works on
  the index and wants it to match the files (git 2.25 even without `--index`), so it
  gets `GIT_INDEX_FILE`: a copy of the index after `git add -u`. The user's own is never
  written, and what lands is not staged. Unmerged entries in the copy are the conflicts.
- **A part of it.** `ai_land_file()` makes a commit like the base plus this hunk
  (`read-tree`, `update-index`, `commit-tree`), lands the difference between the two, and
  then moves the base there. If it does not apply, the base stays where it was.
- **Crashes.** The manifest is written before the worktree is made, and locked with
  `fcntl()` while its soap runs. A process loses such a lock when it closes the file
  anywhere, so `ai_saved_find()` skips its own.
- **Nothing is lost quietly.** `ai_work_end()` asks git again before it removes a worktree:
  a command may have written since the last diff, and git itself may fail.
- **Line ends.** The last `\n` cannot be shown in a hunk: it goes with the hunk that has the
  last line (`ai_diff_apply_one()`).

git runs while the editor waits. In a big repository `worktree add` can be felt.

## How a request to a model is built

`ai_chat_request()` makes the JSON from the conversation's blocks, in the format
`conf->api` names. Both formats rest on one rule: **what was sent does not change.**
Servers cache the start of a request, and a signed thought is only valid as long as
everything before it is the same.

- **Pins** are copied into the user message they go with (`AiBlock.pinned`). `AiPin.sent`
  is a hash of what the model has, so only news are added. Only `ai_pins_withdraw()` takes
  something back: an item was dropped, or an ignore file now blocks it.
- **Ageing** (`ai_age.c`). `ai_chat_prepare()` moves `AiChat.aged` forward before a request;
  results before it go out as one line. It moves in batches, as each move makes the server
  read everything after it again, and never over results the model has not answered to.
- **Epochs.** `AiChat.epoch` goes up when something sent before has changed: results aged, a
  pin was withdrawn, or the hash of model, tools and system text is another. With
  `thinking = adaptive` (and 0) a thought only goes back in the epoch it came in, or the
  server refuses the request. With a number of tokens all go back: those older models
  insist on the one before a tool call, and do not check what came before it.
- **The cache marks** of Anthropic's format are on the last tool, the system text and the
  last part from the user's side.

## How to add a theme

1. In `src/theme.h`, copy `theme_warm()` to a new function, say `theme_dusk()`,
   and change the values. Each field is a full SGR sequence built with
   `SGR(FG(r,g,b) ";" BG(r,g,b))`, and the comment next to each field
   says where it's drawn.
2. Return it from `theme_select()`, for example based on an environment variable:

   ```c
   const char *t = getenv("SOAP_THEME");
   if (t && strcmp(t, "dusk") == 0)
       return theme_dusk();
   ```

   (Add `#include <string.h>` to `theme.h`.) `NO_COLOR` should still win.

   The `syn_*` fields colour code. `color = 0` tells terminal panes to drop
   colours too.

`render.c` reads colours only through `ed->theme`, so nothing else needs to change.

## Testing

Every `tests/*.c` file is compiled into one dependency-free test binary.
`tests/test.h` has `CHECK(cond)`, `CHECK_STR(got, want)`, `RUN()` and the
shared helpers; `tests/test_main.c` has `main()` and most tests;
`tests/test_editing.c` covers operators, motions, editing keys, history,
jumps, `:wa`, file operations, paste and the clipboard;
`tests/test_grep.c` covers `:grep`, `gr` and going through results;
`tests/test_features.c` covers search, `.`, block moves, the finder, change
marks, window paths, wrapping, languages, alerts and painting;
`tests/test_trust.c` covers kept undo, busy terminals, `:recover`, yank and delete;
`tests/test_vibe.c` covers `:vibe`, the docs window and the Alt keys in terminals;
`tests/test_review.c` covers turns and reviews with real git and a script as agent;
`tests/test_git.c` covers git, background jobs and files changing on disk;
`tests/test_ai*.c` cover AI mode with a fake `curl`, never the network. Write a
`static void test_x(void)`, then add `RUN(test_x);` to `main` (or to
`run_editing_tests()`). Tests that drive the whole editor use
`editor_in(path)` plus `type(ed, "keys")` and `command(ed, "wq")`, which go
through the same `keymap_handle()` path as real keystrokes. A temp-dir fixture
(`make_fixture()`) supplies files and folders. Process tests (`:run`, man,
PTYs) spawn real `sh`/`make`/`man` and end with `no_children()`, which checks
that nothing was left unreaped.
