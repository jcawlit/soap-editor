/* ai_policy_filter.c — the filters that may read a pipe without being
 * listed, as long as they only read. See ai_policy.h. */
#include <string.h>

#include "ai_policy.h"

static int in(const char *const *list, const char *w)
{
    for (; *list; list++)
        if (!strcmp(*list, w))
            return 1;
    return 0;
}

/* A single-dash option word with one of these letters in it. */
static int has_flag(const char *const *w, const char *letters, const char *const *longs)
{
    for (size_t i = 1; w[i]; i++) {
        if (w[i][0] == '-' && w[i][1] != '-' && strpbrk(w[i] + 1, letters))
            return 1;
        for (size_t k = 0; longs && longs[k]; k++)
            if (!strncmp(w[i], longs[k], strlen(longs[k])))
                return 1;
    }
    return 0;
}

/* sed -n with a script that only prints: 1,20p  /re/p  $p  = */
static int printing_sed(const char *s)
{
    for (; *s; s++) {
        if (*s == '/') { /* a regular expression, to its end */
            for (s++; *s && *s != '/'; s++)
                if (*s == '\\' && s[1])
                    s++;
            if (!*s)
                return 0;
        } else if (!strchr("0123456789,$p;!{}=q \t\n", *s)) {
            return 0;
        }
    }
    return 1;
}

static int safe_sed(const char *const *w)
{
    int quiet = 0, script = 0;
    for (size_t i = 1; w[i]; i++) {
        if (!strcmp(w[i], "-n") || !strcmp(w[i], "--quiet") || !strcmp(w[i], "--silent")) {
            quiet = 1;
        } else if (!strcmp(w[i], "-E") || !strcmp(w[i], "-r") || !strcmp(w[i], "--posix")) {
            continue;
        } else if (!strcmp(w[i], "-e") && w[i + 1]) {
            if (!printing_sed(w[++i]))
                return 0;
            script = 1;
        } else if (w[i][0] == '-') {
            return 0; /* -i, -f, -s, ... */
        } else if (!script) {
            if (!printing_sed(w[i]))
                return 0;
            script = 1;
        }
    }
    return quiet && script;
}

static int safe_awk(const char *const *w)
{
    for (size_t i = 1; w[i]; i++) {
        if (!strcmp(w[i], "-F") || !strcmp(w[i], "-v")) {
            i += w[i + 1] != NULL;
        } else if (!strncmp(w[i], "-F", 2)) {
            continue;
        } else if (w[i][0] == '-') {
            return 0; /* -f prog, ... */
        } else {
            return !strstr(w[i], "system") && !strstr(w[i], "getline") && !strpbrk(w[i], ">|");
        }
    }
    return 0;
}

static size_t operands(const char *const *w)
{
    size_t n = 0;
    for (size_t i = 1; w[i]; i++)
        n += w[i][0] != '-' || !w[i][1]; /* - is stdin */
    return n;
}

/* May it read what the one before printed without being listed? */
int ai_policy_filter(const char *const *w, int plan)
{
    static const char *const plain[] = { "head", "wc", "cut", "tr", "cat", "nl", NULL };
    static const char *const follow[] = { "--follow", "--pid", NULL };
    static const char *const recurse[] = { "--recursive", "--dereference-recursive", "--dir",
                                           "--devices", NULL };
    static const char *const pre[] = { "--pre", "--search-zip", NULL };
    static const char *const output[] = { "--output", "--compress-program", NULL };
    const char *p = w[0];
    if (in(plain, p))
        return 1;
    if (!strcmp(p, "tail"))
        return !has_flag(w, "fF", follow);
    if (!strcmp(p, "grep"))
        return !has_flag(w, "rRd", recurse);
    if (!strcmp(p, "rg"))
        return !has_flag(w, "z", pre);
    if (!strcmp(p, "sort"))
        return !has_flag(w, "oT", output);
    if (!strcmp(p, "uniq"))
        return operands(w) <= 1;
    if (!strcmp(p, "tee"))
        return !plan;
    if (!strcmp(p, "sed"))
        return safe_sed(w);
    if (!strcmp(p, "awk"))
        return safe_awk(w);
    return 0;
}

/* The word that is sed's script or awk's program: /re/p is no path. 0 = none. */
size_t ai_policy_script_at(const char *const *w)
{
    int sed = !strcmp(w[0], "sed");
    if (!sed && strcmp(w[0], "awk"))
        return 0;
    for (size_t i = 1; w[i]; i++) {
        if (sed && !strcmp(w[i], "-e"))
            return w[i + 1] ? i + 1 : 0;
        if (!sed && (!strcmp(w[i], "-F") || !strcmp(w[i], "-v")) && w[i + 1])
            i++;
        else if (w[i][0] != '-')
            return i;
    }
    return 0;
}
