# Hacking — build, debug, how soap works, recipes for adding features

Everything you need to change soap yourself. Search this page with /
(for example /Recipe or /command). Sections:

    Build, run, install          Core types and state
    Debugging                    API cheat sheet
    Workflow for any change      Recipes (key, command, tool window,
    House rules                    program, language, colour, drawing,
    Where code lives               windows, terminal, wiki page, test)
    How a key press flows        Gotchas

docs/HACKING.md in the repository has the same architecture in more
depth, module by module.

## Build, run, install

    make             build ./soap (a C11 compiler and make, nothing else)
    make test        all unit tests, under AddressSanitizer + UBSan
    make debug       ./soap-debug: -O0 -g plus the sanitizers
    make clean       remove build/, ./soap and ./soap-debug
    ./soap [file|dir]

To have `soap` on your PATH always run your latest build, link it once:

    sudo ln -sf "$PWD/soap" /usr/local/bin/soap

Every `make` then updates the command (`make install` copies instead).
The wiki pages (docs/wiki/*.md) are compiled in: edit one, `make`, and
`:wiki` shows the new text.

## Debugging

- soap draws on stdout, so print debug lines to stderr and send stderr
  to a file:

      fprintf(stderr, "row=%zu col=%zu\n", b->cur.row, b->cur.col);
      ./soap-debug file.c 2>/tmp/soap.log      # tail -f it elsewhere

- A crash under `make debug` or `make test` prints a stack trace with
  file:line (ASan / UBSan). Read the top frames that are in src/.
- gdb: `gdb ./build/test_soap`, `run`, `bt` after a failure. For the
  editor itself, start `./soap-debug` in one terminal and attach from
  another: `gdb -p $(pgrep soap-debug)`.
- A test failure prints `FAIL tests/test_main.c:LINE: condition` and,
  for CHECK_STR, what it got. Tests run in a temp folder with a fake
  $HOME, so they never touch your real keys.conf.
- If the terminal is left in a strange state after a crash: `reset`.

## Workflow for any change

1. Code it (the recipes below).
2. Test it: a `test_x` in tests/test_main.c (Recipe: a test).
3. Document it: the user-facing wiki page (`:wiki wiki`), plus README.md
   or docs/HACKING.md if keys, commands or modules changed.
4. Log it: a line in docs/wiki/changes.md (`:wiki changes`).
5. `make clean && make && make test`: zero warnings, zero failures.
   Optionally the same with `CC=clang`.

## House rules

- C11 and libc only. -Wall -Wextra -Werror -Wpedantic must stay clean.
- Never strcpy / sprintf / strcat / gets / system(). Use snprintf, and
  check its size, or memcpy with a known length.
- Check every malloc and system call. Comment who frees memory when it
  is not obvious ("owned here", "caller frees").
- External programs: fork + execvp with an argument array (runner.c),
  never a shell, never user text in a shell string.
- No hidden globals: state lives in SoapEditor (src/soap.h). (term.c's
  terminal state is the one exception.)
- Pure logic (parsing, buffer edits, layout maths) stays apart from I/O
  and drawing, so tests can call it directly.
- Files around 150-350 lines, functions under ~60. Split a file in two
  rather than letting it grow (render_status.c came out of render.c).
- No swap files, no config besides keys.conf, no dependencies.

## Where code lives (src/)

    main.c            start-up, the poll() event loop
    soap.h            SoapEditor (all state), Mode, Register
    keymap.c          action table (name, function, modes, keys, help),
                      dispatch: counts, sequences, fallbacks
    keymap_conf.c     loading / writing ~/.config/soap/keys.conf
    keyconf*.c        the keys.conf format and validation (pure)
    actions_motion.c  h j k l w b gg G Ctrl+u/d ...
    actions_edit.c    i a o x dd yy p u, visual mode
    actions_ui.c      prompt, focus, windows, workspaces, sidebar
    actions_tools.c   K gd Enter q, terminal keys
    actions_indent.c  = and == (indent.c is the pure part)
    commands.c        the : command table and the file commands
    commands_tools.c  :funcs :make :run :term :tabterm :wiki
    commands_ws.c     :ws / :workspace
    complete.c        Tab completion in the : prompt
    editor.c          lifecycle, messages, geometry, scrolling
    editor_files.c    where files and tools open, save, :q, :qa
    editor_term.c     where terminals open, TERM mode on focus
    editor_term_copy.c  NORMAL on a terminal (its text as a buffer)
    layout.c          workspaces -> windows -> one View each
    layout_tile.c     columns, sizes, moves, rectangles (pure)
    buffer.c buffer_cursor.c undo.c   text, cursor, undo (pure)
    motion.c search.c indent.c lookup.c syntax.c syntax_md.c   pure
    tree.c            the sidebar's file tree
    runner.c          run programs: fork + pipe + execvp, diagnostics
    termpane.c        a shell on a pty; vterm*.c is the emulator (pure)
    render*.c         draw a frame (only reads state); theme.h colours
    term.c            raw mode, key decoding, resize signal
    wiki.c            this wiki; tools/wikigen.c embeds docs/wiki/*.md
    tests/test_main.c every test

## How a key press flows

    main.c run():  poll(stdin, resize pipe, every terminal's pty)
      term_read_key()            bytes -> int key (term.h: KEY_*,
                                 CTRL_KEY('x'), KEY_ALT('h'))
      keymap_handle(ed, key)
        dispatch()               digits -> ed->count (NORMAL/VISUAL);
                                 keys collect in ed->pending until they
                                 match a binding of the current mode
          action found           run it: act_x(ed), count times if the
                                 action is listed in repeats()
          no binding             fallback(): INSERT types the key, the
                                 : prompt adds it, TERM sends it to the
                                 shell
        editor_term_sync()       focus landed on a terminal -> TERM;
                                 refresh a terminal's text copy
      editor_scroll(ed)          keep every cursor on screen
      render_frame(ed, &abuf)    one string of ANSI for the whole screen

Output from a terminal's program goes termpane_pump() -> vterm_feed()
-> its cell grid, and the next frame draws it.

## Core types and state

    SoapEditor (soap.h)   everything: layout, tree, mode, register,
                          prompt, message, keys, count, wiki history
    ed->mode              MODE_NORMAL INSERT VISUAL VLINE TREE COMMAND
                          SEARCH TERM; change it with editor_set_mode()
    Layout -> Workspace -> Pane -> View   (layout.h)
                          up to 9 workspaces, 6 panes ("windows") each;
                          a View shows a Buffer *buf OR a TermPane *term
                          (both NULL = empty window)
    Buffer (buffer.h)     lines[0..nlines), cur (row, byte col), dirty,
                          path, kind, readonly, link, undo / redo
    BufKind               BUF_FILE, and read-only BUF_MAN BUF_FUNCS
                          BUF_OUTPUT BUF_WIKI BUF_TERM
    Pos                   { row, col }; col is a BYTE offset (UTF-8)
    Register (ed->reg)    text, len, linewise: what y / d / p use
    KeyConf (ed->keys)    the live bindings, per mode section

Getting at things:

    Buffer *b = editor_buf(ed);       focused text (NULL if none; on a
                                      terminal in NORMAL its text copy)
    Buffer *b = editor_edit_buf(ed);  the same, but NULL + a message if
                                      it is read-only: use it to edit
    TermPane *tp = editor_term(ed);   focused terminal or NULL
    Workspace *w = layout_ws(&ed->layout);   w->panes[w->active]
    View *v = layout_view(&ed->layout);      focused window's view

## API cheat sheet

Messages and modes (editor.h):

    editor_msg(ed, "Saved %s", name);    bottom line, printf-style
    editor_error(ed, "Cannot ...: %s", strerror(errno));   in red
    editor_set_mode(ed, MODE_NORMAL);

Text (buffer.h; all return 0 or -1 on out-of-memory):

    buffer_snapshot(b)            BEFORE a change: one undo step
    buffer_line(b, row)           const Line *: ->s (NUL-ended), ->len
    buffer_insert_text(b, pos, text, len, &end)
    buffer_delete_range(b, from, to)          [from, to)
    buffer_get_range(b, from, to, &len)       malloc'd copy, you free
    buffer_set_line(b, row, s, len)
    buffer_delete_lines(b, row, count)
    buffer_insert_char(b, c)  buffer_newline(b)  buffer_backspace(b)
    buffer_clamp(b, 0)            put the cursor back on a character
    buffer_next_col(l, col) / buffer_prev_col(l, col)   UTF-8 steps
    b->dirty = 1                  after changing a file's text

Moving (motion.h): motion_left/right/vertical/line_start/line_end/
top/bottom/word_next/word_prev(b, ...).

Files and windows (editor.h, layout.h):

    editor_open(ed, path, force)  show a file (refuses to lose changes)
    editor_save(ed)               :w
    editor_close_view(ed, force)  :q
    editor_scratch(ed, kind, "*name*", text, len, link)  tool window
    layout_split(&ed->layout, SPLIT_RIGHT / SPLIT_BELOW / SPLIT_AUTO)
    layout_focus_pane(&ed->layout, i), layout_cycle_ws(&ed->layout, 1)

Registers and selection:

    editor_set_register(ed, malloc'd_text, len, linewise)  takes it
    editor_visual_bounds(ed, &start, &end)   1 in VISUAL / V-LINE
    act_count(ed)                 count typed before the key, or 1

Other helpers: search_next() (search.h), lookup_word_at() (lookup.h),
runner_capture() / runner_split_args() / parse_diagnostic_line()
(runner.h), syntax_for_path() (syntax.h), wiki_show() (commands.h),
editor_term_open(ed, TERM_RIGHT) (editor_term.h).

## Recipe: a new key (an action)

Example: J joins the next line onto this one.

1. Declare it in src/actions.h:

       void act_join(SoapEditor *ed);

2. Write it in the matching actions_*.c (edit / motion / ui / tools):

       void act_join(SoapEditor *ed)
       {
           Buffer *b = editor_edit_buf(ed);   /* NULL if read-only */
           if (!b || b->cur.row + 1 >= b->nlines || buffer_snapshot(b) < 0)
               return;                        /* snapshot = one undo step */
           b->cur.col = buffer_line(b, b->cur.row)->len;
           buffer_delete_char(b, 1);          /* at end of line: joins */
           b->dirty = 1;
       }

