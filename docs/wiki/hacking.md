# Hacking — build, debug, how soap works, recipes for adding features

Everything you need to change soap yourself. Search this page with /
(for example /Recipe or /command). Sections:

    Build, run, install          Core types and state
    Debugging                    API cheat sheet
    Workflow for any change      Recipes (key, key + character, motion,
    House rules                    text object, command, tool window,
    Where code lives               program, language, colour, drawing,
    How a key press flows          windows, terminal, wiki page, test)
                                 Gotchas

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
- A test failure prints `FAIL tests/test_x.c:LINE: condition` and,
  for CHECK_STR, what it got. Tests run in a temp folder with a fake
  $HOME, so they never touch your real keys.conf.
- If the terminal is left in a strange state after a crash: `reset`.

## Workflow for any change

1. Code it (the recipes below).
2. Test it: a `test_x` in tests/ (Recipe: a test).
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
  never a shell, never user text in a shell string. The one exception is
  the AI's run_cmd, a line for /bin/sh that ai_shell.c and
  ai_policy_exec.c check first (docs/HACKING.md).
- No hidden globals: state lives in SoapEditor (src/soap.h). (term.c's
  terminal state is the one exception.)
- Pure logic (parsing, buffer edits, layout maths) stays apart from I/O
  and drawing, so tests can call it directly.
- Files around 150-350 lines, functions under ~60. Split a file in two
  rather than letting it grow (render_status.c came out of render.c).
- No swap files, no config besides keys.conf, no dependencies.

