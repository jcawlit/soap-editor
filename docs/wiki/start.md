# Start — modes, moving, editing, saving, quitting

Keys here are the defaults. `:wiki keys` shows the keys you have now.

## Modes

    NORMAL     move and run commands; every window starts here
    INSERT     type text: i a I A o O enter it, Esc leaves
    VISUAL     select: v characters, V whole lines; Esc leaves
    SIDEBAR    the file tree; Ctrl+h goes there, Esc leaves
    TERMINAL   a shell in a window (:wiki terminal)
    PROMPT     after : or /; Enter runs it, Esc cancels

The status bar shows the mode, plus any count or keys typed so far.

## Move (NORMAL and VISUAL)

    h j k l    left, down, up, right (arrow keys too)
    w b        next / previous word
    0 $        start / end of line (Home / End too)
    gg G       first / last line; 10G or 10gg goes to line 10
    Ctrl+d     half a page down (Ctrl+u up; PgDn / PgUp too)

## Edit (NORMAL)

    i a        insert before / after the cursor
    I A        insert at the start / end of the line
    o O        open a new line below / above
    x          delete a character
    dd yy p    cut a line, copy a line, paste (lines go below)
    u Ctrl+r   undo, redo (200 steps per file)
    ==         reindent the line (:wiki coding)

In INSERT, Enter keeps the indent and Tab inserts 4 spaces.

## Counts

Type a number first to repeat: 10dd 3yy 5x 5j 3w 2u 3==.
A lone 0 still means "start of line".

## Visual

    v / V      start selecting characters / lines
    y          copy the selection
    d or x     cut the selection
    =          reindent the selected lines
    Esc        back to NORMAL

## Search and replace

    /text Enter    find forward (plain text, not regex); n next, N previous
    :s/old/new/g   replace on this line
    :%s/old/new/g  replace in the whole file (drop g: first match per line)

## Save and quit

    :w         save
    :q         close the window; closing the last one quits soap
    :qa        quit soap (:qa! throws away unsaved changes)
    :q!        close and throw away changes
    :wq        save and close

soap never writes swap files; it refuses :q on unsaved changes instead.
Ctrl+c only reminds you how to quit.

## Next

`:wiki windows` (windows, moving and resizing them, workspaces),
`:wiki terminal` (run code),
`:wiki keybindings` (change keys, e.g. jj for Esc),
`:wiki hacking` (change soap itself: build, debug, recipes).