3. One row in `actions[]` in src/keymap.c:

       /* name     function   modes  default keys  help */
       { "join",   act_join,  N,     "J",          "Join lines" },

   Modes (combine with |): N normal, V visual, I insert, T sidebar,
   TM terminal. Several default keys: "J C-j". No default: "". Key
   names: :wiki keybindings ("Key names").

4. `make`. J works, `join` shows in `:wiki keys`, and users can remap
   it in keys.conf. Existing keys.conf files keep working: actions
   they do not mention keep their defaults.

Counts: read `act_count(ed)` (10J), or add the function to `repeats()`
in keymap.c to simply run it count times. A key that must never be
unbound (so nobody locks themselves in) goes in `required[]` in
keymap.c. Renaming an action: add the old name to `renamed[]` in
keyconf.c so old keys.conf files still load.

## Recipe: a new : command

Example: `:upper` upper-cases the current line.

1. In src/commands.c, above the `commands[]` table:

       static int cmd_upper(SoapEditor *ed, const CmdArgs *a)
       {
           (void)a;
           Buffer *b = editor_edit_buf(ed);
           if (!b || buffer_snapshot(b) < 0)
               return -1;
           Line *l = &b->lines[b->cur.row];
           for (size_t i = 0; i < l->len; i++)
               l->s[i] = (char)toupper((unsigned char)l->s[i]);
           b->dirty = 1;
           b->hl_valid = 0;       /* text changed under the highlighter */
           editor_msg(ed, "Upper-cased line %zu", b->cur.row + 1);
           return 0;
       }

