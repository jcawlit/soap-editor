/* render_fade.c — windows without focus are drawn in paler colours, so that
 * the one you type in stands out. It works on the finished row: every 24-bit
 * colour ("38;2;R;G;B", "48;2;R;G;B") in it is moved towards the background,
 * whatever drew it: a file, a program in a terminal, a tool. */
#include "render.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* "38;2;" or "48;2;" at s, inside an escape sequence? */
static int colour_at(const char *s, const char *end)
{
    return end - s > 5 && (s[0] == '3' || s[0] == '4') && memcmp(s + 1, "8;2;", 4) == 0;
}

static int number(const char **s, const char *end)
{
    int n = 0;
    while (*s < end && **s >= '0' && **s <= '9' && n < 256)
        n = n * 10 + *(*s)++ - '0';
    return n;
}

void render_fade(ABuf *ab, size_t from, const Theme *th)
{
    if (!th->fade || ab->oom || ab->len <= from)
        return;
    size_t len = ab->len - from;
    char *old = malloc(len); /* the row as it was; freed below */
    if (!old)
        return; /* it stays bright */
    memcpy(old, ab->data + from, len);
    ab->len = from;
    const char *s = old, *end = old + len, *kept = old;
    for (int escape = 0; s < end;) {
        if (*s == '\x1b')
            escape = 1;
        else if (escape && *s == 'm')
            escape = 0;
        if (!escape || !colour_at(s, end)) {
            s++;
            continue;
        }
        s += 5;
        ab_append(ab, kept, (size_t)(s - kept));
        for (int shift = 16; shift >= 0; shift -= 8) {
            char out[16];
            int c = number(&s, end), bg = (int)(th->term_bg >> shift & 255);
            int n = snprintf(out, sizeof out, "%d", c + (bg - c) * th->fade / 100);
            ab_append(ab, out, (size_t)n);
            if (shift && s < end && *s == ';') {
                ab_append(ab, ";", 1);
                s++;
            }
        }
        kept = s;
    }
    ab_append(ab, kept, (size_t)(end - kept));
    free(old);
}