## Where code lives (src/)

    main.c            start-up, the poll() event loop, paste and
                      clipboard hooks
    soap.h            SoapEditor (all state), Mode, Register, History,
                      Jump, OpKind
    keymap_table.c    the action table (name, function, modes, keys,
                      help): every remappable key
    keymap.c          dispatch: counts, sequences, operators, keys
                      that wait for a character, the fixed prompt keys
    keymap_conf.c     loading / writing ~/.config/soap/keys.conf
    keyconf*.c        the keys.conf format and validation (pure)
    actions_motion.c  h j k l w b e 0 ^ $ gg G % f t F T ; , Ctrl+u/d
    actions_edit.c    i a I A o O x dd yy p u, visual y d, INSERT keys
    actions_change.c  r R J P, visual c p, bracketed paste
    operator.c        d c y + motion / text object, D C (operator.h)
    actions_ui.c      prompt, sidebar
    actions_focus.c   going between windows and workspaces, zoom, resizing
    actions_tools.c   K gd Enter q, terminal keys
    actions_indent.c  = and == (indent.c is the pure part)
    history.c         Up / Down in the : and / prompts
    jumps.c           the jump list, Ctrl+o / Ctrl+p
    clipboard.c       copy to the system clipboard (tools or OSC 52),
    mouse.c           SGR mouse clicks, pane-confined drag-to-yank, wheel scroll
                      read it (tools only)
    actions_search.c  / n N, matches while you type
    actions_block.c   VISUAL J K H L: move / shift the selected lines
    repeat.c          "." : records the keys of a change, types them again
    editor_find.c     the file finder; fuzzy.c scores paths (pure)
    editor_paths.c    which folder a typed path is relative to
    editor_root.c     the folder each workspace works in (:cd)
    editor_changes.c  marks beside changed lines, ]c [c; linediff.c
                      compares two texts (pure)
    editor_alert.c    marks for workspaces whose terminal needs you
    ai.c              AI mode: the session, sending, stopping (ai.h)
    ai_agent.c        the answer, the tool calls, the next step
    ai_poll.c         AI mode in the event loop: pipes, time, ticks
    ai_run.c          run_cmd: one command in the background, its result
    ai_approve.c      the question before it: RUN? and its fixed keys
    ai_mention.c      @file #selection @output @term, pinned text
    ai_mission.c      the Brief's window: read in, written back
    ai_launch.c       Go and /run: a clean slate, the budget
    ai_steer.c        what you send while it works: queued for its next request
    ai_slash.c        /commands in the Prompt
    ai_views.c        the drawer (gac), the log, za
    ai_ui.c           its buffers and the workspace's mark
    ai_deck.c         the Flight Deck: where its windows go, gm
    ai_spotlight.c    the Spotlight: the file the AI works on, following it
    ai_roster.c       Mission & Map: the Brief at a glance, where the AI has been
    ai_orch.c         several agents: each one's part of the session, moved
                      in and out; ai_squad.c who works (Go with sections,
                      /spawn, after =); ai_squad_cmd.c /land #N,
                      /land all, /drop #N, /term #N, @all
    ai_text.c         the text in its buffers, cursors that follow
    ai_bars.c         its part of the title bars and the status bar
    ai_cmd.c          :ai and its keys; ai_files.c reads ai.conf
    ai_transport.c    one request through curl; AiMiddleware
    ai_proc.c         a child with three pipes, its own group
    ai_tools.c        the table of tools; ai_read.c has read_file and
                      file_outline, ai_search.c search_grep and
                      list_files, ai_edit.c edit_file, write_file and
                      delete_file, ai_exec.c checks a command for
                      run_cmd; ai_write.c writes
    ai_outline.c      what a source file defines (pure)
    ai_match.c        search_grep's patterns (pure)
    ai_diff.c         hunks, the diff's text, reading it back (pure)
    ai_review.c       the diff window and its keys
    ai_review_text.c  all changes as a diff (pure)
    ai_work.c         where the AI works: :ai land drop resume cleanup
    ai_worktree.c     its git worktree; ai_manifest.c finds old ones,
                      ai_changes.c compares, ai_land.c brings edits into
                      your files, ai_snapshot.c is for no git
    ai_git.c          one git command (no shell, no hooks)
    ai_replace.c      exact, unique replacement (pure)
    ai_brief.c        the Mission Brief: its text; ai_brief_scope.c
                      its scope, ai_brief_update.c update_brief (pure);
                      ai_brief_tool.c is the tool; ai_brief_agents.c
                      the [agent.NAME] sections, whether builders overlap
    ai_fs.c ai_walk.c   the only way to the disk: stays in the project
    ai_policy.c ai_ignore.c   which files are hidden; .gitignore
                      syntax (pure)
    ai_shell.c        run_cmd's line as sh reads it (pure)
    ai_policy_exec.c  which lines run, ask or are refused;
                      ai_policy_filter.c the read-only filters (pure)
    ai_chat.c         the conversation; ai_chat_text.c shows it,
                      ai_request.c and ai_request_claude.c make the
                      JSON, ai_age.c leaves out old results,
                      ai_context.c has the pins
    ai_config.c ai_settings.c ai_models.c   ai.conf
    ai_sse.c ai_event.c ai_json.c ai_strbuf.c   the stream, JSON, strings
                      (pure)
    commands.c        the : command table, :w :wa :q :e :vs :keys ...
    commands_tools.c  :funcs :make :run :term :tabterm :wiki
    commands_files.c  :create :rename :delete, sidebar a r d R
    editor_grep.c     :grep and gr: the search, run in short slices
    grep.c            finding text, the lines of the list (pure)
    results.c         n p Enter Alt+n Alt+p: going through results
    project.c         the project's files, for Ctrl+f and :grep
    commands_text.c   :s and :42
    commands_ws.c     :ws / :workspace
    editor_git.c      git in the sidebar: runs status / add / reset /
                      diff, the list of changes, keys c s v
    git.c             parses git status and diffs (pure)
    editor_refresh.c  when to look at the disk again; reloads files
                      that changed there
    complete.c        Tab completion in the : prompt
    editor.c          lifecycle, messages, geometry, scrolling
    editor_files.c    where files and tools open, save, :q, :qa
    editor_register.c what p and gp paste; the yank that lights up
    editor_rescue.c   unsaved text when soap is cut off, :recover
    turn.c            what agents changed: baselines, accept, reject
    turn_watch.c      when an agent starts and has finished
    review.c          the review window and its keys
    render_popup.c    the popup box; popup.h says how to make another one
    tips.c            :tips: the tips in docs/wiki/tips.md, the popup's keys
    needs.c           :needs: what each workspace is doing, going there
    actions_comment.c gcc / gc, and the comment signs per file name
    vibe.c            :vibe: its three windows, the docs that follow the agent
    render_fade.c     windows without focus in paler colours
    editor_term.c     where terminals open, TERM mode on focus
    editor_term_copy.c  NORMAL on a terminal (its text as a buffer)
    layout.c          workspaces -> windows -> one View each
    layout_tile.c     columns, sizes, moves, rectangles (pure)
    buffer.c buffer_cursor.c undo.c   text, cursor, undo (pure)
    motion.c          moves on a Buffer, incl. e % f t (pure)
    textobj.c         text objects iw aw i" i( a{ ... (pure)
    search.c indent.c lookup.c syntax.c syntax_md.c   pure
    syntax_langs.c    the languages: word lists and one row each (pure)
    wrap.c            where long lines of prose break (pure)
    paint.c           sends only the rows of a frame that changed
    tree.c            the sidebar's file tree, rescan, reveal
    runner.c          run programs: fork + pipe + execvp, diagnostics
    termpane.c        a shell on a pty; vterm*.c is the emulator (pure)
    render_sidebar.c  the file tree with git marks, list of changes
    render*.c         draw a frame (only reads state); theme.h colours
    term.c            raw mode, key decoding, resize signal
    wiki.c            this wiki; tools/wikigen.c embeds docs/wiki/*.md
    tests/test.h      CHECK, CHECK_STR, RUN and the helpers
    tests/test_main.c most tests, main()
    tests/test_editing.c  operators, motions, r R J P, history, jumps,
                      :wa, file ops, paste, clipboard
    tests/test_grep.c :grep, gr, going through results
    tests/test_features.c  search, ".", blocks, finder, change marks,
                      paths, wrap, languages, alerts, paint
    tests/test_ai.c   the pure parts of AI mode
    tests/test_ai_tools.c  what the AI may read, tools, pins
    tests/test_ai_ui.c  AI mode in the editor, with a fake curl
    tests/test_ai_agent.c  turns with tools, za, the Brief, drawer
    tests/test_ai_diff.c   replacing, the editing tools, hunks
    tests/test_ai_review.c  accept, reject, conflicts, no git
    tests/test_ai_worktree.c  the AI's copy: make, land, drop, resume
    tests/test_ai_brief.c  the Mission Brief: read, write, update
    tests/test_ai_exec.c   which commands may run: injection, fuzzing
    tests/test_ai_run.c    commands that run, the question, stopping
    tests/test_ai_help.c   what the AI tests share
    tests/test_git.c  git, background jobs, files changing on disk

## How a key press flows

    main.c run():  editor_refresh_tick() if due (:wiki git), then
                   poll(stdin, resize pipe, git status, git
                   cat-file, the AI's pipes, every terminal's pty)
      term_read_key()            bytes -> int key (term.h: KEY_*,
                                 CTRL_KEY('x'), KEY_ALT('h'))
        KEY_PASTE                the terminal pasted: term_read_paste()
                                 reads it all, act_paste_text() inserts
                                 it (keymap is skipped)
      keymap_handle(ed, key)
        MODE_AI_APPROVE          ai_approve_key() takes it: y a n v
        dispatch()
          ed->await set?         the key is a character for r / f / t /
                                 a text object: give_char() calls
                                 ed->await(ed, key); Esc cancels
                                 digits -> ed->count (NORMAL/VISUAL);
          ed->op and i / a?      a text object: operator_object()
                                 keys collect in ed->pending until they
                                 match a binding of the current mode
          action found           ed->op set? operator_motion(ed, fn):
                                 run the motion, then delete / change /
                                 yank what it covered. Otherwise
                                 keymap_run(): act_x(ed), count times
                                 if listed in repeats(); big moves
                                 (is_jump) go on the jump list
          no binding             cancels a waiting operator; VISUAL i/a
                                 starts a text object; else fallback():
                                 INSERT types the key, the : prompt
                                 adds it, TERM sends it to the shell
        editor_term_sync()       focus left a terminal -> NORMAL;
                                 refresh a terminal's text copy
      editor_scroll(ed)          keep every cursor on screen
      render_frame(ed, &abuf)    one string of ANSI for the whole screen
      paint_update(...)          what differs from the last frame; only
                                 that is written to the terminal

keymap_handle() also tells repeat.c about every key, for ".".

Output from a terminal's program goes termpane_pump() -> vterm_feed()
-> its cell grid, and the next frame draws it. redraw_wait() in main.c
decides when: not in the middle of a program's update, and not at all
for a terminal in another workspace.

## Core types and state

    SoapEditor (soap.h)   everything: layout, tree, mode, register,
                          prompt, message, keys, count, wiki history,
                          prompt history (hist[2]), jump list (jumps)
    ed->await             a function waiting for the next key as a
                          character (r f t, text objects), with
                          await_count and await_key (status bar)
    ed->op                OP_DELETE / OP_CHANGE / OP_YANK waiting for
                          a motion; op_count, op_from, op_motion
    ed->repeat            the keys "." types again
    ed->prompt_sel        the prompt was opened over a selection
    ed->find              the file finder's files and matches
    ed->replacing         INSERT came from R: typing overwrites
    ed->last_find         the last f t F T, for ; and ,
    ed->clip_copy         hook to the system clipboard (NULL in tests);
                          ed->clip_read reads it
    ed->mode              MODE_NORMAL INSERT VISUAL VLINE TREE COMMAND
                          SEARCH FIND TERM; change it with editor_set_mode()
    Layout -> Workspace -> Pane -> View   (layout.h)
                          up to 9 workspaces, 6 panes ("windows") each;
                          a View shows a Buffer *buf OR a TermPane *term
                          (both NULL = empty window)
    Buffer (buffer.h)     lines[0..nlines), cur (row, byte col), dirty,
                          path, kind, readonly, link, undo / redo
    BufKind               BUF_FILE, and read-only BUF_MAN BUF_FUNCS
                          BUF_OUTPUT BUF_WIKI BUF_DIFF BUF_REVIEW
                          BUF_TERM
    Pos                   { row, col }; col is a BYTE offset (UTF-8)
    Register              text, len, linewise: ed->reg is the last yank
                          (p), ed->del the last delete (gp)
    Turns (ed->turns)     per repository: the baseline, how many files
                          changed, what can be undone (turn.h)
    GitPanel (ed->git)    git's last answer (st), the running job, the
                          list of changes and its selection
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
    buffer_move_lines(b, first, last, 1)   swap with the line below (-1
                                  above)
    b->dirty = 1; b->edits++      only after changing b->lines directly;
                                  the functions above do it for you

Moving (motion.h; all pure, on a Buffer):

    motion_left/right/vertical/line_start/line_end/top/bottom(b, ...)
    motion_word_next/word_prev/word_end/first_nonblank(b)
    motion_match_pair(b)                 % ; 0 if no bracket / partner
    motion_find_char(b, ch, forward, till, again, count)   f t F T
    motion_text_object(b, at, 'w', around, &from, &to)
                                         1 = [from, to), 2 = whole lines
    motion_char_class(c)                 CLS_SPACE / CLS_WORD / CLS_PUNCT
    motion_step_fwd / motion_step_back(b, &pos)   one position, across
                                         lines; 0 at the start / end
    motion_partner(b, pos, &out)         bracket at pos -> its partner

Operators (operator.h):

    operator_apply(ed, OP_DELETE, from, to, linewise)
                          delete / change / yank [from, to) as if typed:
                          register, undo step, INSERT for a change
    keymap_run(ed, fn)    run an action as if its key was typed

Files and windows (editor.h, layout.h):

    editor_open(ed, path, force)  show a file (refuses to lose changes)
    editor_save(ed, force)        :w, :w!
    editor_write(ed, b, force)    the same for any buffer; refuses if
                                  it changed on disk
    editor_refresh_soon(ed)       call after changing files on disk:
                                  updates the tree, git, open files
    editor_close_view(ed, force)  :q
    editor_scratch(ed, kind, "*name*", text, len, link)  tool window
    layout_split(&ed->layout, SPLIT_RIGHT / SPLIT_BELOW / SPLIT_AUTO)
    layout_focus_pane(&ed->layout, i), layout_cycle_ws(&ed->layout, 1)

Registers and selection:

    editor_set_register(ed, malloc'd_text, len, linewise)  takes it
    editor_yanked(ed, text, len, linewise, from, to)  a yank: also to the
                                  clipboard, and it lights up
    editor_deleted(ed, text, len, linewise)  a delete, for gp
    editor_paste_source(ed, 0)    the Register p pastes (1: gp), or NULL
    editor_visual_bounds(ed, &start, &end)   1 in VISUAL / V-LINE
    editor_visual_range(ed, &from, &to)      the same as [from, to)
    act_count(ed)                 count typed before the key, or 1

Jumps, history, sidebar:

    jumps_record(ed)              put the cursor on the jump list
    history_add(&ed->hist[0], "line")       [0] ':' and [1] '/'
    tree_rescan(&ed->tree)        reread every open folder
    tree_reveal(&ed->tree, abs_path)        open folders, select it
    sidebar_selection(ed, buf, cap, &is_dir)  its path, also in the
                                  list of changes (editor_git.h)

Paths (editor_paths.h):

    path_resolve(ed, typed, PATH_EXISTING / PATH_NEW, buf, cap)
                                  full path for what the user typed: use
                                  it in every command that takes a file
    window_dir(ed, buf, cap)      the focused window's folder
    editor_root(ed)               the workspace's folder (editor_root.h)

Other helpers: search_next() (search.h), lookup_word_at() (lookup.h),
runner_capture() / runner_split_args() / parse_diagnostic_line()
(runner.h), syntax_for_path() (syntax.h), wiki_show() (commands.h),
editor_term_open(ed, TERM_RIGHT) (editor_term.h).

## Recipe: a new key (an action)

Example: ~ toggles the case of the character under the cursor and
moves right (3~ does three).

1. Declare it in src/actions.h:

       void act_toggle_case(SoapEditor *ed);

2. Write it in the matching actions_*.c (edit / change / motion / ui /
   tools); this one needs `#include <ctype.h>`:

       void act_toggle_case(SoapEditor *ed)
       {
           Buffer *b = editor_edit_buf(ed);        /* NULL if read-only */
           if (!b || b->cur.col >= buffer_line(b, b->cur.row)->len ||
               buffer_snapshot(b) < 0)
               return;                             /* snapshot = one undo step */
           Line *l = &b->lines[b->cur.row];
           unsigned char c = (unsigned char)l->s[b->cur.col];
           l->s[b->cur.col] = (char)(isupper(c) ? tolower(c) : toupper(c));
           b->dirty = 1;
           b->edits++;                             /* for . and the change marks */
           b->hl_valid = 0;                        /* text changed under the highlighter */
           motion_right(b, 0);
       }