2. A row in `commands[]`:

       { "upper", cmd_upper, "Upper-case the current line", 0 },

   The last field is 1 if the command accepts :%upper.

3. `make`. It is listed in `:wiki commands`, keys.conf's [commands]
   reference and Tab completion.

What `a` holds: `a->args` (text after the name, leading spaces
removed), `a->bang` (:upper!), `a->whole_file` (:%upper). Return 0, or
-1 after editor_error(). Bigger commands go in their own file like
commands_ws.c: declare `int cmd_x(...)` in commands.h.

If the argument is a file name, add the command's name to
`path_cmds[]` in complete.c so Tab completes paths for it.

## Recipe: show text in a read-only tool window

The pattern :funcs, K, :wiki and :run use:

    char *text = build_it(&len);            /* your malloc'd text */
    Buffer *out = editor_scratch(ed, BUF_FUNCS, "*mything*", text, len,
                                 link);     /* link may be NULL */
    free(text);                             /* editor_scratch copies */

It opens (or reuses) the workspace's window for that kind, and q closes
it. For a new kind, add it to `BufKind` in buffer.h. To make Enter do
something on its lines, add a branch in `act_follow()`
(actions_tools.c); `b->link` is where you keep context, such as the
source file or folder.

## Recipe: run an external program

Never through a shell. Split a command line, or build argv yourself:

    char wc[] = "wc", l[] = "-l";
    char *argv[] = { wc, l, b->path, NULL };
    char *out; size_t len; int code;
    if (runner_capture(argv, ed->tree.root.path, NULL, NULL, NULL,
                       &out, &len, &code) < 0) {
        editor_error(ed, "Cannot run wc: %s", strerror(errno));
        return -1;
    }
    editor_msg(ed, "%.*s", (int)len, out);  /* or editor_scratch it */
    free(out);

