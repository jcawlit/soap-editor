# Git — branch, changed files, staging and diffs in the sidebar

In short: inside a git repository the sidebar shows the branch and
marks changed files (M modified, S staged, ? new, U conflict). In the
sidebar, c lists only the changes, s stages or unstages, v shows the
diff. Without git the sidebar is just the file tree.

## What the sidebar shows

     soap/     main ↑1 ●3     folder, branch, 1 commit to push, 3 changes
     ▾ src/             ●     something inside changed
         render.c       M
         git.c          ?

    main ↑1 ↓2   the branch; commits you have that its upstream does not
                 (↑, to push) and the reverse (↓, to pull). A detached
                 HEAD shows the commit: (a1b2c3d)
    ●3           how many files changed (in the whole repository)

    M   modified: has changes that are not staged
    S   staged: all its changes will be in the next commit
    ?   new: git does not track it yet
    U   unmerged: a conflict to fix
    ●   a folder with changes inside
    dim ignored by git (.gitignore)

## Keys (in the sidebar, Ctrl+h)

    c       list only the changes; c again goes back to all files
    s       stage the selected file or folder; if everything in it is
            staged already, unstage it
    v       show its diff; v again moves into the diff window
    Enter   open the file. In the list of changes, a deleted file shows
            its diff, and a new folder is shown in the file tree
    R       ask git again right now

s and v work in the file tree as well as in the list of changes.

## The list of changes (c)

     M  src/main.c       staged
      M src/tree.c       modified, not staged
     MM src/git.c        staged, then modified again
     ?? notes.txt        new
     D  old.c            deleted, staged (" D": not staged)
     R  new.c            renamed, staged
     UU both.c           conflict

The two letters are the ones `git status -s` prints: the first is what
is staged, the second what is not. Long paths lose their start (…).

A typical round: c, then on each file v to read the diff and s to stage
it, then commit in a terminal (Ctrl+t, git commit).

## The diff window

It shows everything that changed since the last commit, staged or not.
After v the focus stays in the sidebar, so j v j v walks through the
files. Inside the diff, Enter opens the file at that line, / searches
and q closes it.

## Marks beside changed lines

In a file window, the gap between the line number and the text shows
what differs from the last commit, also while you type:

    green bar     a new line
    amber bar     a changed line
    red dash      lines were deleted here

    ]c            to the next change (3]c: the third)
    [c            to the previous one

Files git does not track have no marks. A commit in a terminal clears
them about 2 seconds later. Ctrl+o comes back from ]c and [c.

## Conflicts

After a merge stops, conflicted files show U. Open the file, fix the
parts between <<<<<<< and >>>>>>>, :w, then s marks it resolved. s
refuses while the file still has <<<<<<< lines.

## When it updates

When soap starts, after :w, file operations, :make, :run, s and R, and
about 2 seconds after something happens in a terminal window (so after
git checkout or git commit there). Changes made outside soap show at the
next of these; R forces one. git runs in the background, so a large
repository does not slow down typing.

## Files that change on disk

git checkout, git pull or a formatter can change a file you have open:

    no unsaved edits   soap reloads it at the next update and says so;
                       u brings the old text back
    unsaved edits      your text stays and soap warns you. :w refuses;
                       :w! writes yours over it, :e! loads the disk's
                       (u brings yours back)
    deleted            your text stays; :w writes the file again

:w always checks, so it never silently overwrites somebody's change.
The same goes for :wa and :wq (:wa! and :wq! overwrite).

## What is not here

Commit, push, pull, log, rebase: use a terminal (Ctrl+t), or
`:run git log --oneline` for output in a window.

## Change it yourself

- Other keys: `:keys`, section [tree], git_changes, git_stage and
  git_diff (:wiki keybindings).
- Colours: the git_* and syn_add / syn_del fields in src/theme.h.
- Marks beside lines: render_buffer_row() in src/render_text.c draws
  them, src/linediff.c compares, src/editor_changes.c asks git for the
  committed text. To compare with another commit, change "HEAD:./%s".
- Letters: letter[] in draw_tree_row(), src/render_sidebar.c.
- How often a terminal triggers an update: SETTLE_MS and SPACING_MS in
  src/editor_refresh.c.
- A new git key, for example one that discards changes: copy
  act_git_stage() in src/editor_git.c. It finds the selected path, runs
  git with an argv (never a shell) and calls editor_refresh_soon(). Then
  add a row to the table (:wiki hacking, "Recipe: a new key").
- Show something else from `git status`: git_parse_status() in src/git.c
  reads its output; tests/test_git.c has examples of every record.
