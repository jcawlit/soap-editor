/* settings.c — :theme, :set and ~/.config/soap/settings.conf. */
#include "settings.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "editor.h"

static int settings_path(char *out, size_t cap)
{
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    int n;
    if (xdg && *xdg)
        n = snprintf(out, cap, "%s/soap/settings.conf", xdg);
    else if (home && *home)
        n = snprintf(out, cap, "%s/.config/soap/settings.conf", home);
    else
        return -1;
    return n > 0 && (size_t)n < cap ? 0 : -1;
}

static void mkdir_parent(const char *path)
{
    char tmp[1024];
    size_t n = strlen(path);
    if (n >= sizeof tmp)
        return;
    memcpy(tmp, path, n + 1);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
}

void settings_init(SoapEditor *ed)
{
    ed->opts.relnum = 1;
    ed->opts.nonum = 0;
    ed->opts.tab_width = SOAP_TAB_WIDTH;
    ed->opts.use_tabs = 0;
    ed->opts.wrap = 0;
}

void settings_load(SoapEditor *ed)
{
    char path[1024], line[256];
    if (settings_path(path, sizeof path) < 0)
        return;
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    const char *nc = getenv("NO_COLOR");
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (!eq)
            continue;
        *eq = '\0';
        char *k = line, *v = eq + 1;
        while (*k && isspace((unsigned char)*k))
            k++;
        char *ke = k + strlen(k);
        while (ke > k && isspace((unsigned char)ke[-1]))
            *--ke = '\0';
        while (*v && isspace((unsigned char)*v))
            v++;
        char *ve = v + strlen(v);
        while (ve > v && isspace((unsigned char)ve[-1]))
            *--ve = '\0';
        if (strcmp(k, "theme") == 0 && !(nc && *nc)) {
            const Theme *th = theme_by_name(v);
            if (th)
                ed->theme = th;
        } else if (strcmp(k, "relnum") == 0) {
            ed->opts.relnum = atoi(v) != 0;
        } else if (strcmp(k, "nonum") == 0) {
            ed->opts.nonum = atoi(v) != 0;
        } else if (strcmp(k, "tab_width") == 0) {
            int tw = atoi(v);
            if (tw >= 1 && tw <= 16)
                ed->opts.tab_width = tw;
        } else if (strcmp(k, "use_tabs") == 0) {
            ed->opts.use_tabs = atoi(v) != 0;
        } else if (strcmp(k, "wrap") == 0) {
            int w = atoi(v);
            ed->opts.wrap = w < 0 ? -1 : w > 0 ? 1 : 0;
        }
    }
    fclose(f);
}

int settings_save(const SoapEditor *ed)
{
    if (!ed->painter)
        return 0; /* unit tests do not write user config */
    char path[1024];
    if (settings_path(path, sizeof path) < 0)
        return -1;
    mkdir_parent(path);
    FILE *f = fopen(path, "w");
    if (!f)
        return -1;
    fprintf(f, "theme = %s\n", ed->theme ? ed->theme->name : "tokyo");
    fprintf(f, "relnum = %d\n", ed->opts.relnum);
    fprintf(f, "nonum = %d\n", ed->opts.nonum);
    fprintf(f, "tab_width = %d\n", ed->opts.tab_width);
    fprintf(f, "use_tabs = %d\n", ed->opts.use_tabs);
    fprintf(f, "wrap = %d\n", ed->opts.wrap);
    return fclose(f) == 0 ? 0 : -1;
}

int cmd_theme(SoapEditor *ed, const CmdArgs *a)
{
    char name[64];
    size_t n = 0;
    const char *p = a->args;
    while (*p && !isspace((unsigned char)*p) && n + 1 < sizeof name)
        name[n++] = *p++;
    name[n] = '\0';
    if (!n) {
        char list[256] = "Themes:";
        size_t off = strlen(list);
        for (size_t i = 0;; i++) {
            const Theme *t = theme_at(i);
            if (!t)
                break;
            int active = ed->theme && strcmp(ed->theme->name, t->name) == 0;
            off += (size_t)snprintf(list + off, sizeof list - off, " %s%s",
                                    active ? "*" : "", t->name);
        }
        editor_msg(ed, "%s  (:theme <name>)", list);
        return 0;
    }
    const Theme *th = theme_by_name(name);
    if (!th) {
        editor_error(ed, "Unknown theme: %s  (try :theme to list)", name);
        return -1;
    }
    ed->theme = th;
    settings_save(ed);
    editor_msg(ed, "Theme: %s", th->name);
    return 0;
}

int cmd_set(SoapEditor *ed, const CmdArgs *a)
{
    char opt[64];
    size_t n = 0;
    const char *p = a->args;
    while (*p && !isspace((unsigned char)*p) && n + 1 < sizeof opt)
        opt[n++] = *p++;
    opt[n] = '\0';
    Buffer *b = editor_buf(ed);
    if (!n) {
        editor_msg(ed, "%s %s wrap=%s ts=%d %s",
                   ed->opts.nonum ? "nonu" : "nu",
                   ed->opts.relnum ? "rnu" : "nornu",
                   ed->opts.wrap > 0 ? "on" : ed->opts.wrap < 0 ? "off" : "auto",
                   b && b->tab_width ? b->tab_width : ed->opts.tab_width,
                   (b ? b->use_tabs : ed->opts.use_tabs) ? "noet(tabs)" : "et(spaces)");
        return 0;
    }
    if (strcmp(opt, "rnu") == 0 || strcmp(opt, "relativenumber") == 0) {
        ed->opts.relnum = 1;
        ed->opts.nonum = 0;
    } else if (strcmp(opt, "nornu") == 0 || strcmp(opt, "norelativenumber") == 0) {
        ed->opts.relnum = 0;
    } else if (strcmp(opt, "nu") == 0 || strcmp(opt, "number") == 0) {
        ed->opts.nonum = 0;
    } else if (strcmp(opt, "nonu") == 0 || strcmp(opt, "nonumber") == 0) {
        ed->opts.nonum = 1;
    } else if (strcmp(opt, "wrap") == 0) {
        if (b)
            b->wrap_mode = 1;
        else
            ed->opts.wrap = 1;
    } else if (strcmp(opt, "nowrap") == 0) {
        if (b)
            b->wrap_mode = -1;
        else
            ed->opts.wrap = -1;
    } else if (strcmp(opt, "et") == 0 || strcmp(opt, "expandtab") == 0) {
        ed->opts.use_tabs = 0;
        if (b)
            b->use_tabs = 0;
    } else if (strcmp(opt, "noet") == 0 || strcmp(opt, "noexpandtab") == 0) {
        ed->opts.use_tabs = 1;
        if (b)
            b->use_tabs = 1;
    } else if (strncmp(opt, "ts=", 3) == 0 || strncmp(opt, "tabstop=", 8) == 0) {
        const char *val = strchr(opt, '=') + 1;
        int tw = atoi(val);
        if (tw < 1 || tw > 16) {
            editor_error(ed, "tabstop must be between 1 and 16");
            return -1;
        }
        ed->opts.tab_width = tw;
        if (b)
            b->tab_width = tw;
    } else {
        editor_error(ed, "Unknown option: %s  (nu/nonu rnu/nornu wrap/nowrap ts=N et/noet)", opt);
        return -1;
    }
    settings_save(ed);
    editor_msg(ed, "Set %s", opt);
    return 0;
}
