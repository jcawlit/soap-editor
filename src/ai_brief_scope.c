/* ai_brief_scope.c — where the Brief lets edits go, and which commands it
 * lets run. See ai_brief.h. */
#include <stdio.h>
#include <string.h>

#include "ai_brief.h"
#include "ai_ignore.h"
#include "ai_policy.h"

static const char *skip_blanks(const char *s, const char *end)
{
    while (s < end && (*s == ' ' || *s == '\t'))
        s++;
    return s;
}

int ai_brief_may_write(const AiBrief *b, const char *rel)
{
    if (!b->write.len)
        return 1;
    for (size_t i = 0; i < b->write.len;) {
        const char *nl = memchr(b->write.s + i, '\n', b->write.len - i);
        char glob[AI_PATH_MAX];
        size_t n = (size_t)(nl - b->write.s) - i;
        snprintf(glob, sizeof glob, "%.*s", (int)n, b->write.s + i);
        if (ai_glob_path(glob, rel))
            return 1;
        i += n + 1;
    }
    return 0;
}

/* Does `entry` ("make test") start the words? */
static int starts(const char *entry, size_t n, const char *const *words)
{
    const char *s = entry, *end = entry + n;
    for (size_t w = 0;; w++) {
        s = skip_blanks(s, end);
        if (s == end)
            return w > 0;
        size_t len = strcspn(s, " \t");
        if (len > (size_t)(end - s))
            len = (size_t)(end - s);
        if (!words[w] || strlen(words[w]) != len || strncmp(words[w], s, len))
            return 0;
        s += len;
    }
}

int ai_brief_may_run(const AiBrief *b, const char *const *words)
{
    for (size_t i = 0; words[0] && i < b->run.len;) {
        const char *nl = memchr(b->run.s + i, '\n', b->run.len - i);
        size_t n = (size_t)(nl - b->run.s) - i;
        if (starts(b->run.s + i, n, words))
            return 1;
        i += n + 1;
    }
    return 0;
}

int ai_brief_add_run(AiBrief *b, const char *cmd)
{
    size_t n = 0;
    for (size_t i = 0; i < b->run.len; i++)
        n += b->run.s[i] == '\n';
    if (n >= AI_BRIEF_LIST_MAX || strchr(cmd, ',') || strchr(cmd, '\n') || !*cmd)
        return -1;
    if (!ai_strbuf_has_line(&b->run, cmd, strlen(cmd))) {
        ai_strbuf_puts(&b->run, cmd);
        ai_strbuf_puts(&b->run, "\n");
    }
    return b->run.oom ? -1 : 0;
}
