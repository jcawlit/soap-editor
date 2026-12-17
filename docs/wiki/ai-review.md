# AI review — accept or reject the model's edits; its copy of the project

In short: the model edits a copy of your project (a git worktree), never
your files. :ai diff lists its edits as hunks; a accepts one into your
files, x rejects it. gal lands all that is left. What you accept is on
disk, not staged. Overview: :wiki ai

## Keys in :ai diff

    ]c  [c         next, previous hunk
    a  A           accept the hunk / the whole file
    x              reject the hunk
    r              reject it and say why: you go on typing in the Prompt
    gf, Enter      open your file at this line; :ai diff comes back
    q              close; nothing is lost
    L, gal         land everything left (:ai land, /land)
    X X, gax gax   drop everything, asking first (:ai drop, /drop;
                   :ai! drop does not ask)

The status bar counts what waits: 4hunks.

## When your file changed too

Changes in other places go together. In the same place you get both,
between <<<<<<< and >>>>>>>, and soap names the files: resolve them,
then x the hunk (or gax when all is done). A file with unsaved edits
asks you to :w first. Your index, branches and stash never change.

## The copy

- It starts from your files on disk, uncommitted changes too. Files git
  does not know yet and unsaved edits are not in it (the Transcript
  names them).
- Ignored files are not in it. A folder your build needs, such as
  node_modules: `[worktree] link` in ai.conf links it. Submodules are
  empty.
- Without edits waiting, each message starts from a fresh copy.
- soap closed with edits waiting? They are kept: :ai says
  [1 saved worktree · :ai resume / :ai cleanup]. They live in
  ~/.cache/soap/wt.
- A binary or mode-only change shows as a line starting with \ and goes
  whole. ␍ at a line end is a Windows line end.
- It cannot edit .gitignore, .aiignore or .soap-ai.conf.

## Without git

In a folder without git (or without a commit) there is no copy: the
model edits your files and the status bar says "no-git: snapshot". soap
remembers each file as it was, until it closes. :ai diff works the
same: x takes a hunk back, gax takes back all, except files you or a
command changed after it.
