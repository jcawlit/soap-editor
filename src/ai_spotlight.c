/* ai_spotlight.c — the Live Code Spotlight: the file the AI is working on,
 * as it has it. read_file, file_outline, edit_file and write_file bring it
 * there, at the line in question, with the model's reason in the title.
 * In a git worktree the gutter marks what differs from the user's own file:
 * what landing it would change. Once the user moves its cursor, it stops
 * following; f, or :ai follow, takes it up again. See ai_ui.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "ai.h"
#include "ai_json.h"
#include "ai_ui.h"
#include "editor.h"
#include "syntax.h"

#define SPOT_BYTES (4u << 20) /* a larger file is not shown */
#define CENTER 8              /* lines above the one in question, if there are */

/* The whole file, or NULL: not there, too large, or no memory. Owned. */
static char *slurp(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    char *s = f ? malloc(SPOT_BYTES + 1) : NULL;
    *len = s ? fread(s, 1, SPOT_BYTES + 1, f) : 0;
    if (f)
        fclose(f);
    if (s && (*len > SPOT_BYTES || memchr(s, '\0', *len))) { /* too large, or not text */
        free(s);
        s = NULL;
    }
    return s;
}

/* Where the AI's tools work, and where the user's own files are. */
static const char *work_root(const AiSession *ai)
{
    return ai->work.kind == AI_WT_GIT ? ai->work.root : ai->root;
}

static void full_path(const char *root, const AiStrBuf *rel, AiStrBuf *out)
{
    ai_strbuf_printf(out, "%s/%s", strcmp(root, "/") ? root : "", ai_strbuf_str(rel));
}

/* The line where `fresh` starts in the text, or 1. */
static size_t line_of(const char *text, size_t len, const AiStrBuf *fresh)
{
    if (!text || !fresh->len || fresh->len > len)
        return 1;
    for (size_t i = 0; i + fresh->len <= len; i++)
        if (!memcmp(text + i, fresh->s, fresh->len)) {
            size_t line = 1;
            for (size_t k = 0; k < i; k++)
                line += text[k] == '\n';
            return line;
        }
    return 1;
}

/* ---- showing it -------------------------------------------------------------------------------- */

/* The user's file, for the marks: only beside a worktree. */
static void set_base(SoapEditor *ed, Buffer *b, const AiStrBuf *path)
{
    AiSession *ai = ed->ai;
    AiStrBuf mine = { 0 }; /* freed below */
    size_t len = 0;
    char *base = NULL;
    if (ai->work.kind == AI_WT_GIT) {
        full_path(ai->root, path, &mine);
        base = mine.oom ? NULL : slurp(mine.s, &len);
    }
    ai_strbuf_free(&mine);
    free(b->base);
    free(b->marks);
    b->marks = NULL;
    b->nmarks = 0;
    b->base = base; /* owned by the buffer */
    b->base_len = len;
    b->base_state = base ? BASE_READY : BASE_NONE;
}

static void center(SoapEditor *ed, const Buffer *b, size_t row)
{
    for (size_t w = 0; w < ed->layout.nws; w++)
        for (size_t p = 0; p < ed->layout.ws[w].npanes; p++) {
            View *v = &ed->layout.ws[w].panes[p].view;
            if (v->buf == b) {
                v->rowoff = row > CENTER ? row - CENTER : 0;
                v->partoff = 0;
            }
        }
}

/* The file at path (below the project) into the Spotlight, at that line. */
static void load(SoapEditor *ed, const AiStrBuf *path, size_t line)
{
    AiSession *ai = ed->ai;
    Buffer *b = ai->spot;
    AiStrBuf full = { 0 }, name = { 0 }; /* freed below */
    size_t len = 0;
    full_path(work_root(ai), path, &full);
    char *text = full.oom ? NULL : slurp(full.s, &len); /* owned here */
    static const char none[] = "(not there now, too large, or not text)";
    ai_ui_set_text(ed, b, text ? text : none, text ? len : sizeof none - 1);
    free(text);
    b->dirty = 0;
    b->syntax = syntax_for_path(ai_strbuf_str(path));
    b->hl_valid = 0;
    ai_strbuf_printf(&name, "*ai:spotlight* %s", ai_strbuf_str(path));
    if (!name.oom)
        buffer_set_path(b, name.s);
    set_base(ed, b, path);
    line = line ? line : 1;
    size_t row = line > b->nlines ? b->nlines - 1 : line - 1;
    ai_ui_move_to(ed, b, (Pos){ row, 0 });
    ai->spot_at = (Pos){ row, 0 };
    center(ed, b, row);
    ai_strbuf_free(&full);
    ai_strbuf_free(&name);
}

static int record(AiSession *ai, const char *path, size_t len, size_t line, const AiStrBuf *why)
{
    ai_strbuf_clear(&ai->spot_path);
    ai_strbuf_add(&ai->spot_path, path, len);
    ai_strbuf_clear(&ai->spot_intent);
    if (why)
        ai_strbuf_add(&ai->spot_intent, ai_strbuf_str(why), why->len);
    ai->spot_line = line ? line : 1;
    return ai->spot_path.oom || ai->spot_intent.oom ? -1 : 0;
}