3. One row in `actions[]` in src/keymap_table.c:

       /* name           function          modes  keys  help */
       { "toggle_case",  act_toggle_case,  N | LATER, "~", "Toggle case" },

   LATER means: if somebody's keys.conf already uses ~, theirs wins.

   Modes (combine with |): N normal, V visual, I insert, T sidebar,
   TM terminal; OP marks an operator (see Recipe: a motion). Several
   default keys: "~ C-u". No default: "". Key names: :wiki keybindings.
   Check the key is free first: `:wiki keys` lists every bound key,
   and a clash fails `make test` (test_keymap_tables).

4. Counts: add `act_toggle_case` to `repeats()` in keymap.c so 3~ runs
   it three times (or read `act_count(ed)` inside the action).

5. `make`. ~ works, `toggle_case` shows in `:wiki keys`, and users can
   remap it in keys.conf. Existing keys.conf files keep working: actions
   they do not mention keep their defaults.

A key that must never be unbound (so nobody locks themselves in) goes
in `required[]` in keymap_table.c. Renaming an action: add the old
name to `renamed[]` in keyconf.c so old keys.conf files still load.

## Recipe: a key that waits for a character (like r, f, t)

The action stores a function in `ed->await`; dispatch() gives it the
next key instead of looking that key up. Esc and Ctrl+c cancel.

    static void got_char(SoapEditor *ed, int key)
    {
        editor_msg(ed, "You typed %c, count %zu", key, ed->await_count);
    }

    void act_ask(SoapEditor *ed)
    {
        ed->await = got_char;               /* the next key goes there */
        ed->await_key = 'M';                /* shown in the status bar */
        ed->await_count = act_count(ed);    /* 3M: keep the count */
    }

