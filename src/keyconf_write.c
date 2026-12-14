/* keyconf_write.c — render a KeyConf as keys.conf text (see keyconf.h). Pure. */
#include "keyconf.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Growable string; `oom` makes every later append a no-op. */
typedef struct {
    char *s;
    size_t len, cap;
    int oom;
} Str;

static void str_printf(Str *st, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (st->oom || n < 0)
        return;
    if (st->len + (size_t)n + 1 > st->cap) {
        size_t cap = st->cap ? st->cap : 4096;
        while (cap < st->len + (size_t)n + 1)
            cap *= 2;
        char *p = realloc(st->s, cap);
        if (!p) {
            st->oom = 1;
            return;
        }
        st->s = p;
        st->cap = cap;
    }
    va_start(ap, fmt);
    vsnprintf(st->s + st->len, st->cap - st->len, fmt, ap);
    va_end(ap);
    st->len += (size_t)n;
}

static const char header[] =
    "# soap keybindings. Edit, then :w inside soap to apply them immediately.\n"
    "#\n"
    "#   action = key [key ...]    # description\n"
    "#\n"
    "# Keys: single characters (j, $, /), sequences of up to 3 (dd, gg, gT),\n"
    "#       Tab S-Tab Enter Esc Space BS Del Up Down Left Right Home End PgUp PgDn,\n"
    "#       Ctrl combos C-a .. C-z (C-i is Tab, C-m is Enter), C-\\ C-] C-^ C-_,\n"
    "#       and Alt combos M-h, M-<, ... (Alt+key; Ctrl+Shift+key cannot be told apart).\n"
    "# An empty right-hand side unbinds an action. Actions missing from this file\n"
    "# keep their built-in keys. The ':' prompt keys are fixed.\n"
    "# [insert] sequences like 'escape = Esc jj' type the first key, then take\n"
    "# it back if the sequence completes.\n"
    "# [term] keys are caught in a terminal window; all other keys go to the shell.\n"
    "# 'term_leave = C-\\ jj' leaves with jj too (the first j is erased with Backspace).\n"
    "# ':keys reset' rewrites this file with the defaults.\n";

/* "h Left" for one action in one mode. */
static void keys_of(const KeyConf *kc, int mode, int action, char *out, size_t cap)
{
    size_t used = 0;
    out[0] = '\0';
    for (size_t i = 0; i < kc->nbinds[mode]; i++) {
        char name[32];
        if (kc->binds[mode][i].action != action ||
            keyconf_format_key(kc->binds[mode][i].keys, name, sizeof name) < 0)
            continue;
        int n = snprintf(out + used, cap - used, "%s%s", used ? " " : "", name);
        if (n < 0 || (size_t)n >= cap - used)
            return; /* truncated: cap is generous, so this does not happen */
        used += (size_t)n;
    }
}

/* "\n[mode]\n" and one "action = keys # help" line per action of that mode. */
static void section(Str *st, const KeySchema *s, const KeyConf *kc, int m)
{
    str_printf(st, "\n[%s]\n", keyconf_mode_name(m));
    for (size_t a = 0; a < s->nactions; a++) {
        if (!(s->actions[a].modes & KM_BIT(m)))
            continue;
        char keys[128];
        keys_of(kc, m, (int)a, keys, sizeof keys);
        str_printf(st, "%-16s = %-14s # %s\n", s->actions[a].name, keys, s->actions[a].help);
    }
}

char *keyconf_serialize(const KeySchema *s, const KeyConf *kc,
                        const KeyConfNote *notes, size_t nnotes)
{
    Str st = { 0 };
    str_printf(&st, "%s", header);
    for (int m = 0; m < KM_COUNT; m++)
        section(&st, s, kc, m);
    str_printf(&st, "\n[commands]\n# Reference only: ':' commands cannot be remapped.\n");
    for (size_t i = 0; i < nnotes; i++)
        str_printf(&st, "#   :%-14s %s\n", notes[i].name, notes[i].help);
    if (st.oom) {
        free(st.s);
        return NULL;
    }
    return st.s; /* ownership passes to the caller */
}

/* Does `text` have a "[name]" section line? */
static int has_section(const char *text, const char *name)
{
    size_t n = strlen(name);
    for (const char *l = text; l && *l; l = strchr(l, '\n'), l = l ? l + 1 : NULL) {
        while (*l == ' ' || *l == '\t')
            l++;
        if (*l == '[' && strncmp(l + 1, name, n) == 0 && l[n + 1] == ']')
            return 1;
    }
    return 0;
}

/* Offset of the first section line, if everything before it is comments or
 * blank (the generated header); else 0, meaning "keep the top as it is". */
static size_t header_end(const char *text)
{
    const char *l = text;
    while (*l) {
        const char *p = l;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '[')
            return (size_t)(l - text);
        if (*p != '#' && *p != '\n' && *p != '\r')
            return 0;
        const char *nl = strchr(l, '\n');
        if (!nl)
            return 0;
        l = nl + 1;
    }
    return 0;
}

char *keyconf_upgrade(const KeySchema *s, const KeyConf *defaults, const char *old, int *changed)
{
    Str st = { 0 };
    size_t top = header_end(old);
    if (top)
        str_printf(&st, "%s\n%s", header, old + top);
    else
        str_printf(&st, "%s", old);
    if (st.len && st.s[st.len - 1] != '\n')
        str_printf(&st, "\n");
    for (int m = 0; m < KM_COUNT; m++)
        if (!has_section(old, keyconf_mode_name(m)))
            section(&st, s, defaults, m);
    if (st.oom || !st.s) {
        free(st.s);
        return NULL;
    }
    *changed = strcmp(st.s, old) != 0;
    return st.s; /* ownership passes to the caller */
}