int ai_spot_show(SoapEditor *ed, const char *path, size_t len, size_t line)
{
    AiStrBuf rel = { 0 }; /* freed below; the AI's own place stays for f */
    ai_strbuf_add(&rel, path, len);
    if (rel.oom) {
        editor_error(ed, "Out of memory");
        return -1;
    }
    ed->ai->spot_paused = 1; /* the user chose it: the AI does not take it away */
    load(ed, &rel, line);
    ai_ui_place(ed, ed->ai->spot);
    ai_strbuf_free(&rel);
    return 0;
}

/* ---- following the AI ------------------------------------------------------------------------ */

int ai_spot_paused(const SoapEditor *ed)
{
    const AiSession *ai = ed->ai;
    const Buffer *b = ai->spot;
    if (ai->spot_paused || !ai->spot_path.len)
        return ai->spot_paused;
    const Pos *at = &ai->spot_at;
    int live = layout_buf(&ed->layout) == b; /* the focused window's cursor is the buffer's */
    if (live && (b->cur.row != at->row || b->cur.col != at->col))
        return 1;
    for (size_t w = 0; w < ed->layout.nws; w++)
        for (size_t p = 0; p < ed->layout.ws[w].npanes; p++) {
            const View *v = &ed->layout.ws[w].panes[p].view;
            if (v->buf == b && (!live || v != layout_view(&ed->layout)) &&
                (v->cur.row != at->row || v->cur.col != at->col))
                return 1;
        }
    return 0;
}

/* Has the user moved in it since? Then it stops here. */
static int paused(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (!ai->spot_paused && ai_spot_paused(ed))
        ai->spot_paused = 1;
    return ai->spot_paused;
}

/* The file and line of a call, from its arguments. 0, or -1: none. */
static int where(const AiSession *ai, const AiBlock *call, AiStrBuf *path, size_t *line)
{
    static const char *const tools[] = { "read_file", "file_outline", "edit_file", "write_file" };
    const char *name = ai_strbuf_str(&call->name);
    int known = 0;
    for (size_t i = 0; i < sizeof tools / sizeof tools[0]; i++)
        known |= !strcmp(name, tools[i]);
    AiJson j = { 0 }; /* freed below */
    int rc = -1;
    if (known && ai_json_parse(&j, ai_strbuf_str(&call->args), call->args.len) == 0 &&
        ai_json_string(&j, ai_json_get(&j, 0, "path"), path) == 0 && path->len && !path->oom) {
        rc = 0;
        *line = !strcmp(name, "read_file") ? (size_t)ai_json_long(&j, ai_json_get(&j, 0, "start_line"), 1)
                                           : 1;
        if (!strcmp(name, "edit_file")) { /* where its first edit went */
            AiStrBuf fresh = { 0 }, full = { 0 }; /* freed below */
            long edits = ai_json_get(&j, 0, "edits"), first = ai_json_at(&j, edits, 0);
            long obj = first >= 0 ? first : 0;
            ai_json_string(&j, ai_json_get(&j, obj, "new_str"), &fresh);
            full_path(work_root(ai), path, &full);
            size_t len = 0;
            char *text = full.oom ? NULL : slurp(full.s, &len);
            *line = line_of(text, len, &fresh);
            free(text);
            ai_strbuf_free(&fresh);
            ai_strbuf_free(&full);
        }
    }
    ai_json_free(&j);
    return rc;
}

void ai_spot_tool(SoapEditor *ed, const AiBlock *call, int failed)
{
    AiSession *ai = ed->ai;
    AiStrBuf path = { 0 }; /* freed below */
    size_t line = 1;
    int stay = paused(ed); /* before the new place is known */
    if (!failed && where(ai, call, &path, &line) == 0) {
        int read = !strcmp(ai_strbuf_str(&call->name), "read_file") ||
                   !strcmp(ai_strbuf_str(&call->name), "file_outline");
        ai_mission_trail(ed, read ? 'R' : 'M', path.s, path.len, read ? line : 0);
    }
    if (!failed && path.len && record(ai, path.s, path.len, line, &call->intent) == 0 && !stay &&
        ai->cur == ai->focus) { /* another agent's place shows when it is in focus */
        load(ed, &ai->spot_path, ai->spot_line);
        ai_ui_place(ed, ai->spot);
    }
    ai_strbuf_free(&path);
}

int ai_spot_follow(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    ai->spot_paused = !paused(ed);
    if (ai->spot_paused) {
        editor_msg(ed, "Follow: PAUSED  ·  f follows the AI again");
        return 0;
    }
    if (ai->spot_path.len) {
        load(ed, &ai->spot_path, ai->spot_line);
        ai_ui_place(ed, ai->spot);
    }
    editor_msg(ed, "Follow: ON  ·  the Spotlight shows what the AI works on");
    return 0;
}

void ai_spot_again(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (paused(ed) || !ai->spot_path.len)
        return;
    load(ed, &ai->spot_path, ai->spot_line);
    ai_ui_place(ed, ai->spot);
}

int ai_spot_key(SoapEditor *ed, void (*fn)(SoapEditor *))
{
    if (fn != act_find)
        return 0; /* the key does what it always does */
    ai_spot_follow(ed);
    return 1;
}
