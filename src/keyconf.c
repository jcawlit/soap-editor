/* keyconf.c — parse, validate and write keys.conf. Pure: no I/O. See keyconf.h. */
#include "keyconf.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "term.h" /* key codes only */

#define SECTION_NONE (-1)
#define SECTION_COMMANDS (-2)

/* Ctrl + punctuation: C-\ C-] C-^ C-_ are bytes 28..31. */
static const char ctrl_punct[] = "\\]^_";

static const char *const mode_names[KM_COUNT] = { "normal", "insert", "visual", "tree", "term" };

static const struct {
    int key;
    const char *name;
} named_keys[] = {
    { KEY_TAB, "Tab" },      { KEY_SHIFT_TAB, "S-Tab" }, { KEY_ENTER, "Enter" },
    { KEY_ESC, "Esc" },      { ' ', "Space" },           { KEY_BACKSPACE, "BS" },
    { KEY_DELETE, "Del" },   { KEY_UP, "Up" },           { KEY_DOWN, "Down" },
    { KEY_LEFT, "Left" },    { KEY_RIGHT, "Right" },     { KEY_HOME, "Home" },
    { KEY_END, "End" },      { KEY_PAGE_UP, "PgUp" },    { KEY_PAGE_DOWN, "PgDn" },
    { '#', "Hash" },         { KEY_ALT_ENTER, "M-Enter" },
};

const char *keyconf_mode_name(int mode)
{
    return mode >= 0 && mode < KM_COUNT ? mode_names[mode] : "?";
}

/* ---- key names ---------------------------------------------------------------- */

int keyconf_parse_key(const char *t, int keys[KEYCONF_SEQ_MAX])
{
    size_t len = strlen(t);
    memset(keys, 0, KEYCONF_SEQ_MAX * sizeof *keys);
    for (size_t i = 0; i < sizeof named_keys / sizeof named_keys[0]; i++) {
        if (strcmp(t, named_keys[i].name) == 0) {
            keys[0] = named_keys[i].key;
            return 0;
        }
    }
    if (len == 3 && t[0] == 'M' && t[1] == '-' && t[2] > ' ' && t[2] < 127) { /* Alt */
        keys[0] = KEY_ALT(t[2]);
        return 0;
    }
    if (len >= 2 && (t[0] == 'C' || t[0] == 'S') && t[1] == '-') { /* modifier syntax */
        if (t[0] == 'C' && len == 3 && isalpha((unsigned char)t[2])) {
            keys[0] = CTRL_KEY(tolower((unsigned char)t[2]));
            return 0;
        }
        const char *p = t[0] == 'C' && len == 3 && t[2] ? strchr(ctrl_punct, t[2]) : NULL;
        if (p) {
            keys[0] = 28 + (int)(p - ctrl_punct);
            return 0;
        }
        return -1;
    }
    if (len == 0 || len > KEYCONF_SEQ_MAX)
        return -1;
    for (size_t i = 0; i < len; i++) { /* plain printable ASCII: "x", "dd", "gT" */
        unsigned char c = (unsigned char)t[i];
        if (c <= ' ' || c >= 127)
            return -1;
        keys[i] = c;
    }
    return 0;
}

int keyconf_format_key(const int keys[KEYCONF_SEQ_MAX], char *out, size_t cap)
{
    char buf[KEYCONF_SEQ_MAX + 1];
    size_t n = 0;
    if (keys[0] == 0)
        return -1;
    if (KEYCONF_SEQ_MAX == 1 || keys[1] == 0) {
        for (size_t i = 0; i < sizeof named_keys / sizeof named_keys[0]; i++)
            if (keys[0] == named_keys[i].key)
                return (size_t)snprintf(out, cap, "%s", named_keys[i].name) < cap ? 0 : -1;
        if (keys[0] >= 1 && keys[0] <= 26)
            return (size_t)snprintf(out, cap, "C-%c", 'a' + keys[0] - 1) < cap ? 0 : -1;
        if (keys[0] >= 28 && keys[0] <= 31)
            return (size_t)snprintf(out, cap, "C-%c", ctrl_punct[keys[0] - 28]) < cap ? 0 : -1;
        if (KEY_IS_ALT(keys[0]))
            return (size_t)snprintf(out, cap, "M-%c", keys[0] - KEY_ALT_BASE) < cap ? 0 : -1;
    }
    for (size_t i = 0; i < KEYCONF_SEQ_MAX && keys[i]; i++) {
        if (keys[i] <= ' ' || keys[i] >= 127)
            return -1;
        buf[n++] = (char)keys[i];
    }
    buf[n] = '\0';
    return (size_t)snprintf(out, cap, "%s", buf) < cap ? 0 : -1;
}

/* ---- loading ----------------------------------------------------------------------- */

typedef struct {
    const KeySchema *s;
    KeyConf *kc;
    KeyConfError *err;
    int section;                                  /* KM_* or SECTION_* */
    int seen[KM_COUNT][KEYCONF_MAX_ACTIONS];      /* line that set the action */
} Loader;

