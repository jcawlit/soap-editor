/* ai_edit.c — edit_file, write_file and delete_file: changes where the AI
 * works. See ai_tools.h and ai_worktree.h. */
#include <string.h>

#include "ai_brief.h"
#include "ai_diff.h"
#include "ai_replace.h"
#include "ai_tools.h"

#define DIFF_MAX (6u << 10) /* bytes of the diff in a result */

/* Files that decide what the AI may do: it must not edit them. */
static int is_protected(const char *rel)
{
    static const char *const names[] = { ".aiignore", ".gitignore", ".soap-ai.conf" };
    const char *slash = strrchr(rel, '/'), *name = slash ? slash + 1 : rel;
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        if (strcmp(name, names[i]) == 0)
            return 1;
    return 0;
}

/* Would the review show this name as it is? It finds the file by it. */
static int shown_as_is(const char *rel)
{
    AiStrBuf clean = { 0 }; /* freed below */
    ai_strbuf_add_clean(&clean, rel, strlen(rel));
    int same = strcmp(ai_strbuf_str(&clean), rel) == 0;
    ai_strbuf_free(&clean);
    return same;
}

/* May the AI change this file now? */
static void outside_scope(const AiBrief *b, AiStrBuf *why)
{
    ai_strbuf_puts(why, "it is outside the mission's write scope (write = ");
    ai_brief_list(&b->write, why);
    ai_strbuf_puts(why, "). Stay inside it; if the task needs this file, say why, and the user "
                        "can widen the scope in the Brief");
}

static int may_change(const AiToolEnv *env, const AiPath *p, AiStrBuf *why)
{
    AiStrBuf live = { 0 }; /* freed below */
    if (!env->work || env->work->kind == AI_WT_NONE)
        ai_strbuf_puts(why, "there is no place to work in");
    else if (is_protected(p->rel))
        ai_strbuf_puts(why, "only the user can edit this file");
    else if (env->brief && !ai_brief_may_write(env->brief, p->rel))
        outside_scope(env->brief, why);
    else if (!shown_as_is(p->rel))
        ai_strbuf_puts(why, "this file's name has characters that cannot be shown");
    else if (p->is_dir)
        ai_strbuf_puts(why, "it is a folder");
    else if (ai_tool_memory(env, p->full, &live)) /* only without a worktree */
        ai_strbuf_puts(why, "the user has unsaved edits in this file: ask them to save it (:w)");
    ai_strbuf_free(&live);
    return why->len ? -1 : 0;
}

/* Write the file where the AI works; before[0] is its text until now, if any. */
static int put(const AiToolEnv *env, const AiFs *fs, const AiPath *p, const AiStrBuf *before,
               const AiStrBuf *text, AiStrBuf *why)
{
    int snapshot = env->work->kind == AI_WT_SNAPSHOT;
    if (text && text->len > AI_FS_FILE_MAX) {
        ai_strbuf_puts(why, "the file would become too large");
        return -1;
    }
    if (snapshot && ai_snapshot_before(env->work, p->rel, before) < 0) {
        ai_strbuf_puts(why, "out of memory");
        return -1;
    }
    int rc = text ? ai_fs_write(fs, p, ai_strbuf_str(text), text->len, why)
                  : ai_fs_remove(p, why);
    if (rc == 0 && snapshot)
        ai_snapshot_after(env->work, p->rel, text);
    return rc;
}

/* "Edited src/a.c (+2 -1)" and a diff; "+2 -1" for the Transcript. */
static void report(const char *did, const AiPath *p, const AiStrBuf *from, const AiStrBuf *to,
                   AiToolResult *r)
{
    AiStrBuf diff = { 0 }; /* freed below */
    size_t added = 0, gone = 0;
    if (ai_diff_numbered(from, to, &diff) < 0) /* it is done all the same */
        ai_strbuf_clear(&diff);
    for (size_t i = 0; i < diff.len;) {
        const char *nl = memchr(diff.s + i, '\n', diff.len - i);
        added += diff.s[i] == '+';
        gone += diff.s[i] == '-';
        i = nl ? (size_t)(nl - diff.s) + 1 : diff.len;
    }
    ai_strbuf_printf(&r->text, "%s %s (+%zu -%zu)\n", did, p->rel, added, gone);
    ai_truncate(ai_strbuf_str(&diff), diff.len, DIFF_MAX, &r->text);
    ai_strbuf_printf(&r->brief, "+%zu -%zu", added, gone);
    ai_strbuf_free(&diff);
    r->edited = 1;
}

