/* ai_snapshot.c — the AI in a project without git: how each file was before.
 * See ai_worktree.h. */
#include <stdlib.h>
#include <string.h>

#include "ai_fs.h"
#include "ai_worktree.h"

static AiChange *find(const AiWorktree *w, const char *path)
{
    for (size_t i = 0; i < w->snaps.n; i++)
        if (strcmp(w->snaps.c[i].path, path) == 0)
            return &w->snaps.c[i];
    return NULL;
}

static void forget(AiWorktree *w, AiChange *c)
{
    size_t i = (size_t)(c - w->snaps.c);
    free(c->path);
    ai_strbuf_free(&c->base);
    ai_strbuf_free(&c->now);
    memmove(c, c + 1, (w->snaps.n - i - 1) * sizeof *c);
    w->snaps.n--;
}

static unsigned long long hash(const AiStrBuf *text) /* NULL = there is no file */
{
    return text ? ai_hash(AI_HASH_START, ai_strbuf_str(text), text->len) : 0;
}

int ai_snapshot_before(AiWorktree *w, const char *path, const AiStrBuf *text)
{
    AiChange *c = find(w, path);
    if (c) {
        c->mixed |= c->wrote != hash(text); /* the user, or a command, was here */
        return 0;
    }
    c = ai_changes_add(&w->snaps, path);
    if (!c)
        return -1;
    c->is_new = !text;
    if (text)
        ai_strbuf_add(&c->base, ai_strbuf_str(text), text->len);
    c->wrote = hash(text);
    if (!c->base.oom)
        return 0;
    forget(w, c);
    return -1;
}

void ai_snapshot_after(AiWorktree *w, const char *path, const AiStrBuf *text)
{
    AiChange *c = find(w, path);
    if (c)
        c->wrote = hash(text);
}

/* The file now: 1 = there and text, 0 = there, -1 = not there. */
static int look(const AiWorktree *w, const char *path, AiStrBuf *now)
{
    AiFs fs;
    AiPath p;
    AiStrBuf why = { 0 }; /* freed below */
    int rc = ai_fs_init(&fs, w->top, &why) == 0 && ai_fs_find(&fs, path, &p, &why) == 0
                 ? (p.exists ? ai_fs_read(&p, now, &why) == 0 : -1) : 0;
    ai_fs_free(&fs);
    ai_strbuf_free(&why);
    return rc;
}

int ai_snapshot_changes(const AiWorktree *w, AiChanges *out)
{
    for (size_t i = 0; i < w->snaps.n; i++) {
        const AiChange *was = &w->snaps.c[i];
        AiStrBuf now = { 0 }; /* c takes it, or it is freed below */
        int is = look(w, was->path, &now);
        int same = is < 0 ? was->is_new
                          : is == 1 && !was->is_new && hash(&now) == hash(&was->base);
        AiChange *c = same ? NULL : ai_changes_add(out, was->path);
        if (c) {
            c->is_new = was->is_new;
            c->gone = is < 0;
            c->opaque = is == 0;
            if (!c->opaque)
                ai_strbuf_add(&c->base, ai_strbuf_str(&was->base), was->base.len);
            c->now = now;
            c->mixed = was->mixed || was->wrote != (is < 0 ? 0 : hash(&now));
        } else {
            ai_strbuf_free(&now);
        }
        if (!same && (!c || c->base.oom || c->now.oom)) {
            ai_changes_free(out);
            return -1;
        }
    }
    return 0;
}

void ai_snapshot_take(AiWorktree *w, const char *path, const AiStrBuf *text)
{
    AiChange *c = find(w, path);
    AiStrBuf base = { 0 }; /* c takes it */
    if (c && text)
        ai_strbuf_add(&base, ai_strbuf_str(text), text->len);
    if (c && text && !base.oom) {
        ai_strbuf_free(&c->base);
        c->base = base;
        c->is_new = 0;
    } else if (c) {
        forget(w, c); /* as it is now is how it should be */
        ai_strbuf_free(&base);
    }
}

int ai_snapshot_revert(AiWorktree *w, AiStrBuf *names, AiStrBuf *why)
{
    AiChanges cs = { 0 }; /* freed below */
    int rc = ai_snapshot_changes(w, &cs);
    if (rc < 0)
        ai_strbuf_puts(why, "out of memory");
    for (size_t i = 0; rc == 0 && i < cs.n; i++) {
        const AiChange *c = &cs.c[i];
        if (c->mixed || c->opaque) {
            ai_strbuf_printf(names, "%s%s", names->len ? ", " : "", c->path);
        } else if ((rc = ai_unchange(w, c, NULL, why)) == 0) {
            AiChange *s = find(w, c->path);
            if (s)
                forget(w, s);
        }
    }
    if (rc == 0 && !names->len)
        ai_changes_free(&w->snaps);
    ai_changes_free(&cs);
    return rc;
}