Bind act_ask like any action (Recipe: a new key, e.g. key "M"). The
count must be saved in the action: it is reset before the character
arrives. `key` is a raw key code: check `key >= 32 && key <= 126` for
a printable character, KEY_ENTER for Enter. See replace_with() in
actions_change.c and got_char() in actions_motion.c.

## Recipe: a motion that operators can use

Any action that only moves the cursor works after d c y once it is
listed in `motion_kind()` in operator.c:

    excl[]   exclusive: stops before where the cursor lands (w b h 0)
    incl[]   inclusive: includes that character (e $ % f t)
    line[]   linewise: whole lines from start to end row (j k gg G)

Write the move as a pure function in motion.c (it gets a Buffer, sets
b->cur), wrap it in an act_ function in actions_motion.c, add a table
row with modes N | V, then add the act_ function to one of the three
lists. dX, cX and yX then work, with counts (d3X, 3dX). A move that
waits for a character (like f) works too: operator_finish() runs once
the character arrives.

## Recipe: a text object

Text objects live in motion_text_object() in textobj.c. It gets the
character typed after i or a, and returns [from, to) with `to`
exclusive. Example: il (the line without its indent) and al (all of it):

    case 'l': { /* il: the line without its indent; al: all of it */
        const Line *l = &b->lines[at.row];
        size_t s = 0;
        while (!around && s < l->len && (l->s[s] == ' ' || l->s[s] == '\t'))
            s++;
        *from = (Pos){ at.row, s };
        *to = (Pos){ at.row, l->len };
        return 1;
    }

