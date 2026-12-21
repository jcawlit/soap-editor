# Start — modes, moving, editing, saving, quitting

In short: soap is modal, like Vim. NORMAL moves and runs commands, i
starts typing, Esc comes back, :w saves, :q closes the window.
Alt+h/j/k/l moves between windows and the file sidebar, Ctrl+f finds a
file, Ctrl+t opens a terminal, and :wiki WORDS searches this help.

Keys here are the defaults. `:wiki keys` shows the keys you have now.

## Modes

    NORMAL     move and run commands; every window starts here
    INSERT     type text: i a I A o O enter it, Esc leaves
    REPLACE    R: typing overwrites instead of inserting, Esc leaves
    VISUAL     select: v characters, V whole lines; Esc leaves
    SIDEBAR    the file tree; Ctrl+h goes there, Esc leaves
    TERMINAL   a shell in a window (:wiki terminal)
    PROMPT     after : or /; Enter runs it, Esc cancels
    FIND       the file finder, Ctrl+f (:wiki find)

The status bar shows the mode, plus any count or keys typed so far
(for example "3d" while you are typing 3dw).

## Move (NORMAL and VISUAL)

    h j k l    left, down, up, right (arrow keys too)
    w b e      next word / previous word / end of the word
    W B E      whitespace-delimited WORD motions
    { }        previous / next paragraph
    0 ^ $      start of line / first non-blank / end of line
    gg G       first / last line; 10G, 10gg or :10 goes to line 10
    zz zt zb   scroll cursor line to center / top / bottom of window
    Ctrl+d     half a page down (Ctrl+u up; PgDn / PgUp too)
    %          to the matching ( ) [ ] { } (from the first one on the line)
    f x  t x   to the next x on the line / to just before it
    F x  T x   the same, backwards
    ;  ,       repeat the last f t F T / repeat it the other way
    m a  ' a   set local mark a-z / jump back to mark a-z
    *  #       search forward / backward for word under cursor
    /  ?       search forward / backward; n next, N opposite direction

## Jump back

    Ctrl+o     back to where you were before a jump
    Ctrl+p     forward again (Vim's Ctrl+i is Tab, which soap uses for
               workspaces)

