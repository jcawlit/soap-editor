# Hacking — build, install, test, where code lives, add a feature

## Build and install

    make             build ./soap (needs only a C compiler and make)
    make test        unit tests under AddressSanitizer + UBSan
    make clean       remove build/ and ./soap

To have `soap` on your PATH always run your latest build, link it once:

    sudo ln -sf "$PWD/soap" /usr/local/bin/soap

After that every `make` updates the command. (`make install` copies the
binary instead, so it would not follow later builds. `make clean` leaves
the link dangling until the next `make`.)

## Where code lives (src/)

    main.c               start-up and the main loop
    keymap.c             the key -> action table; key dispatch, counts
    keymap_conf.c        reading / writing keys.conf
    keyconf*.c           the keys.conf format (pure)
    actions_*.c          what keys do: edit, motion, ui, tools, indent
    commands.c           the : command table; commands_tools.c for tools,
                         commands_ws.c for :ws
    editor.c             shared state: open, save, close, messages
    layout.c             workspaces and windows (no drawing)
    layout_tile.c        how windows tile: columns, moves, sizes (pure)
    buffer.c undo.c      text and undo (no terminal)
    render*.c            drawing; only reads state
    search.c motion.c indent.c syntax.c syntax_md.c lookup.c   pure helpers
    tree.c               the sidebar's file tree
    runner.c             :run / :make (fork + exec, no shell)
    vterm*.c termpane.c editor_term.c   terminal windows
    wiki.c               this wiki; pages are docs/wiki/*.md

docs/HACKING.md has the architecture diagram and the details.

## Add a feature, start to finish

1. Code: an action (`:wiki keybindings`, "Add a new action") and/or a
   : command (`:wiki commands`, "Add a : command").
2. Test: add a `static void test_x(void)` to tests/test_main.c using
   CHECK(...), and `RUN(test_x);` in main(). Tests drive the editor the
   same way you do: `ed = editor_in(path)`, then `type(ed, "Jx")` for
   keys and `command(ed, "upper")` for : commands.
3. Document: a line in the right docs/wiki page (`:wiki wiki`).
4. `make clean && make && make test`: zero warnings, zero failures.

## House rules

- C11, no libraries beyond libc. Zero warnings with -Wall -Wextra -Werror.
- No strcpy / sprintf / strcat / gets / system(); use snprintf.
- Check every malloc and system call; say who frees non-obvious memory.
- Run programs with fork + execvp and an argument list, never a shell.
- Keep files around 150-350 lines and functions under ~60.
- Keep pure logic (parsing, editing) apart from terminal and file I/O.
