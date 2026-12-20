# Commands — every : command, and how to add your own

Type : in NORMAL, then the command, then Enter.

## Tab completes

    :wi<Tab>            the command name (:wiki )
    :e src/ma<Tab>      a file name; works for :e :vs :hs :tabnew :run
                        :create :rename :delete :cd :tabterm
    :vibe ../a<Tab>     a folder
    :wiki ke<Tab>       a wiki page name

One match is filled in. With several, the status bar lists them and the
part they share is filled in; Tab again steps through them (S-Tab goes
back), and Enter runs what is shown. Folders end in / so another Tab
looks inside. Dotfiles show up once you type the dot.

## Paths are relative to the window

A path means "from the folder of the window I am in":

    a file        the folder the file is in
    a terminal    the folder its shell is in now (after cd)
    otherwise     (sidebar, empty window, output) the workspace's
                  folder: where soap started, or :cd (:wiki windows)

So with ../other/a.c open, `:e b.c` opens ../other/b.c. If it is not
there, soap looks in the workspace's folder, so `:e src/main.c`
still works from everywhere. A new file goes beside the current one,
unless only the other place has the folder you typed. / and ~/ start a
full path. This holds for :e :vs :hs :tabnew :create :rename :delete and
for Tab. :run and new terminals start in the window's folder too.
:make, :grep and Ctrl+f work on the workspace's whole folder.

## Line numbers

`:42` goes to line 42, `:$` to the last one; Ctrl+o comes back.

## Up and Down: earlier commands

Up brings back the previous command (Down the next one); what you typed
first filters them, so ":e" then Up only shows earlier :e commands.
The / prompt has its own history.

## '<,'> — the selection

: in VISUAL keeps the selection: :s works on it, :ai sends it along. You
may type '<,'> before the command as in Vim (`:'<,'>s/a/b/`); it means
the same, and is an error when nothing is selected.

## :grep — search the whole project

    :grep needle             in every file under the sidebar's folder
    :grep needle -- *.c      only in these files
    :grep needle -- src/ *.h in this folder, or with this ending

It looks for plain text, not a regex; quotes are not needed, and two
words are searched as they are. Small letters match any case, a capital
makes it exact, like /. `*.c` means names in any folder, `src/` all in
it. If the text itself has " -- " in it, end with " --".

What comes up, and how to go through it with n p Enter: :wiki find.

## :wa — save everything

:wa writes every changed file in every window and workspace; :wqa does
that and quits. Like :w, it skips a file that another program changed on
disk and says so; :wa! overwrites it (:wiki git).

{{commands}}

## Add a : command

A new command is one C function and one table row. The step-by-step
recipe, with a complete example (:upper), is in :wiki hacking,
"Recipe: a new : command".
