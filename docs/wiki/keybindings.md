# Keybindings — change keys (jj for Esc), key names, add new keys in C

Two levels: change which key runs an action (no compiling), or add a new
action (a few lines of C). `:wiki keys` lists every action and its keys.

## Change a key

1. `:keys` opens ~/.config/soap/keys.conf (it is created, or updated with
   any new sections, when you run :keys).
2. Find the action, change the keys after `=`.
3. `:w`. The keys apply at once; a mistake is reported with its line
   number and the previous keys stay in force.

When soap starts there are no previous keys: it skips a line it cannot
use, says which, and applies all the others.

One line per action, in the section for its mode:

    [normal]
    delete_line      = dd             # comments after # are ignored
    focus_left       = C-h

Sections: [normal] [insert] [visual] [tree] (sidebar) [term] (terminal).
`:keys reset` rewrites the file with the defaults.

## jj (or jk) to leave INSERT

    [insert]
    escape           = Esc jj

The first j is typed as normal; if the next key is j too, it is taken back
and you are in NORMAL. The file is not marked changed by it, and "j" then
anything else types normally. Same trick for any INSERT sequence.

## Your keys win over new ones

When a soap update adds an action whose default key you already use for
something else, your binding stays and the new action has no key in that
mode. `:wiki keys` shows it without one; give it any key you like.

## Give an action several keys, or none

    down             = j Down C-n     # any of these
    toggle_sidebar   =                # unbound

Actions you leave out of the file keep their default keys, so the file
only needs the lines you changed.

## Free a key for the shell

In a terminal window, keys bound in [term] are caught by soap; all others go
to the program. Alt+h/j/k/l move between windows as well, so you can
give all four Ctrl keys back (Ctrl+l clears, Ctrl+k deletes to the end of
the line, and many agents use Ctrl+j for a new line):

    [term]
    focus_left       =
    focus_down       =
    focus_up         =
    focus_right      =

## Leave a terminal with jj (not recommended)

    [term]
    term_leave       = C-\ jj

The first j goes to the shell straight away; when the second j arrives,
soap erases the first one with Backspace and switches to NORMAL. This
breaks programs that use j themselves: in man, less or top, jj scrolls
and then leaves. The default, Ctrl+\ alone, never gets in the way.

## Key names

    a  $  /  G         one character (case matters: G is Shift+g)
    dd  gg  gT         sequences of up to 3 keys
    C-a .. C-z         Ctrl + letter (C-i is Tab, C-m is Enter, C-h is BS
                       in some terminals)
    C-\  C-]  C-^  C-_ Ctrl + punctuation
    M-h  M-<  M-1      Alt + a key (any printable key)
    Tab S-Tab Enter Esc Space BS Del
    Up Down Left Right Home End PgUp PgDn

Sequences in [insert] and [term] (jj) send their first keys through as
typed and take them back if the sequence completes.

Ctrl+Shift+letter cannot be bound: most terminals send the same bytes as
Ctrl+letter. Alt (M-) combinations are the reliable extra modifier.
An Alt key that is not bound in a mode acts like Esc and then the key.

A keys.conf with `move_left = M-h` (Alt+h moved windows until 2026-12-19)
keeps that meaning in NORMAL and terminals. Change its four move_ lines to
M-H M-J M-K M-L, or remove them, to go between windows with Alt+h/j/k/l.

## Operators (d c y)

op_delete, op_change and op_yank are operators: after their key, soap
waits for a motion or a text object (:wiki start, "Operators"). Pressing
the operator key twice means whole lines, so `d` also gives you dd.
That is why `op_delete = d` may sit beside `delete_line = dd` in an
older keys.conf without a "blocks" error. Text objects (iw, i( ...)
and the character after r f t F T are not keys.conf bindings: they are
fixed.

## Errors you may see

    X (a) blocks XY (b)   a key is also the start of a longer one in the
                          same mode, so the longer one could never run;
                          change one of them (operators are the
                          exception, see above)
    bound to both         the same keys on two actions in one mode
    already set on line   the action appears twice; keep one line
    lockout protection    some actions must keep a key (escape in
                          [insert], command in [normal], term_leave in
                          [term]) so you cannot lock yourself in

## Add a new action (C)

A key that does something new needs a few lines of C: a function, and
one row in the action table. The step-by-step recipe, with a complete
example (~ toggles case), is in :wiki hacking, "Recipe: a new key".
