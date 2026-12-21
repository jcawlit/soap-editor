# Windows — workspaces and windows: open, move, resize, close

In short: the screen is a workspace (up to 9; Tab goes to the next)
with up to 6 windows. :vs and :hs split, Alt+h/j/k/l moves between
windows, Alt+u / Alt+i between workspaces, :q closes a window. Each workspace works in a folder: :cd DIR, or
:cd in a terminal to take its folder.

## The pieces

    workspace   the whole screen; up to 9, listed in the top bar
    window      a box inside a workspace; up to 6. It shows one thing:
                a file, a terminal, or a tool (wiki, man page, output)
    sidebar     the file tree on the left; Ctrl+h reaches it like a window

Windows sit in up to 3 columns, and each column is a stack of windows.
So "one big window on the left, three stacked on the right" is just a
left column with one window and a right column with three.

## Open a window

    :vs [path]     vertical split (:vsplit also works)
    :hs [path]     horizontal split (:sp / :split also work)
    :w [path]      save (with a path: Save As); :x saves and closes
    :theme [name]  switch theme (tokyo, warm, forest, rose, paper)
    :set [opt]     nu/nonu rnu/nornu wrap/nowrap ts=N et/noet
    Ctrl+t         a terminal in a new window, placed for you
    Alt+t          new empty workspace from any mode
    :tabterm       a new workspace with a terminal in it

With a path, :vs and :hs show that file; without one, a terminal.
Ctrl+t (and :term) put the 2nd window beside the first, and each one
after that below the window you are in. In an empty window Ctrl+t just
fills it. When the workspace already has 6 windows, Ctrl+t opens a new
workspace for the terminal.

## What a window shows

    :e path        show a file in this window instead
    :e! path       the same, throwing away unsaved changes here
    :e!            reread this file from disk (u undoes it)
    sidebar Enter  the same as :e

:e refuses to drop unsaved changes (:w first, or :e!). A running
terminal is never replaced: the file opens in another window instead.
The same file in two windows is one buffer: edits show in both.

A saved file that is in no window any more is remembered (the last 16):
open it again and the cursor is where it was, and u still undoes.

Tools open in their own window: the wiki, K (man page), :funcs, and the
output of :run / :make, git diffs. Each kind reuses its window; q closes it.

## Move around: Alt

    Alt+h/j/k/l    the nearest window left / below / above / right
    Alt+g          toggle focus between agent terminal and code pane
    Alt+o          back to the window you were in before, also when it
                   is in another workspace; again to return
    Alt+u  Alt+i   the previous / next workspace
    Alt+t          new empty workspace
    Alt+1 .. 9     workspace 1 .. 9
    Alt+</>/+/-    resize the active window (g= equalizes all windows)
    Alt+w          what needs me? (below)
    Alt+z          zoom: this window alone on the whole screen; again
                   for all of them
    Alt+e          stop typing (NORMAL); on a terminal, again to type on
    Alt+;          the : prompt; in a terminal you type on after it

These work in every mode: while you type, and in a terminal.
Ctrl+h/j/k/l do the same as Alt+h/j/k/l, but not in INSERT.

You always arrive in NORMAL, in a file and in a terminal: i types. So
Alt+l, i, a message to your agent, then Alt+h and you are in the file,
ready to move. Only a terminal you just opened is typed into at once.

To arrive typing instead, change focus_arrive() in src/actions_focus.c:
after editor_set_mode(), editor_term_enter(ed); types into a terminal
and does nothing on a file. Then run make.

While zoomed, Alt+o swaps which window fills the screen; Alt+h/j/k/l,
Ctrl+b or a new split show all of them again. The top bar says (zoom).

The focused window is the one with the bright amber title bar and a ▶
before its name; the text of all the others is paler.
When the sidebar has focus, its title and border are lit instead.