Jumps are gg, G, 10G, :10, / n N, %, ]c [c, gd, and Enter on a :grep or :make line.
Small moves (j, w, f) are not jumps. The list works across files.

## Edit (NORMAL)

    i a        insert before / after the cursor
    I A        insert at the start / end of the line
    o O        open a new line below / above
    x  s  S    delete char, substitute char, substitute whole line
    ~          toggle letter case (NORMAL and VISUAL)
    Ctrl+a/x   increment / decrement number under or after cursor
    >>  <<     indent / dedent line(s) (VISUAL: > / < or L / H)
    q a  @ a   record macro into a-z (q stops), replay @a or @@
    r x        replace the character with x (3rx: three of them;
               r Enter splits the line)
    R          REPLACE mode: what you type overwrites; BS steps back
    dd yy      cut a line, copy a line
    cc         change the line (keeps its indent, then INSERT)
    D  C       delete / change to the end of the line
    J          join the line below onto this one (3J: three lines)
    p  P       paste what you yanked, after / before the cursor
               (lines: below / above)
    gp  gP     the same with what you deleted last
    u Ctrl+r   undo, redo (200 steps per file)
    .          repeat the last change (see below)
    ==         reindent the line (:wiki coding)

## Repeat with .

. does your last change again, where the cursor is now:

    ciwnew Esc     then w . w .    the same word change, again and again
    A; Esc         then j . j .    a ; at the end of each line
    dd . .         three lines gone
    x  then 5.     five more (the count replaces the old one)

Anything that changed the text counts, with what you typed in INSERT, a
paste while typing, and VISUAL changes. Moves and undo in between do not
matter. : commands are not repeated (Up in the : prompt recalls them).

## Operators: d c y + a motion or a text object

d (delete), c (change: delete, then INSERT) and y (yank) wait for what
to work on. Any move above works:

    dw  cw  yw     to the next word (cw changes just the word, like ce)
    d$  c0  y^     to the end / start of the line
    de  dfx  dtx   to the end of the word, through x, up to x
    dj  dk  dG     whole lines: this one and the one below / above /
                   to the end of the file
    d%             through the matching bracket
    3dw  d3w       counts go before or after the operator
    dd  cc  yy     the operator twice: whole lines (3dd)

Text objects pick a chunk around the cursor: i is "inside", a includes
the edges.

    diw  ciw  yiw  the word under the cursor (aw: with a space)
    di"  ci'  da`  inside the quotes on the line (a: with the quotes)
    di(  dib  da(  inside the innermost ( ) around the cursor
    di{  diB  ci[  the same for { } and [ ]; a block on its own lines
                   deletes whole lines, keeping the braces

Esc (or a key that is not a motion) cancels a waiting operator.

In INSERT, Enter keeps the indent and Tab inserts 4 spaces.

## Counts

Type a number first to repeat: 10dd 3yy 5x 5j 3w 2u 3== 3J 3rx 2fx.
A lone 0 still means "start of line".

## Visual

    v / V      start selecting characters / lines
    iw i( i"   select a text object (viw, vi(, va")
    y          copy the selection
    d or x     cut the selection
    c or s     change the selection (delete it, then INSERT)
    p or P     paste over the selection (the register keeps the text
               you pasted, so you can paste it over several selections)
    =          reindent the selected lines
    J  K       move the selected lines down / up; the line they pass
               goes to the other side (5J: five lines)
    H  L       shift the selected lines one indent left / right
    :          a command for the selection: :s/old/new/g replaces
               only in it
    Esc        back to NORMAL

J K H L keep the selection, so press them again to go further; one u
then undoes the whole trip. They move whole lines, with v as well.

All the moves work in VISUAL too (e, %, f x ...).

## Yanked and deleted are two things

p pastes your last yank, whatever you deleted since: yy, then dd
somewhere, then p still pastes the yanked line. gp pastes the last
delete, so dd gp moves a line. If you have not yanked anything yet, p
pastes the delete too.

## Copy and paste with other programs

Every yank (y, yy, yw, yiw, visual y) also goes to the system clipboard,
so you can paste it in a browser. Deletes (d, x, c) stay inside soap.

The other way, p pastes what you copied in another program since your
last yank. That needs wl-clipboard (Wayland), xclip or xsel (X11);
terminals do not let soap read the clipboard, so over SSH or in WSL it
does not work. Your terminal's own paste always does
(Ctrl+Shift+V, or right click). soap receives it as one paste: in INSERT
it is typed exactly (no extra indent), in NORMAL it goes in at the
cursor as text (it never runs as commands), in the : prompt the first
line goes in. One u undoes it.

How the copy works: over SSH (`SSH_TTY` or `SSH_CONNECTION`), soap
sends an OSC 52 escape directly to your local terminal; locally it uses
wl-copy (Wayland), xclip or xsel (X11), or clip.exe (WSL), falling back
to OSC 52. Most modern terminals support OSC 52 (Windows Terminal 1.22+,
kitty, iTerm2, WezTerm, foot, Alacritty). In tmux, enable
`set -g set-clipboard on`. On plain X11 without xclip:
`sudo apt install xclip`.

You can also click and drag with the mouse to highlight text inside any
window: the highlight stays strictly inside that window (it never wraps
into neighbouring splits or grabs line numbers or borders), and
releasing yanks the selection to soap's register and the system
clipboard. Clicking a window focuses it and places the cursor; the
scroll wheel scrolls the window under the pointer. Hold Shift while
dragging to use your terminal's own native selection instead.

## Prompt history

In the : and / prompts, Up and Down bring back earlier commands and
searches (each has its own list of the last 100). What you already
typed filters them: ":e" then Up steps only through earlier :e
commands.

## Search and replace

    /text Enter    find forward as you type; n next, N previous, Esc
                   stops the highlighting (:wiki find)
    :grep text     search every file in the project (:wiki find)
    gr             every use of the word under the cursor
    Alt+n Alt+p    next / previous result of :grep, gr or :make
    :s/old/new/g   replace on this line
    v or V, then :s/old/new/g   replace in the selection only
    :%s/old/new/g  replace in the whole file (drop g: first match per line)

## Save and quit

    :w         save (refuses if another program changed the file since;
               :w! overwrites it, :e! loads it: :wiki git)
    :wa        save every changed file (all windows and workspaces)
    :q         close the window; closing the last one quits soap
    :qa        quit soap (:qa! throws away unsaved changes and stops
               programs that still run in terminals)
    :q!        close and throw away changes
    :wq        save and close
    :wqa       save everything and quit

soap never writes swap files; it refuses :q on unsaved changes instead.

## If soap is cut off

When the connection drops, the terminal window is closed or soap is
killed, it saves unsaved text to ~/.local/state/soap/rescue before it
ends; your files are not touched. The next time you open the file, or
soap, it says so:

    :recover       put the text into its file, unsaved: look at it, then
                   :w, or u for what is on disk
    :recover!      throw it away

With several files, :recover again takes the next one. A crash, kill -9
or a power cut gives soap no chance to save anything.

Ctrl+c only reminds you how to quit.

## Next

`:tips` (a popup: how to get things done, one tip at a time),
`:wiki find` (open files by name, search),
`:wiki windows` (windows, moving and resizing them, workspaces),
`:wiki terminal` (run code),
`:wiki vibe` (an agent, its docs and a shell on one screen),
`:wiki review` (what a coding agent changed),
`:wiki git` (branch, changes, staging and diffs in the sidebar),
`:wiki keybindings` (change keys, e.g. jj for Esc),
`:wiki hacking` (change soap itself: build, debug, recipes).