static int fail(KeyConfError *err, int line, const char *fmt, ...)
{
    va_list ap;
    err->line = line;
    va_start(ap, fmt);
    vsnprintf(err->msg, sizeof err->msg, fmt, ap);
    va_end(ap);
    return -1;
}

/* Old action names still accepted in keys.conf files written before a rename. */
static const struct {
    const char *old, *now;
} renamed[] = {
    { "tab_next", "window_next" }, /* windows hold one view; Tab cycles windows */
    { "tab_prev", "window_prev" },
};

static int find_action(const KeySchema *s, const char *name)
{
    for (size_t i = 0; i < sizeof renamed / sizeof renamed[0]; i++)
        if (strcmp(name, renamed[i].old) == 0)
            name = renamed[i].now;
    for (size_t i = 0; i < s->nactions; i++)
        if (strcmp(s->actions[i].name, name) == 0)
            return (int)i;
    return -1;
}

static void unbind_action(KeyConf *kc, int mode, int action)
{
    size_t keep = 0;
    for (size_t i = 0; i < kc->nbinds[mode]; i++)
        if (kc->binds[mode][i].action != action)
            kc->binds[mode][keep++] = kc->binds[mode][i];
    kc->nbinds[mode] = keep;
}

/* Bind every space-separated key token in `value` to `action`. */
static int bind_keys(Loader *L, int mode, int action, const char *value, int line)
{
    const char *p = value;
    for (;;) {
        while (*p == ' ' || *p == '\t')
            p++;
        if (!*p)
            return 0;
        size_t len = strcspn(p, " \t");
        char tok[32];
        KeyBind b = { .action = action, .line = line };
        snprintf(tok, sizeof tok, "%.*s", (int)(len < sizeof tok ? len : sizeof tok - 1), p);
        if (len >= sizeof tok || keyconf_parse_key(tok, b.keys) < 0)
            return fail(L->err, line, "bad key '%s' for %s", tok, L->s->actions[action].name);
        if (L->kc->nbinds[mode] == KEYCONF_MAX_BINDS)
            return fail(L->err, line, "too many bindings in [%s]", mode_names[mode]);
        L->kc->binds[mode][L->kc->nbinds[mode]++] = b;
        p += len;
    }
}

static char *strip_space(char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1]))
        s[--n] = '\0';
    return s;
}

/* '#' starts a comment at the start of a line or after whitespace. */
static void strip_comment(char *s)
{
    for (size_t i = 0; s[i]; i++) {
        if (s[i] == '#' && (i == 0 || isspace((unsigned char)s[i - 1]))) {
            s[i] = '\0';
            return;
        }
    }
}

static int parse_section(Loader *L, char *p, int line)
{
    char *end = strchr(p, ']');
    if (!end || end[1])
        return fail(L->err, line, "bad section header (expected [name])");
    *end = '\0';
    p = strip_space(p + 1);
    for (int m = 0; m < KM_COUNT; m++) {
        if (strcmp(p, mode_names[m]) == 0) {
            L->section = m;
            return 0;
        }
    }
    if (strcmp(p, "commands") == 0) {
        L->section = SECTION_COMMANDS;
        return 0;
    }
    return fail(L->err, line, "unknown section [%s] (use normal, insert, visual, tree or term)", p);
}

static int parse_line(Loader *L, char *raw, int line)
{
    strip_comment(raw);
    char *p = strip_space(raw);
    if (!*p)
        return 0;
    if (*p == '[')
        return parse_section(L, p, line);
    if (L->section == SECTION_NONE)
        return fail(L->err, line, "binding outside a section; add [normal] above it");
    if (L->section == SECTION_COMMANDS)
        return fail(L->err, line, "[commands] is a read-only reference; keep it commented");
    char *eq = strchr(p, '=');
    if (!eq)
        return fail(L->err, line, "expected 'action = keys'");
    *eq = '\0';
    const char *name = strip_space(p);
    int mode = L->section, a = find_action(L->s, name);
    if (a < 0 || !(L->s->actions[a].modes & KM_BIT(mode)))
        return fail(L->err, line, "unknown action '%s' in [%s]", name, mode_names[mode]);
    if (L->seen[mode][a])
        return fail(L->err, line, "%s is already set on line %d", name, L->seen[mode][a]);
    L->seen[mode][a] = line;
    unbind_action(L->kc, mode, a);
    return bind_keys(L, mode, a, strip_space(eq + 1), line);
}

/* ---- validation ---------------------------------------------------------------------- */

static size_t seq_len(const KeyBind *b)
{
    size_t n = 0;
    while (n < KEYCONF_SEQ_MAX && b->keys[n])
        n++;
    return n;
}

/* 2 = same keys, 1 = a is a proper prefix of b (so b could never fire), 0 = neither. */
static int overlap(const KeyBind *a, const KeyBind *b)
{
    size_t na = seq_len(a), nb = seq_len(b);
    if (na > nb || memcmp(a->keys, b->keys, na * sizeof(int)) != 0)
        return 0;
    return na == nb ? 2 : 1;
}

/* Actions added later (KM_LATER) give up a default key (line 0) that the file
 * already uses, so new features never break an older keys.conf. */
