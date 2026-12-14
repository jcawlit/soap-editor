# Commands — every : command, and how to add your own

Type : in NORMAL, then the command, then Enter.

{{commands}}

## Add a : command

Example: `:upper` upper-cases the current line.

1. In src/commands.c, write the handler above the `commands[]` table:

       static int cmd_upper(SoapEditor *ed, const CmdArgs *a)
       {
           (void)a;
           Buffer *b = editor_edit_buf(ed);    /* NULL + message if read-only */
           if (!b || buffer_snapshot(b) < 0)   /* snapshot first = undoable */
               return -1;
           Line *l = &b->lines[b->cur.row];
           for (size_t i = 0; i < l->len; i++)
               l->s[i] = (char)toupper((unsigned char)l->s[i]);
           b->dirty = 1;
           editor_msg(ed, "Upper-cased line %zu", b->cur.row + 1);
           return 0;
       }

2. Add one row to the `commands[]` table in the same file:

       { "upper", cmd_upper, "Upper-case the current line", 0 },

3. `make`, then try `:upper`. The row's help text shows up in the list
   above and in keys.conf by itself.

What the handler gets in `a`:

    a->args        text after the name, e.g. "foo" for :upper foo
    a->bang        1 for :upper!
    a->whole_file  1 for :%upper (only if the row's last field is 1)

Return 0 for success or -1 after `editor_error(ed, "...")`.
To give the command a key too, add an action (`:wiki keybindings`).
Then document it (`:wiki wiki`) and add a test (`:wiki hacking`).
