# Review — what the agent changed: accept or reject it, change by change

In short: run a coding agent (Antigravity, Claude Code, Codex, aider ...)
in a terminal window and talk to it as always. When it stops, the top
bar says how many files it changed. Alt+r shows the changes: a accepts
one, x takes it out of the file again, u undoes either.

## A round

    Ctrl+t, agy       your agent, in a terminal window
    write, Enter      soap remembers how every file is now
    ...               it works; you can edit other files
    Alt+r             what it changed since, in any mode
    a / x ...         go through it
    q                 back to the agent, typing

    top bar:    agy: 3 files to review · Alt+r

Only its changes are shown, not what you had changed and not committed
before. What you save yourself with :w meanwhile is not shown either,
unless the agent had changed that file too.

You can answer its questions or send more before you review: changes add
up until you have accepted or rejected them all. Then the next message
starts a new round.

## Keys in the review

    a  x       accept / reject this change
    A          accept all of this file
    L  X       accept / reject everything
    u          undo the last accept or reject (up to 50)
    n  p       next / previous change (]c and [c too)
    Enter      open the file at this line; Alt+r comes back
    Alt+r      read it anew, if the agent went on meanwhile
    Alt+z      show the other windows beside it
    q          close it

Accepting only ticks a change off: the file has it already. Rejecting
changes the file. Both take exactly what you see; if the agent changed
the same lines again since, x refuses and shows the new text.

x does not touch a file you have unsaved edits in: save or undo them
first.

## Commands

    :review         the same as Alt+r
    :review start   count from now on: for changes made by something
                    else, or to skip what is there

## When it does not start

- The folder the agent runs in must be in a git repository (`git init`
  is enough, nothing has to be committed). If your whole home folder is
  one, only `:review start` begins a round there.
- Files git ignores are not shown.
- The round starts when you press Enter in a program (not at the shell's
  prompt), or when a known agent is started with a task (`agy "fix it"`).
  Editors, pagers, git, ssh and the like do not start one.
- soap finds the program through /proc, so on macOS only
  `:review start` works.
- The agent counts as finished when it rings the bell, exits, or prints
  nothing for 3 seconds.

## What it does to your repository

Nothing you would notice: your index, stash, branches and commits stay
as they are. The state to compare with is an index file of soap's own in
~/.cache/soap/review, gone when soap quits. The contents of files that
were not committed are stored as loose objects in .git, as `git add`
does; git removes them by itself after some weeks.

A review does not outlive soap: quit, and the changes are simply in your
files, as they were all along.

## Change it yourself

- Agents that start a round without a message: agents[] in
  src/turn_watch.c. Programs that never do: no_agents[] there.
- When it counts as finished: QUIET_MS and PROMPT_MS there.
- The baseline, accepting, rejecting: src/turn.c. The window and its
  keys: src/review.c, review_view_action().
- Another key than Alt+r: `review` in :keys (:wiki keybindings).
