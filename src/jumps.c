/* jumps.c — the jump list. See jumps.h. */
#include "jumps.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "editor.h"

static void drop_from(SoapEditor *ed, size_t i)
{
    for (size_t k = i; k < ed->njumps; k++)
        free(ed->jumps[k].path);
    ed->njumps = i;
}

void jumps_free(SoapEditor *ed)
{
    drop_from(ed, 0);
    ed->jump_idx = 0;
}

static int same(const Jump *j, const Buffer *b)
{
    return strcmp(j->path, b->path) == 0 && j->pos.row == b->cur.row;
}

/* Like a browser: a new jump made after going back forgets the way forward. */
void jumps_record(SoapEditor *ed)
{
    const Buffer *b = editor_buf(ed);
    if (!b || b->kind != BUF_FILE || !b->path)
        return;
    if (ed->jump_idx < ed->njumps)
        drop_from(ed, ed->jump_idx);
    if (ed->njumps && same(&ed->jumps[ed->njumps - 1], b)) {
        ed->jumps[ed->njumps - 1].pos = b->cur;
        ed->jump_idx = ed->njumps;
        return;
    }
    char *path = strdup(b->path);
    if (!path)
        return;
    if (ed->njumps == SOAP_JUMPS_MAX) { /* full: forget the oldest */
        free(ed->jumps[0].path);
        memmove(ed->jumps, ed->jumps + 1, (SOAP_JUMPS_MAX - 1) * sizeof ed->jumps[0]);
        ed->njumps--;
    }
    ed->jumps[ed->njumps++] = (Jump){ path, b->cur };
    ed->jump_idx = ed->njumps;
}

int jumps_go_to(SoapEditor *ed, const char *base, const char *path, size_t line, size_t col)
{
    char full[4200];
    jumps_record(ed); /* Ctrl+o comes back here */
    if (path[0] != '/' && base)
        snprintf(full, sizeof full, "%s/%s", base, path);
    else
        snprintf(full, sizeof full, "%s", path);
    if (editor_open(ed, full, 0) < 0)
        return -1;
    Buffer *b = editor_buf(ed);
    b->cur = (Pos){ line ? line - 1 : 0, col ? col - 1 : 0 };
    buffer_clamp(b, 0);
    editor_set_mode(ed, MODE_NORMAL);
    return 0;
}

/* Show jumps[i]: its file in this window, the cursor where it was. */
static int go(SoapEditor *ed, size_t i)
{
    Jump *j = &ed->jumps[i];
    const Buffer *cur = editor_buf(ed);
    if ((!cur || !cur->path || strcmp(cur->path, j->path) != 0) &&
        editor_open(ed, j->path, 0) < 0)
        return -1;
    Buffer *b = editor_buf(ed);
    if (!b)
        return -1;
    b->cur = j->pos;
    buffer_clamp(b, 0);
    editor_set_mode(ed, MODE_NORMAL);
    ed->jump_idx = i;
    return 0;
}

void act_jump_back(SoapEditor *ed)
{
    if (ed->jump_idx == ed->njumps) { /* leaving the present: remember it */
        jumps_record(ed);
        if (ed->njumps)
            ed->jump_idx = ed->njumps - 1;
    }
    const Buffer *b = editor_buf(ed);
    size_t i = ed->jump_idx;
    if (i < ed->njumps && b && b->path && same(&ed->jumps[i], b) && i > 0)
        i--; /* already here: the one before */
    else if (i < ed->njumps && b && b->path && same(&ed->jumps[i], b)) {
        editor_msg(ed, "At the oldest jump");
        return;
    }
    if (i < ed->njumps)
        go(ed, i);
}

void act_jump_forward(SoapEditor *ed)
{
    if (ed->jump_idx + 1 >= ed->njumps) {
        editor_msg(ed, "At the newest jump");
        return;
    }
    go(ed, ed->jump_idx + 1);
}
