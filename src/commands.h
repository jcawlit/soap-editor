/* commands.h — the table-driven ':' command registry.
 *
 * Adding a command = write one `static int cmd_foo(SoapEditor *, const CmdArgs *)`
 * in commands.c and add one row to the `commands` table. See docs/HACKING.md.
 */
#ifndef SOAP_COMMANDS_H
#define SOAP_COMMANDS_H

#include "soap.h"

typedef struct {
    const char *args;  /* text after the name, leading spaces trimmed */
    int bang;          /* name was followed by '!', e.g. :q! */
    int whole_file;    /* prefixed with '%', e.g. :%s */
} CmdArgs;

typedef int (*CmdFn)(SoapEditor *ed, const CmdArgs *a);

typedef struct {
    const char *name;
    CmdFn fn;
    const char *help;
    int allows_range;  /* accepts the '%' prefix */
} Command;

/* commands_tools.c */
int cmd_funcs(SoapEditor *ed, const CmdArgs *a);
int cmd_make(SoapEditor *ed, const CmdArgs *a);
int cmd_run(SoapEditor *ed, const CmdArgs *a);
int cmd_term(SoapEditor *ed, const CmdArgs *a);
int cmd_tabterm(SoapEditor *ed, const CmdArgs *a);
int cmd_wiki(SoapEditor *ed, const CmdArgs *a);
/* commands_files.c, editor_grep.c */
int cmd_create(SoapEditor *ed, const CmdArgs *a);
int cmd_rename(SoapEditor *ed, const CmdArgs *a);
int cmd_delete(SoapEditor *ed, const CmdArgs *a);
int cmd_find(SoapEditor *ed, const CmdArgs *a);
int cmd_grep(SoapEditor *ed, const CmdArgs *a);
int cmd_substitute(SoapEditor *ed, const CmdArgs *a);   /* commands_text.c */
int commands_goto_line(SoapEditor *ed, const char *line); /* ":42", ":$"; 0 = neither */
/* If *line starts with '<,'> (the selection), skip it. -1 + message if
 * nothing is selected. Commands use the selection with or without it. */
int commands_skip_range(SoapEditor *ed, const char **line);   /* commands_text.c */
int cmd_ai(SoapEditor *ed, const CmdArgs *a);           /* ai_cmd.c */
const char *cmd_ai_name(size_t i);                      /* the i-th :ai subcommand, or NULL */
/* commands_ws.c */
int cmd_tips(SoapEditor *ed, const CmdArgs *a); /* tips.c */
int cmd_needs(SoapEditor *ed, const CmdArgs *a); /* needs.c */
int cmd_vibe(SoapEditor *ed, const CmdArgs *a); /* vibe.c */
int cmd_workspace(SoapEditor *ed, const CmdArgs *a);
int cmd_cd(SoapEditor *ed, const CmdArgs *a);
int wiki_show(SoapEditor *ed, const char *topic, size_t row, int push); /* "" = index */
int wiki_go_back(SoapEditor *ed);  /* 1 if it went back, 0 if there was nothing */

const Command *commands_table(size_t *count);
const Command *commands_find(const char *name);
int commands_execute(SoapEditor *ed, const char *line);  /* 0 ok, -1 error */

#endif
