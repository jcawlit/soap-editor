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
    "# trim keybindings. Edit, then :w inside trim to apply them immediately.\n"
    "#\n"
    "#   action = key [key ...]    # description\n"
    "#\n"
    "# Keys: single characters (j, $, /), sequences of up to 3 (dd, gg, gT),\n"
    "#       Tab S-Tab Enter Esc Space BS Del Up Down Left Right Home End PgUp PgDn,\n"
    "#       and Ctrl combos C-a .. C-z (C-i is Tab, C-m is Enter), C-\\ C-] C-^ C-_.\n"
    "# An empty right-hand side unbinds an action. Actions missing from this file\n"
    "# keep their built-in keys. The ':' prompt keys are fixed.\n"
    "# [insert] sequences like 'escape = Esc jj' type the first key, then take\n"
    "# it back if the sequence completes.\n"
    "# [term] keys are caught in a terminal tab; all other keys go to the shell.\n"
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

char *keyconf_serialize(const KeySchema *s, const KeyConf *kc,
                        const KeyConfNote *notes, size_t nnotes)
{
    Str st = { 0 };
    str_printf(&st, "%s", header);
    for (int m = 0; m < KM_COUNT; m++) {
        str_printf(&st, "\n[%s]\n", keyconf_mode_name(m));
        for (size_t a = 0; a < s->nactions; a++) {
            if (!(s->actions[a].modes & KM_BIT(m)))
                continue;
            char keys[128];
            keys_of(kc, m, (int)a, keys, sizeof keys);
            str_printf(&st, "%-16s = %-14s # %s\n", s->actions[a].name, keys,
                       s->actions[a].help);
        }
    }
    str_printf(&st, "\n[commands]\n# Reference only: ':' commands cannot be remapped.\n");
    for (size_t i = 0; i < nnotes; i++)
        str_printf(&st, "#   :%-14s %s\n", notes[i].name, notes[i].help);
    if (st.oom) {
        free(st.s);
        return NULL;
    }
    return st.s; /* ownership passes to the caller */
}