To change how strong that is, edit fade (percent; 0 = off), tab_active
and border_active in src/theme.h and run make (:wiki hacking, "Recipe:
change or add colours").

## What needs me? Alt+w

A popup with every workspace, what runs in it and the last thing it
said; :needs opens it too. The most urgent one is selected.

    ! waiting for you   it rang the bell, or went quiet after working
    ✓ finished          the command is done
    working / quiet     it printed something just now / it did not
    at the prompt       a shell with nothing running
    3 to review         files its agent changed (:wiki review)

    1 .. 9              go to that workspace, to the window that waits
    j  k  Enter         choose one and go there
    q  Esc  Alt+w       close it; you are where you were

soap cannot look into a program, so "waiting" is a good guess: a build
that prints nothing for a while can look the same.

Another key: `needs` in :keys. The words and the order are state_of()
and most_urgent() in src/needs.c. A popup of your own: src/popup.h says
what it takes.

## Move a window: Alt+Shift+h / j / k / l

The focused window moves and the others make room:

    Alt+H / Alt+L  into the column to the left / right (at the same
                   height), or into a new column at the edge
    Alt+J / Alt+K  swap with the window below / above

Example, starting from 4 windows side by side and stacked: put the
cursor in the window you want big and press Alt+H until it is alone
on the left; the rest stack up on the right.

If an Alt key does nothing, your terminal program keeps it for itself
(GNOME Terminal uses Alt+1..9 for its tabs): turn that off there, or choose other
keys in :keys (window_left, window_last, zoom, workspace_1 ...).

## Resize (NORMAL)

    >  <           wider / narrower (the column)
    +  -           taller / shorter (within its column)
    g=             make every window the same size again

Counts work: 5> is five steps. Sizes stay proportional when the
terminal is resized. If you are typing into a terminal, press Alt+e
first (that puts it in NORMAL).

## Close and quit

    :q             close the window (the others grow to fill the space);
                   the last window closes the workspace, and the last
                   workspace quits soap
    :q!            the same, throwing away unsaved changes
    :wq            save, then close
    :qa            quit soap (refuses if anything is unsaved, or a
                   program still runs in a terminal)
    :qa!           quit soap, throwing away all unsaved changes and
                   stopping those programs

## Workspaces

    :ws                    which workspace this is, and the options
    :ws rename NAME        name it (shown in the top bar); :ws rn NAME
    :ws rn                 clear the name (the bar shows the file again)
    :ws new [NAME]         a new workspace (:tabnew does the same)
    Tab / S-Tab            the next / previous workspace (gt / gT too)
    :ws 2                  go to workspace 2 (Alt+2 does too)
    :ws close              close it and everything in it (refuses if
                           a file has unsaved changes or a program still
                           runs in a terminal; :ws! close stops programs)
    :tabterm [DIR]         a new workspace with a terminal (in DIR)

:workspace is the long name of :ws.

## Each workspace works in a folder

The sidebar shows the workspace's folder, and Ctrl+f, :grep, git's
marks, :make and new terminals work in it. At first that is where you
started soap. To work somewhere else in this workspace:

    :cd DIR         work in DIR
    :cd             work where the terminal you are in is (its shell's
                    folder; on a file: that file's folder)
    :cd -           back to where soap started
    :tabterm DIR    a new workspace working in DIR, with a terminal
    sidebar C / -   work in the selected folder / one folder up

A new workspace starts in the folder of the one you made it from. Tab
between workspaces and the sidebar follows. :ws says where you are.

To cycle windows in reading order instead, bind window_next /
window_prev in :keys (they have no key by default; :wiki keybindings).

## Sidebar

    Ctrl+b         show / hide it
    j k            move (arrows too)
    Enter          open the file, or fold / unfold the folder
    .              show / hide dotfiles
    a              new file next to the selection (inside an open
                   folder); end the name with / for a folder
    r              rename or move the selection
    d              delete the selection (a file or an empty folder)
    R              reread the folders from disk
    c s v          git: list the changes, stage / unstage, show the
                   diff (:wiki git, also for the letters M S ? U)
    C  -           this workspace works in the selected folder / one
                   folder up (see above)
    Esc or Ctrl+l  back to the windows

a, r and d fill in the : prompt (":create src/", ":rename old old",
":delete path") so you can read and edit the command before Enter;
Esc cancels. The same commands work from anywhere:

    :create path/name.c   a new empty file (missing folders are made);
                          it never overwrites one that exists
    :create path/dir/     a new folder
    :rename old new       rename or move; open windows follow the file
    :delete path          a file, or an empty folder. A whole folder
                          tree is never deleted from soap: empty it
                          first, or use a terminal

Paths are relative to the workspace's folder; Tab completes them.
