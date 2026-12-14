# Keybindings — change keys (jj for Esc), key names, add new keys in C

Two levels: change which key runs an action (no compiling), or add a new
action (a few lines of C). `:wiki keys` lists every action and its keys.

## Change a key

1. `:keys` opens ~/.config/soap/keys.conf (it is created, or updated with
   any new sections, when you run :keys).
2. Find the action, change the keys after `=`.
3. `:w`. The keys apply at once; a mistake is reported with its line
   number and the previous keys stay in force.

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

## Give an action several keys, or none

    down             = j Down C-n     # any of these
    toggle_sidebar   =                # unbound

Actions you leave out of the file keep their default keys, so the file
only needs the lines you changed.

## Free a key for the shell

In a terminal window, keys bound in [term] are caught by soap; all others go
to the program. To let the shell have Ctrl+l (clear) again:

    [term]
    focus_right      =

You can still leave with Ctrl+\ or Ctrl+h.

## Leave a terminal with jj

    [term]
    term_leave       = C-\ jj

The first j goes to the shell straight away; when the second j arrives,
soap erases the first one with Backspace and switches to NORMAL. A j
followed by anything else is typed as normal. Backspace erases at a shell
prompt; in a full-screen program (less, top) the j may already have done
something there, so use Ctrl+\ in those.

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

## Errors you may see

    X (a) blocks XY (b)   a key is also the start of a longer one in the
                          same mode, so the longer one could never run;
                          change one of them
    bound to both         the same keys on two actions in one mode
    already set on line   the action appears twice; keep one line
    lockout protection    some actions must keep a key (escape in
                          [insert], command in [normal], term_leave in
                          [term]) so you cannot lock yourself in

## Add a new action (C)

Example: J joins the next line onto this one.

1. Declare it in src/actions.h:

       void act_join(TrimEditor *ed);

2. Write it in src/actions_edit.c (actions_motion.c for moves,
   actions_ui.c for windows, actions_tools.c for tools):

       void act_join(TrimEditor *ed)
       {
           Buffer *b = editor_edit_buf(ed);   /* NULL if read-only */
           if (!b || b->cur.row + 1 >= b->nlines || buffer_snapshot(b) < 0)
               return;                        /* snapshot = one undo step */
           b->cur.col = buffer_line(b, b->cur.row)->len;
           buffer_delete_char(b, 1);          /* deleting at end of line joins */
       }

3. Add one row to the `actions[]` table in src/keymap.c:

       /* name     function   modes  default keys  help */
       { "join",   act_join,  N,     "J",          "Join lines" },

   Modes, combine with |: N normal, I insert, V visual (both kinds),
   T sidebar, TM terminal. Keys use the names above, several split by
   spaces: "J C-j".

4. `make`. J now works, `join` appears in `:wiki keys`, in new keys.conf
   files, and can be remapped like any other action.

Counts: `act_count(ed)` is the number typed before the key (1 if none).
To make a count simply repeat your action, add it to `repeats()` in
keymap.c. Messages: `editor_msg(ed, "...")`, errors: `editor_error()`.

Then add a test (`:wiki hacking`) and a line in the right wiki page
(`:wiki wiki`).
