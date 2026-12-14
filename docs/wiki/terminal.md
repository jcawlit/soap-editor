# Terminal — run code: Ctrl+t, :term, :run, :make

## A shell inside soap

    Ctrl+t or :term   open your $SHELL in a new window, in the project
                      folder (placement: :wiki windows)
    :vs  /  :hs       open one to the right / below
    :tabterm          open one in a new workspace

A new terminal starts in TERMINAL mode: every key goes to the shell.
Run anything:

    make && ./app
    python3 main.py

## Getting out (and back)

    Ctrl+h/j/k/l      move to the window left / below / above / right
    Alt+h/j/k/l       move the terminal window itself (:wiki windows)
    Ctrl+\            stay on the terminal but switch to NORMAL
    i or a            (in NORMAL on a terminal) type into it again
    :q                close the terminal and end its shell

Moving onto a terminal with Ctrl+h/j/k/l leaves you in NORMAL, so you
can pass over it to another window. Press i to type into it.
When the program exits the window says so; q or :q closes it.

To leave a terminal, use Ctrl+\ (or Ctrl+h/j/k/l). A letter sequence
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
                        (newlines are Enter), then back to TERMINAL
    Enter               on a "file:line:" error: open it there
    i                   back to typing

Yanks go to the same register as in files, so yank in a terminal and p
in a file window (or the other way round) to copy across windows. They
also go to the system clipboard (:wiki start, "Copy and paste"), and
your terminal's paste (Ctrl+Shift+V) in TERMINAL mode goes straight to
the program.
Your terminal's own mouse selection still works too: soap never captures
the mouse (hold Shift in terminals that need it).

## One-shot commands with captured output

    :run ./app arg    run a program, wait, and show its output in a split
    :make [target]    run make in the project folder

The output window shows the command, its output, and [ok] or [exit N].
Enter on a "file:line: error" line opens that file at that line.
q closes the output. Ctrl+C cancels a running :run or :make.

Commands are run directly (no shell), so pipes and && need :term.

## soap inside soap

Running soap in a terminal window works and keeps its colours (the
terminal passes 24-bit colour through). It is a full soap with its own
sidebar; Ctrl+b hides that if the window is narrow. Keys go to the inner
soap, except the ones soap catches in a terminal (Ctrl+h/j/k/l, Alt+h/j/k/l,
Ctrl+\): those act on the outer one.
