# Commands — every : command, and how to add your own

Type : in NORMAL, then the command, then Enter.

## Tab completes

    :wi<Tab>            the command name (:wiki )
    :e src/ma<Tab>      a file name; works for :e :vs :hs :tabnew :run
                        :create :rename :delete
    :wiki ke<Tab>       a wiki page name

One match is filled in. With several, the status bar lists them and the
part they share is filled in; Tab again steps through them (S-Tab goes
back), and Enter runs what is shown. Folders end in / so another Tab
looks inside. Dotfiles show up once you type the dot.

## Up and Down: earlier commands

Up brings back the previous command (Down the next one); what you typed
first filters them, so ":e" then Up only shows earlier :e commands.
The / prompt has its own history.

## :grep — search the whole project

    :grep needle

searches every file under the sidebar's top folder for the plain text
"needle" (not a regex; case matters, like /). Results open in the output
window as

    src/main.c:42:7: the line with needle

Enter on a result opens that spot in the other window (the results stay
put), Ctrl+o comes back, q closes the results. Skipped: dot folders
(.git), build/, node_modules/, binary files and files over 4 MiB. At
most 5000 results. Quotes are not needed: `:grep two words` searches for
"two words".

## :wa — save everything

:wa writes every changed file in every window and workspace; :wqa does
that and quits. Like :w, it skips a file that another program changed on
disk and says so; :wa! overwrites it (:wiki git).

{{commands}}

## Add a : command

A new command is one C function and one table row. The step-by-step
recipe, with a complete example (:upper), is in :wiki hacking,
"Recipe: a new : command".
