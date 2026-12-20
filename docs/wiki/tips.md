# Tips — how someone who lives in soap gets things done

In short: :tips shows these one at a time in a popup, from any window.
n and p go through them, Enter keeps one open in a window while you try
it, q closes. :tips WORD goes to one about that.

Add your own: a "## title" and up to 14 lines of at most 70 columns in
docs/wiki/tips.md, then make. Lines indented by 4 are keys.

## Only learn these first

Forget the long key list. With these you can live in soap all day:

    Alt+h j k l     go to another window, even while typing
    i               type in the window you got to, a terminal too
    Alt+u  Alt+i    previous / next workspace
    Alt+e           stop typing in a terminal without leaving it
    Alt+z           this window on the whole screen, and back
    Ctrl+f          open a file by a few letters of its name
    Ctrl+t          a terminal

Add one new key when something annoys you. That is when it sticks.

## Vibe code: how I run it

I keep the agent, its docs and a shell on one screen:

    :vibe           open all three; you are typing to the agent

Tell it to work in small steps and keep PLAN.md up to date. Then:

    Alt+l           read what it wrote
    Alt+j  i        in the shell below: run the thing
    Alt+h  i        back to the agent: "next", or what is wrong

I judge the result, not the code. More: :wiki vibe

## Show the agent an error

Do not retype it. In the shell where it went wrong:

    Alt+e           stop typing; you can move through the output
    V  k k          select the lines (go up from the last one)
    y               yank them
    Alt+h           over to the agent
    p               paste them into its prompt; you type on

Then say what you expected instead, and press Enter.

## Read a long answer from the agent

It scrolled past? Do not reach for the mouse:

    Alt+z           give it the whole screen
    Alt+e           stop typing
    Ctrl+u Ctrl+d   half a screen up / down
    /word  n        search the answer
    Alt+e  Alt+z    type again, all windows back

Agents that take over the whole screen keep their own history: use
their keys to scroll there.

## The agent broke something

Take back only what it did since your last message:

    Alt+r           every change it made, in any mode
    x               take this one out of the file again
    X               take out all of them
    u               changed your mind

Your own edits and commits stay as they are, unless you and the agent
changed the same file. It needs a git repository. See :wiki review

## Two agents without a fight

Never two in the same folder: they overwrite each other. Give the
second one a copy of the project. In a shell:

    git worktree add ../app-two -b two

Then in soap:

    :tabterm ../app-two     a workspace in that folder
    :vibe                   its own agent, docs and shell
    Alt+u  Alt+i            go between them

    Alt+w                   what needs me? A number goes there

A ! in the top bar: that agent is waiting for you.

## Move a bunch of lines

No cutting and pasting:

    V               select the line; j / k for more of them
    J  K            move them down / up
    H  L            less / more indent
    Esc             done

They stay selected, so keep pressing. One u takes it all back.

## Comment out a bunch of lines

    gcc             this line; again: back in
    5gcc            five lines
    V  j j  gc      the selected lines

It knows the comment style from the file's name: // or # or --.

## Change the same word in many places

In one function: select it, then replace inside the selection.

    V  j j j        select the lines
    :s/old/new/g    only there
    :%s/old/new/g   or in the whole file

If you want to look at each one first:

    /old  Enter     find it
    ciw new Esc     change the word
    n  .            next one, same change; n alone skips it

## Do it once, then press the dot

. repeats your last change, wherever you are now. Build the change so
that it works on the next line too:

    A;  Esc         put a ; at the end of this line
    j .  j .        and on the next ones

    dw  . .         delete a word, and two more

## Change what is inside

You do not have to be at the start of it, just somewhere in it:

    ci"             new text between the quotes
    ci(             new arguments
    di{             empty the block
    ciw             another word here
    yi"             copy what is in the quotes

c changes, d deletes, y copies. i is "inside", a takes the edges too.

## Duplicate a line, move a line

    yy p            a copy of the line below it
    dd  j  gp       cut it, go down, put it there

p is always what you yanked, gp what you deleted. So you can yank
something, delete the old text, and p still pastes the right one.

## Find your way in code you did not write

    Ctrl+f          a file by some letters: "edfi" for editor_files
    gr              every use of the word under the cursor
    :grep text      any text in the whole project
    Alt+n  Alt+p    next / previous result, from any window
    Ctrl+o          back to where you were before the jump

I follow a name with gr, look around, and Ctrl+o my way back.

## Jump from an error to the line

    :make           build; the output opens in a window
    Enter           on an error: the file, at that line
    Alt+n           the next error

It works in a terminal as well: Alt+e, go to the line that says
file.c:12: and press Enter.

## One workspace for each thing

One project or one task each, so that nothing is in the way:

    :tabterm ~/proj     a new workspace that works in that folder
    :ws rename api      a name for the top bar
    Alt+u  Alt+i        previous / next
    Alt+o               the window you came from, wherever it is

Start something slow in one and go on in another: the top bar shows
a ✓ when it is done.

## See what changed before you commit

In the file:

    ]c  [c          next / previous changed line

In the sidebar (Ctrl+b shows it, Alt+h goes there):

    c               only the changed files
    v               the diff of the selected one
    s               stage it, or take it back out

Then commit in a terminal. See :wiki git