/* All edits on `text`, or why one does not fit. */
static int edit_all(AiEditFn next, void *ctx, AiStrBuf *text, AiStrBuf *why)
{
    int more = 1;
    for (size_t i = 0; more == 1; i++) {
        AiStrBuf old = { 0 }, fresh = { 0 }, bad = { 0 }; /* all freed below */
        more = next(ctx, i, &old, &fresh, &bad);
        if (more == 1 && (old.oom || fresh.oom || !ai_replace(text, &old, &fresh, &bad)))
            more = -1;
        if (more < 0 && i)
            ai_strbuf_printf(why, "edit %zu: ", i + 1);
        if (more < 0)
            ai_strbuf_printf(why, "%s%s", bad.len ? bad.s : "out of memory",
                             i ? ". No edit was made" : "");
        ai_strbuf_free(&old);
        ai_strbuf_free(&fresh);
        ai_strbuf_free(&bad);
    }
    return more;
}

int ai_edit_file(const AiToolEnv *env, const AiFs *fs, const AiPath *p, AiEditFn next, void *ctx,
                 AiToolResult *r, AiStrBuf *why)
{
    AiStrBuf before = { 0 }, text = { 0 }; /* both freed below */
    int rc = may_change(env, p, why);
    if (rc == 0 && !p->exists) {
        ai_strbuf_puts(why, "there is no such file (write_file makes a new one)");
        rc = -1;
    }
    if (rc == 0)
        rc = ai_fs_read(p, &before, why);
    ai_strbuf_add(&text, ai_strbuf_str(&before), before.len);
    if (rc == 0)
        rc = text.oom ? -1 : edit_all(next, ctx, &text, why);
    if (rc == 0)
        rc = put(env, fs, p, &before, &text, why);
    if (rc == 0)
        report("Edited", p, &before, &text, r);
    ai_strbuf_free(&before);
    ai_strbuf_free(&text);
    return rc;
}

int ai_write_file(const AiToolEnv *env, const AiFs *fs, const AiPath *p, const AiStrBuf *text,
                  AiToolResult *r, AiStrBuf *why)
{
    AiStrBuf before = { 0 }; /* freed below */
    int rc = may_change(env, p, why);
    if (rc == 0 && p->exists) /* what is no text cannot be shown in the review */
        rc = ai_fs_read(p, &before, why);
    if (rc == 0)
        rc = put(env, fs, p, p->exists ? &before : NULL, text, why);
    if (rc == 0 && p->exists) {
        report("Wrote", p, &before, text, r);
    } else if (rc == 0) {
        size_t lines = 0;
        for (size_t i = 0; i < text->len; i++)
            lines += text->s[i] == '\n' || i + 1 == text->len;
        ai_strbuf_printf(&r->text, "Wrote the new file %s (%zu lines)", p->rel, lines);
        ai_strbuf_printf(&r->brief, "new, +%zu", lines);
        r->edited = 1;
    }
    ai_strbuf_free(&before);
    return rc;
}

int ai_delete_file(const AiToolEnv *env, const AiPath *p, AiToolResult *r, AiStrBuf *why)
{
    AiStrBuf before = { 0 }; /* freed below */
    int rc = may_change(env, p, why);
    if (rc == 0 && !p->exists) {
        ai_strbuf_puts(why, "there is no such file");
        rc = -1;
    }
    if (rc == 0 && env->work->kind == AI_WT_SNAPSHOT)
        rc = ai_fs_read(p, &before, why); /* or it could not be brought back */
    if (rc == 0)
        rc = put(env, NULL, p, &before, NULL, why);
    if (rc == 0) {
        ai_strbuf_printf(&r->text, "Deleted %s", p->rel);
        ai_strbuf_puts(&r->brief, "deleted");
        r->edited = 1;
    }
    ai_strbuf_free(&before);
    return rc;
}
