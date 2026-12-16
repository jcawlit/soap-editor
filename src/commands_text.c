/* commands_text.c — ':' commands on the text itself: :s and :42. */
#include "commands.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "editor.h"
#include "jumps.h"
#include "motion.h"
#include "search.h"

/* :s — on the line, the selection or (with %) the whole file. */
int cmd_substitute(SoapEditor *ed, const CmdArgs *a)
{
    Buffer *b = editor_edit_buf(ed);
    SubSpec spec;
    if (!b) {
        if (!editor_buf(ed))
            editor_error(ed, "No file open");
        return -1;
    }
    if (search_parse_sub(a->args, &spec) < 0) {
        editor_error(ed, "Usage: :s/old/new/g  or  :%%s/old/new/g");
        return -1;
    }
    Pos from = { b->cur.row, 0 }, to = { b->cur.row, SIZE_MAX };
    if (a->whole_file) {
        from.row = 0;
        to.row = b->nlines - 1;
    } else if (ed->prompt_sel.on) { /* typed over a selection: only in it */
        if (editor_visual_range(ed, &from, &to) == 1)
            to.col = SIZE_MAX;
        b->cur = from;
    }
    long n = search_replace_range(b, from, to, &spec);
    if (n < 0) {
        editor_error(ed, "Out of memory");
        return -1;
    }
    if (n == 0) {
        editor_error(ed, "Pattern not found: %s", spec.pattern);
        return -1;
    }
    editor_msg(ed, "%ld replacement%s", n, n == 1 ? "" : "s");
    return 0;
}

int commands_skip_range(SoapEditor *ed, const char **line)
{
    static const char range[] = "'<,'>";
    if (strncmp(*line, range, sizeof range - 1) != 0)
        return 0;
    if (!ed->prompt_sel.on) {
        editor_error(ed, "%s needs a selection: press : in VISUAL mode", range);
        return -1;
    }
    *line += sizeof range - 1;
    return 0;
}

/* ":42" goes to line 42, ":$" to the last one. 0 if `line` is neither. */
int commands_goto_line(SoapEditor *ed, const char *line)
{
    size_t digits = strspn(line, "0123456789"), n = strlen(line);
    while (n && line[n - 1] == ' ')
        n--;
    int last = n == 1 && *line == '$';
    if (!last && (!digits || digits != n))
        return 0;
    Buffer *b = editor_buf(ed);
    if (!b) {
        editor_error(ed, "No file open");
        return 1;
    }
    size_t want = last ? b->nlines : strtoul(line, NULL, 10);
    jumps_record(ed);
    b->cur = (Pos){ want > b->nlines ? b->nlines - 1 : want ? want - 1 : 0, 0 };
    motion_first_nonblank(b);
    editor_set_mode(ed, MODE_NORMAL);
    return 1;
}