`runner_split_args(line, &argv, &argc)` turns "make -j4" into an argv
(free it with runner_free_args). The static `run_tool()` in
commands_tools.c does all of this plus "Running…", Ctrl+C to cancel and
an output window; a new command there can just call it.

## Recipe: highlight a new language

In src/syntax.c, add the word lists and one row (Python as example):

    static const char *const py_match[] = { ".py", NULL };
    static const char *const py_keywords[] = {
        "def", "class", "return", "if", "elif", "else", "for", "while",
        "import", "from", "as", "with", "try", "except", "None", NULL,
    };

    /* name   match     keywords     types  line  block  preproc md */
    { "python", py_match, py_keywords, none, "#", NULL, NULL, 0, 0 },

`match` holds ".ext" suffixes or exact file names ("Makefile"). Then a
test like test_syntax_c (toks_of() shows one letter per byte: n normal,
k keyword, t type, s string, # number, c comment, p preprocessor).

## Recipe: change or add colours

Every colour is in src/theme.h. A colour is a complete escape:

    .syn_keyword = SGR(FG(204, 140, 110) ";" BG(31, 29, 27)),

SGR("1;" ...) adds bold, "3;" italic, "4;" underline. Change values
in theme_warm(). To add a colour: a field in `Theme`, a value in BOTH
theme_warm() and theme_plain() (NO_COLOR), then use it while drawing
with ab_puts(ab, ed->theme->your_field). A new token type for syntax:
add it to `TokType` in syntax.h before TOK_COUNT and map it to a colour
in render_text.c.

## Recipe: draw something new

Drawing only reads state. Each frame is built into an ABuf (render.h):

    ab_move(ab, row, col);             1-based screen position
    ab_puts(ab, th->status);           switch colour
    ab_put_clipped(ab, text, width);   returns columns used
    ab_pad(ab, n);                     n spaces
    ab_put_field(ab, colour, text, width)   clipped and padded

Where things are drawn: render.c (top bar, sidebar, window title bars,
cursor), render_text.c (file text, highlighting, selection),
render_term.c (terminal cells), render_status.c (status bar and the
message / prompt line). editor_geometry() gives each window's
rectangle: g.pane_x/y/w/h[i], text starting one row below pane_y.

## Recipe: windows and workspaces

Rules about what may be replaced live in editor_files.c; layout.c only
does what it is told and never asks. layout_tile.c is pure maths:
tile_insert / tile_remove / tile_move / tile_resize / tile_rects on a
Workspace, easy to unit-test. Limits are LAYOUT_MAX_PANES (6),
LAYOUT_MAX_COLS (3) and LAYOUT_MAX_WORKSPACES (9) in layout.h.

## Recipe: terminal features

    editor_term_open(ed, TERM_AUTO / TERM_RIGHT / TERM_BELOW /
                     TERM_WORKSPACE)      start a shell somewhere
    editor_term_key(ed, key)              send one key to it
    termpane_paste(tp, text, len)         send text (newline = Enter)
    tp->vt                                its screen: vterm_cell(),
                                          vterm_view_row(), sb_count
    tp->back                              lines scrolled back

Keys in TERM mode go to the program unless bound in [term]. A new
escape sequence the emulator should understand goes in vterm_csi.c
(CSI ... letter) and gets a test that feeds the bytes with vterm_feed()
and checks the cells.

## Recipe: a wiki page

Create docs/wiki/NAME.md; the first line is `# Title — summary`. Plain
text, lines under ~78 columns, indented blocks for code. Mention other
pages as `:wiki name` so Enter follows them. A line that is exactly
`{{keys}}` or `{{commands}}` shows the live table. `make` and it is in
`:wiki`. Details: `:wiki wiki`.

## Recipe: a test

In tests/test_main.c write a function and register it in main():

    static void test_join(void)
    {
        write_file(tmp_path("j.txt"), "a\nb\n");
        SoapEditor *ed = editor_in(tmp_path("j.txt"));
        type(ed, "J");                     /* keys, like you type them */
        CHECK_STR(text_of(editor_buf(ed)), "ab");
        command(ed, "upper");              /* runs :upper */
        CHECK(editor_buf(ed)->dirty);
        editor_free(ed);
    }
    ...
    RUN(test_join);

Helpers: `tmp_path(name)` (a path in the test folder), `write_file`,
`read_file`, `editor_in(file or dir)`, `type(ed, "keys")`,
`keymap_handle(ed, KEY_ENTER / CTRL_KEY('w') / KEY_ALT('h'))` for
special keys, `command(ed, "line")`, `text_of(buffer)`,
`buf_from("text")` for a bare Buffer, `strip_ansi()` on a rendered
frame, `term_shows(tp, "text")` to wait for terminal output, and
`no_children()` to check no processes leaked. CHECK(cond) and
CHECK_STR(got, want) never stop the test; failures are counted.
Leaks fail the run (LeakSanitizer), so free what you allocate.

## Gotchas

- Columns are byte offsets; step with buffer_next_col / prev_col so
  you never land inside a UTF-8 character.
- A Buffer always has at least one line; nlines is never 0.
- Call buffer_snapshot() once before an edit, not after, or undo will
  not restore it. Set b->dirty = 1 for files and b->hl_valid = 0 if
  you change text directly (the highlighter caches comment state).
- editor_buf() can return a terminal's read-only text copy (BUF_TERM);
  use editor_edit_buf() for anything that edits.
- Never write to stdout yourself: the frame is drawn there.
- A key that is a prefix of another in the same mode ("g" and "gg")
  waits for the next key; keys.conf rejects bindings that could never
  fire.
- Alt+key and Esc then key look the same to a terminal; term.c tells
  them apart by timing (both bytes in one read means Alt).
- Tests must not depend on your machine: use tmp_path() and the fake
  $HOME, and set $SHELL to /bin/sh before opening terminals.
