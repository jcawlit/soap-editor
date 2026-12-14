# Commands — every : command, and how to add your own

Type : in NORMAL, then the command, then Enter.

## Tab completes

    :wi<Tab>            the command name (:wiki )
    :e src/ma<Tab>      a file name; works for :e :vs :hs :tabnew :run
    :wiki ke<Tab>       a wiki page name

One match is filled in. With several, the status bar lists them and the
part they share is filled in; Tab again steps through them (S-Tab goes
back), and Enter runs what is shown. Folders end in / so another Tab
looks inside. Dotfiles show up once you type the dot.

{{commands}}

## Add a : command

A new command is one C function and one table row. The step-by-step
recipe, with a complete example (:upper), is in :wiki hacking,
"Recipe: a new : command".
