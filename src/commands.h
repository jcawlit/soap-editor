/* commands.h — the table-driven ':' command registry.
 *
 * Adding a command = write one `static int cmd_foo(TrimEditor *, const CmdArgs *)`
 * in commands.c and add one row to the `commands` table. See docs/HACKING.md.
 */
#ifndef TRIM_COMMANDS_H
#define TRIM_COMMANDS_H

#include "trim.h"

typedef struct {
    const char *args;  /* text after the name, leading spaces trimmed */
    int bang;          /* name was followed by '!', e.g. :q! */
    int whole_file;    /* prefixed with '%', e.g. :%s */
} CmdArgs;

typedef int (*CmdFn)(TrimEditor *ed, const CmdArgs *a);

typedef struct {
    const char *name;
    CmdFn fn;
    const char *help;
    int allows_range;  /* accepts the '%' prefix */
} Command;

/* commands_tools.c */
int cmd_funcs(TrimEditor *ed, const CmdArgs *a);
int cmd_make(TrimEditor *ed, const CmdArgs *a);
int cmd_run(TrimEditor *ed, const CmdArgs *a);
int cmd_term(TrimEditor *ed, const CmdArgs *a);
int cmd_tabterm(TrimEditor *ed, const CmdArgs *a);

const Command *commands_table(size_t *count);
const Command *commands_find(const char *name);
int commands_execute(TrimEditor *ed, const char *line);  /* 0 ok, -1 error */

#endif