Return 0 for "no such object here" (nothing happens), 1 for a range of
characters, 2 when the range is whole lines (from.row to to.row). It
then works with every operator (dil, cil, yal) and in VISUAL (vil).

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
           b->edits++;            /* for the change marks */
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
`path_cmds[]` in complete.c so Tab completes paths for it, and turn it
into a full path with path_resolve() (editor_paths.h). Commands
are added to the : history automatically (Up recalls them).

A command that moves the cursor far (like :grep's Enter) should call
`jumps_record(ed)` first, so Ctrl+o can come back.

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

For something slow that should not block typing, use a background job:
runner_start(&job, argv, cwd), poll job.fd in main.c's loop, and
runner_job_pump(&job) until it returns 1. `git status` does this
(git_panel_start() and git_panel_pump() in editor_git.c).

## Recipe: highlight a new language

In src/syntax_langs.c, add the word lists and one row (Lua as example):

    static const char *const lua_match[] = { ".lua", NULL };
    static const char *const lua_keywords[] = {
        "and", "do", "else", "elseif", "end", "for", "function", "if",
        "local", "nil", "not", "or", "return", "then", "while", NULL,
    };

    { .name = "lua", .match = lua_match, .keywords = lua_keywords,
      .types = none, .line_comment = "--" },

`match` holds ".ext" suffixes or exact file names ("Makefile"). Other
fields you may set: .block_open / .block_close (comments over several
lines), .multi (strings over several lines that open and close with the
same mark, like """ or `), .decorators (@name), .key_strings (JSON
keys), .c_preproc (#include). The language also works in Markdown code
blocks, by its name or extension. Then add lines to test_languages in
tests/test_features.c (toks() shows one letter per byte: n normal,
k keyword, t type, s string, # number, c comment, p preprocessor). There
is room for SYNTAX_LANGS_MAX languages; the build says when it is full.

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

Where things are drawn: render.c (top bar, window title bars, cursor),
render_sidebar.c (file tree, git changes), render_text.c (file text, highlighting, selection),
render_term.c (terminal cells; term_color.c keeps them readable), render_status.c (status bar and the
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

Tests are split by topic: tests/test_main.c (with main()),
tests/test_editing.c, tests/test_features.c and tests/test_git.c; every tests/*.c is compiled in. Shared helpers
and the CHECK macros are in tests/test.h. In test_editing.c, write a
function and add it to run_editing_tests():

    static void test_toggle_case(void)
    {
        write_file(tmp_path("tc.txt"), "  abc def\n");
        SoapEditor *ed = editor_in(tmp_path("tc.txt"));
        type(ed, "w3~");                   /* keys, like you type them */
        CHECK_STR(text_of(editor_buf(ed)), "  ABC def");
        command(ed, "q!");                 /* runs :q! */
        editor_free(ed);
    }
    ...
    RUN(test_toggle_case);

A new test file: include "test.h", write `void run_x_tests(void)`,
declare it in test.h and call it from main() in test_main.c.

Helpers: `tmp_path(name)` (a path in the test folder), `write_file`,
`read_file`, `editor_in(file or dir)`, `type(ed, "keys")`,
`keymap_handle(ed, KEY_ENTER / CTRL_KEY('w') / KEY_ALT('h'))` for
special keys, `command(ed, "line")`, `text_of(buffer)`,
`buf_from("text")` for a bare Buffer, and in test_main.c only:
`strip_ansi()` on a rendered frame, `term_shows(tp, "text")` to wait
for terminal output, `no_children()` to check no processes leaked.
To test the clipboard, set `ed->clip_copy` to your own function; to
test a paste, call `act_paste_text(ed, text, len)`. CHECK(cond) and
CHECK_STR(got, want) never stop the test; failures are counted.
Leaks fail the run (LeakSanitizer), so free what you allocate.

## Gotchas

- Columns are byte offsets; step with buffer_next_col / prev_col so
  you never land inside a UTF-8 character.
- A Buffer always has at least one line; nlines is never 0.
- Call buffer_snapshot() once before an edit, not after, or undo will
  not restore it. Set b->dirty = 1, b->edits++ and b->hl_valid = 0 if
  you change text directly (the highlighter caches comment state;
  "." and the change marks watch the counter).
- editor_buf() can return a terminal's read-only text copy (BUF_TERM);
  use editor_edit_buf() for anything that edits.
- Never write to stdout yourself: the frame is drawn there.
- A key that is a prefix of another in the same mode ("g" and "gg")
  waits for the next key; keys.conf rejects bindings that could never
  fire. Operators (modes | OP) are the exception: "d" fires at once
  and handles the next key itself, so "dd" on delete_line is harmless.
- Ctrl+i is the same byte as Tab, Ctrl+m as Enter, Ctrl+[ as Esc: a
  terminal cannot tell them apart. That is why jump_forward is Ctrl+p.
- Before adding a default key, check `:wiki keys` for clashes. Tests
  that remap to a "free" key (test_keyconf_lockout uses Q) break if you
  take that key; pick another or update the test.
- An action that waits for a character must save the count itself
  (ed->await_count): dispatch() resets ed->count after the action.
- Text arriving as a terminal paste never goes through keymap_handle();
  if your mode needs pasted text, handle it in act_paste_text().
- Alt+key and Esc then key look the same to a terminal; term.c tells
  them apart by timing (both bytes in one read means Alt).
- Tests must not depend on your machine: use tmp_path() and the fake
  $HOME, and set $SHELL to /bin/sh before opening terminals.
