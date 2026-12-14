# Terminal — run code: Ctrl+t, :term, :run, :make

## A shell inside soap

    Ctrl+t or :term   open your $SHELL in a new window, in the project
                      folder (placement: :wiki windows)
    :vs  /  :hs       open one to the right / below
    :tabterm          open one in a new workspace

You are now in TERMINAL mode: every key goes to the shell. Run anything:

    make && ./app
    python3 main.py

## Getting out (and back)

    Ctrl+h/j/k/l      move to the window left / below / above / right
    Alt+h/j/k/l       move the terminal window itself (:wiki windows)
    Ctrl+\            stay on the terminal but switch to NORMAL
    i                 (in NORMAL on a terminal) type into it again
    Ctrl+u / Ctrl+d   (in NORMAL) scroll back through its output
    :q                close the terminal and end its shell

Moving onto a terminal with Ctrl+h/j/k/l types into it straight away.
When the program exits the window says so; q or :q closes it.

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
