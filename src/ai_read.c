/* ai_read.c — read_file and file_outline: one file. See ai_tools.h. */
#include <string.h>

#include "ai_outline.h"
#include "ai_tools.h"

#define READ_LINES 300
#define READ_BYTES (24u << 10)

/* Lines from..to (1-based) of `text` with their numbers, at most READ_BYTES.
 * Returns the last one that was put out, and how many there are in *total. */
static long put_lines(const AiStrBuf *text, long from, long to, AiStrBuf *out, long *total)
{
    long row = 0, last = from - 1;
    int full = 0;
    for (size_t i = 0; i < text->len;) {
        const char *nl = memchr(text->s + i, '\n', text->len - i);
        size_t end = nl ? (size_t)(nl - text->s) : text->len, n = end - i;
        row++;
        if (row >= from && row <= to && !full) {
            full = out->len + n + 16 > READ_BYTES;
            if (!full || last < from) { /* of one huge line its start and end */
                ai_strbuf_printf(out, "%4ld | ", row);
                ai_truncate(text->s + i, n, full ? READ_BYTES - 200 : n, out);
                ai_strbuf_puts(out, "\n");
                last = row;
            }
        }
        i = end + 1;
    }
    *total = row;
    return last;
}

static int find(const AiToolEnv *env, AiFs *fs, const char *path, AiPath *p, AiStrBuf *text,
                AiStrBuf *why)
{
    return ai_fs_find(fs, path, p, why) < 0 ? -1 : ai_tool_file(env, p, text, why);
}

int ai_read_lines(const AiToolEnv *env, AiFs *fs, const char *path, long from, long to,
                  AiToolResult *r, AiStrBuf *why)
{
    AiStrBuf text = { 0 }, lines = { 0 }; /* both freed below */
    AiPath p;
    long total, last;
    if (to > from + READ_LINES - 1)
        to = from + READ_LINES - 1;
    int rc = find(env, fs, path, &p, &text, why);
    if (rc == 0 && (last = put_lines(&text, from, to, &lines, &total)) < from) {
        ai_strbuf_printf(&r->text, "[%s has %ld lines: nothing at line %ld]", p.rel, total, from);
        ai_strbuf_printf(&r->brief, "%ld lines in all", total);
    } else if (rc == 0) {
        int staged = env->overlay && ai_overlay_find(env->overlay, p.rel);
        ai_strbuf_printf(&r->text, "[%s:%ld-%ld of %ld%s]\n", p.rel, from, last, total,
                         staged ? ", with your edits that the user has not accepted yet" : "");
        ai_strbuf_add(&r->text, ai_strbuf_str(&lines), lines.len);
        ai_strbuf_printf(&r->title, ":%ld-%ld", from, last);
        ai_strbuf_printf(&r->brief, "%ld line%s", last - from + 1, last == from ? "" : "s");
    }
    r->text.oom |= text.oom || lines.oom;
    ai_strbuf_free(&text);
    ai_strbuf_free(&lines);
    return rc;
}

int ai_read_outline(const AiToolEnv *env, AiFs *fs, const char *path, AiToolResult *r,
                    AiStrBuf *why)
{
    AiStrBuf text = { 0 }, rows = { 0 }; /* both freed below */
    AiPath p;
    int rc = find(env, fs, path, &p, &text, why);
    long n = rc == 0 ? ai_outline(p.rel, ai_strbuf_str(&text), text.len, &rows) : 0;
    if (n < 0) {
        ai_strbuf_puts(why, "no outline for this kind of file, only for " AI_OUTLINE_LANGUAGES
                            ": use read_file or search_grep");
        rc = -1;
    } else if (rc == 0) {
        long total = 0;
        for (size_t i = 0; i < text.len; i++)
            total += text.s[i] == '\n' || i + 1 == text.len;
        ai_strbuf_printf(&r->text, "[%s: %ld definition%s in %ld lines]\n", p.rel, n,
                         n == 1 ? "" : "s", total);
        ai_strbuf_add(&r->text, ai_strbuf_str(&rows), rows.len);
        ai_strbuf_printf(&r->brief, "%ld definition%s", n, n == 1 ? "" : "s");
    }
    r->text.oom |= text.oom || rows.oom;
    ai_strbuf_free(&text);
    ai_strbuf_free(&rows);
    return rc;
}