static void yield_defaults(Loader *L, int m)
{
    KeyBind *bs = L->kc->binds[m];
    size_t keep = 0, n = L->kc->nbinds[m];
    for (size_t i = 0; i < n; i++) {
        int taken = 0, yields = !bs[i].line && (L->s->actions[bs[i].action].modes & KM_LATER);
        for (size_t j = 0; j < n && yields && !taken; j++) {
            int op_i = (L->s->actions[bs[i].action].modes & KM_OPERATOR) != 0;
            int op_j = (L->s->actions[bs[j].action].modes & KM_OPERATOR) != 0;
            int ij = overlap(&bs[i], &bs[j]), ji = overlap(&bs[j], &bs[i]);
            taken = bs[j].line && (ij == 2 || (ij == 1 && !op_i) || (ji == 1 && !op_j));
        }
        bs[i].line = taken ? -1 : bs[i].line; /* dropped below, once all are compared */
    }
    for (size_t i = 0; i < n; i++)
        if (bs[i].line >= 0)
            bs[keep++] = bs[i];
    L->kc->nbinds[m] = keep;
}

static int check_conflicts(Loader *L, int m)
{
    const KeyBind *bs = L->kc->binds[m];
    for (size_t i = 0; i < L->kc->nbinds[m]; i++) {
        for (size_t j = 0; j < L->kc->nbinds[m]; j++) {
            int o = i == j ? 0 : overlap(&bs[i], &bs[j]);
            int op = (L->s->actions[bs[i].action].modes & KM_OPERATOR) != 0;
            if (!o || (o == 2 && j < i) || (o == 1 && op)) /* "d" may start "dd" */
                continue;
            char ki[32], kj[32];
            keyconf_format_key(bs[i].keys, ki, sizeof ki);
            keyconf_format_key(bs[j].keys, kj, sizeof kj);
            int line = bs[i].line > bs[j].line ? bs[i].line : bs[j].line;
            const char *ai = L->s->actions[bs[i].action].name;
            const char *aj = L->s->actions[bs[j].action].name;
            if (o == 2)
                return fail(L->err, line, "%s is bound to both %s and %s in [%s]", ki, ai, aj,
                            mode_names[m]);
            return fail(L->err, line, "%s (%s) blocks %s (%s) in [%s]", ki, ai, kj, aj,
                        mode_names[m]);
        }
    }
    return 0;
}

/* Lockout protection: never let a config leave the user without a way out. */
static int check_requirements(Loader *L)
{
    for (size_t r = 0; r < L->s->nrequired; r++) {
        const KeyRequirement *req = &L->s->required[r];
        char names[96] = "";
        size_t used = 0;
        int line = 0;
        for (size_t k = 0; k < 4 && req->any_of[k]; k++) {
            int a = find_action(L->s, req->any_of[k]);
            for (size_t i = 0; a >= 0 && i < L->kc->nbinds[req->mode]; i++)
                if (L->kc->binds[req->mode][i].action == a)
                    goto satisfied;
            if (a >= 0 && L->seen[req->mode][a] > line)
                line = L->seen[req->mode][a];
            used += (size_t)snprintf(names + used, sizeof names - used, "%s%s", k ? " or " : "",
                                     req->any_of[k]);
            if (used >= sizeof names)
                used = sizeof names - 1;
        }
        return fail(L->err, line, "lockout protection: [%s] must keep %s bound",
                    mode_names[req->mode], names);
    satisfied:;
    }
    return 0;
}

int keyconf_load(const KeySchema *s, const char *text, KeyConf *out, KeyConfError *err)
{
    static const char *const no_text = "";
    Loader *L = calloc(1, sizeof *L); /* owned here; freed before return */
    if (!L)
        return fail(err, 0, "out of memory");
    *L = (Loader){ .s = s, .kc = out, .err = err, .section = SECTION_NONE };
    memset(out, 0, sizeof *out);
    *err = (KeyConfError){ 0 };
    int rc = s->nactions <= KEYCONF_MAX_ACTIONS ? 0 : fail(err, 0, "too many actions");
    for (size_t a = 0; rc == 0 && a < s->nactions; a++) /* built-in defaults first */
        for (int m = 0; rc == 0 && m < KM_COUNT; m++)
            if (s->actions[a].modes & KM_BIT(m))
                rc = bind_keys(L, m, (int)a, s->actions[a].keys, 0);

    const char *p = text ? text : no_text;
    for (int line = 1; rc == 0 && *p; line++) {
        size_t len = strcspn(p, "\n");
        char buf[512];
        if (len >= sizeof buf)
            rc = fail(err, line, "line is too long");
        else {
            memcpy(buf, p, len);
            buf[len] = '\0';
            rc = parse_line(L, buf, line);
        }
        p += len + (p[len] == '\n');
    }
    for (int m = 0; rc == 0 && m < KM_COUNT; m++) {
        yield_defaults(L, m);
        rc = check_conflicts(L, m);
    }
    if (rc == 0)
        rc = check_requirements(L);
    free(L);
    return rc;
}
