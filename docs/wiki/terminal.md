# Terminal — run code: Ctrl+t, :term, :run, :make

In short: Ctrl+t opens your shell in a window. Alt+h/j/k/l goes to
another window, Alt+e stays and stops typing: its output scrolls, searches (/) and yanks (y) like a
file, and i types into it again. :run and :make show a command's output
with Enter on errors.

## A shell inside soap

    Ctrl+t or :term   open your $SHELL in a new window, in the folder
                      of the window you are in (:wiki commands,
                      "Paths"; placement: :wiki windows)
    :vs  /  :hs       open one to the right / below
    :tabterm          open one in a new workspace

A new terminal starts in TERMINAL mode: every key goes to the shell.
Run anything:

    make && ./app
    python3 main.py

Colours stay readable: text a program draws in black, dark grey or any
colour too close to the background is lightened (or darkened on a light
background) just enough to read. The hue stays.

## Getting out (and back)

    Alt+h/j/k/l       go to the window left / below / above / right
                      (Ctrl+h/j/k/l too)
    Alt+u  Alt+i      the previous / next workspace
    Alt+o  Alt+1..9   the window before this one; a workspace
    Alt+z             the terminal on the whole screen, and back
    Alt+Shift+h/j/k/l move the terminal window itself (:wiki windows)
    Alt+e             stay on the terminal but switch to NORMAL, and
                      back (Ctrl+\ leaves too)
    Alt+;             a : command, then you type on
    i or a            (in NORMAL on a terminal) type into it again
    :q                close the terminal and end its shell (refuses while
                      a program runs in it; :q! stops that)

Going to a terminal you arrive in NORMAL: press i to type. Its output
goes on and stays in view until you move the cursor; then the view stays
where you read, and i goes back to the newest output.
When the program exits the window says so; q or :q closes it.

To leave a terminal, use the Alt keys. A letter sequence
such as jj is possible (:wiki keybindings) but not recommended: it
steals j from programs like man and less.

## Scroll, search, yank and paste (NORMAL on a terminal)

In NORMAL, a terminal's output (its scrollback and screen) works like a
read-only file. The cursor starts where the program's cursor is:

    h j k l  w b  0 $   move; the view scrolls back with you
    Ctrl+u / Ctrl+d     half a screen up / down
    gg / G              the oldest line / the last one
    / n N               search the output
    v  V  then y        select and yank (charwise / whole lines)
    yy                  yank the line
    p  P                type the yanked text into the program
                        (newlines are Enter), then back to TERMINAL;
                        gp: what you deleted last
    Enter               on a "file:line:" error: open it there
    i                   back to typing

Yanks go to the same register as in files, so yank in a terminal and p
in a file window (or the other way round) to copy across windows. They
also go to the system clipboard (:wiki start, "Copy and paste"), and
your terminal's paste (Ctrl+Shift+V) in TERMINAL mode goes straight to
the program. A long line that the terminal wrapped is yanked as one line.

Your terminal's own mouse selection still works too: soap never captures
the mouse (hold Shift in terminals that need it).

## One-shot commands with captured output

    :run ./app arg    run a program, wait, and show its output in a split
                      (in the folder of the window you are in)
    :make [target]    run make in the project folder

The output window shows the command, its output, and [ok] or [exit N].
Enter on a "file:line: error" line opens that file at that line.
q closes the output. Ctrl+C cancels a running :run or :make.

Commands are run directly (no shell), so pipes and && need :term.

## Agents and long commands in another workspace

Start a CLI agent or a long build, then work in another workspace (Tab).
The top bar marks the workspace when it needs you:

    [2: claude !]   it rang the bell, sent a notification, or went
                    quiet for 3 seconds after working for a while: it
                    probably waits for an answer
    [2: sh ✓]       the command finished and the shell is back

The AI workspace gets the same marks (:wiki ai).

Going there clears the mark. "Went quiet" is a guess: a program that
only thinks without printing anything gets a ! as well.

A program that redraws its screen is shown one whole update at a time,
so its cursor does not jump around. Output in other workspaces is read
but costs no drawing.

## Change it yourself

- When a mark appears: PROMPT_MS, QUIET_MS and STREAK_MS in
  src/editor_alert.c. The marks: draw_header() in src/render.c; their
  colour: ws_alert in src/theme.h.
- How much contrast terminal text gets: TERM_MIN_CONTRAST in
  src/term_color.h; the 16 base colours: base16 in src/term_color.c.
- How long drawing waits for a program: PAUSE_MS, UPDATE_MS, CURSOR_MS
  and SYNC_MS in src/main.c.

## soap inside soap

Running soap in a terminal window works and keeps its colours (the
terminal passes 24-bit colour through). It is a full soap, but it starts
with its sidebar hidden: the outer one already has one. Ctrl+b shows it.
(Programs in a soap terminal see SOAP_LEVEL=1, or 2 one soap deeper.)
Keys go to the inner
soap, except the ones soap catches in a terminal (Ctrl+h/j/k/l, Alt+h/j/k/l, with Shift too,
Alt+o, Alt+z, Alt+e, Alt+u, Alt+i, Alt+m, Alt+r, Alt+w, Alt+;, Alt+1..9, Ctrl+\): those act on the outer one.
