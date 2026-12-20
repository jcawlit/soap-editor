/* keymap_conf.c — ~/.config/soap/keys.conf: load it at startup, apply it on
 * :w, and write the defaults for :keys. (The format itself: keyconf.c.) */
#include "keymap.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "editor.h"

#define CONF_MAX (256u << 20) /* rescued text can be long */

/* ---- keys.conf ---------------------------------------------------------------------- */

int keymap_init(SoapEditor *ed)
{
    KeyConfError err;
    return keyconf_load(keymap_schema(), NULL, &ed->keys, &err);
}

int keymap_apply_text(SoapEditor *ed, const char *text, KeyConfError *err)
{
    KeyConf *next = malloc(sizeof *next); /* temporary; freed below */
    if (!next) {
        *err = (KeyConfError){ 0, "out of memory" };
        return -1;
    }
    int rc = keyconf_load(keymap_schema(), text, next, err);
    if (rc == 0)
        ed->keys = *next; /* swap in only once fully validated */
    free(next);
    return rc;
}

void keymap_report_error(SoapEditor *ed, const KeyConfError *err)
{
    if (err->line > 0)
        editor_error(ed, "keys.conf line %d: %s (previous keys kept)", err->line, err->msg);
    else
        editor_error(ed, "keys.conf: %s (previous keys kept)", err->msg);
}

int keymap_config_path(char *out, size_t cap)
{
    const char *home = getenv("HOME");
    if (!home || !*home) {
        errno = ENOENT;
        return -1;
    }
    int n = snprintf(out, cap, "%s/.config/soap/keys.conf", home);
    if (n < 0 || (size_t)n >= cap) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return 0;
}

/* Read a whole (small) file. Returns malloc'd text the caller frees. */
char *conf_read_text(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return NULL;
    size_t len = 0, cap = 4096;
    char *s = malloc(cap);
    int err = s ? 0 : ENOMEM;
    while (!err) {
        len += fread(s + len, 1, cap - len - 1, f);
        if (len < cap - 1)
            break;                          /* end of file (or a read error) */
        char *p = cap < CONF_MAX ? realloc(s, cap * 2) : NULL;
        if (!p)
            err = cap < CONF_MAX ? ENOMEM : EFBIG;
        else
            s = p, cap *= 2;
    }
    if (!err && ferror(f))
        err = EIO;
    fclose(f);
    if (err) {
        free(s);
        errno = err;
        return NULL;
    }
    s[len] = '\0';
    return s;
}

/* Blank out line `line` of text, so that the rest can be used. A bad [section]
 * takes its lines along: they must not land in the section above. Returns 0 if
 * there was nothing to blank. */
static int blank_line(char *text, int line)
{
    char *p = text;
    for (int at = 1; at < line && p; at++)
        p = (p = strchr(p, '\n')) ? p + 1 : NULL;
    if (!p)
        return 0;
    int section = p[strspn(p, " \t")] == '[', any = 0;
    do {
        for (; *p && *p != '\n'; p++) {
            any |= *p != ' ';
            *p = ' ';
        }
        p += *p == '\n';
    } while (section && *p && p[strspn(p, " \t")] != '[');
    return any;
}

/* At startup there are no previous keys to keep: use every line that works
 * and report the first that does not. */
static int apply_good_lines(SoapEditor *ed, char *text)
{
    KeyConfError first = { 0 }, err;
    int skipped = 0;
    while (keymap_apply_text(ed, text, &err) < 0) {
        if (!skipped++)
            first = err;
        if (err.line < 1 || !blank_line(text, err.line)) {
            keymap_report_error(ed, &first); /* the built-in keys stay */
            return -1;
        }
    }
    if (!skipped)
        return 0;
    char more[32] = "";
    if (skipped > 1)
        snprintf(more, sizeof more, ", and %d more", skipped - 1);
    editor_error(ed, "keys.conf line %d skipped: %s%s  ·  :keys to fix", first.line, first.msg,
                 more);
    return -1;
}

int keymap_load_user_config(SoapEditor *ed)
{
    char path[1024];
    if (keymap_config_path(path, sizeof path) < 0)
        return 0;
    char *text = conf_read_text(path);
    if (!text) {
        if (errno == ENOENT)
            return 0; /* no keys.conf: built-in keys */
        editor_error(ed, "Cannot read %s: %s", path, strerror(errno));
        return -1;
    }
    int rc = apply_good_lines(ed, text);
    free(text);
    return rc;
}

/* mkdir -p for the directory part of `path`. */
int conf_make_parent_dirs(const char *path)
{
    char dir[1024];
    if ((size_t)snprintf(dir, sizeof dir, "%s", path) >= sizeof dir)
        return -1;
    for (char *p = dir + 1; *p; p++) {
        if (*p != '/')
            continue;
        *p = '\0';
        if (mkdir(dir, 0755) < 0 && errno != EEXIST)
            return -1;
        *p = '/';
    }
    return 0;
}

int keymap_write_defaults(const char *path, const KeyConfNote *notes, size_t nnotes)
{
    KeyConf *defaults = malloc(sizeof *defaults); /* temporary; freed below */
    KeyConfError err;
    char *text = NULL;
    int rc = -1;
    if (defaults && keyconf_load(keymap_schema(), NULL, defaults, &err) == 0)
        text = keyconf_serialize(keymap_schema(), defaults, notes, nnotes);
    free(defaults);
    if (!text) {
        errno = ENOMEM;
        return -1;
    }
    FILE *f = conf_make_parent_dirs(path) == 0 ? fopen(path, "w") : NULL;
    if (f) {
        size_t len = strlen(text);
        rc = fwrite(text, 1, len, f) == len ? 0 : -1;
        if (fclose(f) != 0)
            rc = -1;
    }
    free(text);
    return rc;
}

/* Write `text` to path via a temporary file + rename, so a failed write
 * never leaves a half-written keys.conf. */
static int replace_file(const char *path, const char *text)
{
    char tmp[1100];
    if ((size_t)snprintf(tmp, sizeof tmp, "%s.tmp", path) >= sizeof tmp) {
        errno = ENAMETOOLONG;
        return -1;
    }
    FILE *f = fopen(tmp, "w");
    if (!f)
        return -1;
    size_t len = strlen(text);
    int rc = fwrite(text, 1, len, f) == len ? 0 : -1;
    if (fclose(f) != 0)
        rc = -1;
    if (rc == 0 && rename(tmp, path) < 0)
        rc = -1;
    if (rc < 0)
        remove(tmp);
    return rc;
}

int keymap_upgrade_file(const char *path, int *changed)
{
    *changed = 0;
    char *old = conf_read_text(path);                  /* owned here; sets errno */
    if (!old)
        return -1;
    KeyConf *defaults = malloc(sizeof *defaults); /* temporary; freed below */
    KeyConfError err;
    char *text = NULL;
    if (defaults && keyconf_load(keymap_schema(), NULL, defaults, &err) == 0)
        text = keyconf_upgrade(keymap_schema(), defaults, old, changed);
    int rc = -1;
    if (!text)
        errno = ENOMEM;
    else
        rc = *changed ? replace_file(path, text) : 0;
    free(old);
    free(defaults);
    free(text);
    return rc;
}
