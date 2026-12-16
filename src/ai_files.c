/* ai_files.c — read and create AI mode's config files. The format itself is
 * in ai_config.c. */
#include "ai.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "editor.h"
#include "keymap.h"

int ai_config_path(char *out, size_t cap)
{
    const char *home = getenv("HOME");
    if (!home || !*home)
        return -1;
    return (size_t)snprintf(out, cap, "%s/.config/soap/ai.conf", home) < cap ? 0 : -1;
}

/* A regular file's text (malloc'd), or NULL with errno. A project's file may
 * be a link to anything: never open a device, which could block. */
static char *read_regular(const char *path)
{
    struct stat st;
    if (stat(path, &st) < 0)
        return NULL;
    if (!S_ISREG(st.st_mode)) {
        errno = EINVAL;
        return NULL;
    }
    return conf_read_text(path);
}

static int merge_project(SoapEditor *ed, const char *root, AiConfig *c)
{
    char path[4200];
    AiConfigError err;
    if ((size_t)snprintf(path, sizeof path, "%s/.soap-ai.conf", root) >= sizeof path) {
        editor_error(ed, "The project's path is too long");
        return -1;
    }
    char *text = read_regular(path); /* owned here */
    if (!text && errno == ENOENT)
        return 0;
    if (!text) {
        editor_error(ed, "Cannot read %s: %s", path, strerror(errno));
        return -1;
    }
    int rc = ai_config_merge_project(c, text, &err);
    free(text);
    if (rc < 0)
        editor_error(ed, "This project's .soap-ai.conf, line %d: %s", err.line, err.msg);
    return rc;
}

int ai_config_load(SoapEditor *ed, const char *root, AiConfig *c)
{
    char path[1024];
    AiConfigError err;
    if (ai_config_path(path, sizeof path) < 0) {
        editor_error(ed, "Cannot locate ai.conf: is $HOME set?");
        return -1;
    }
    char *text = read_regular(path); /* owned here */
    if (!text) {
        editor_error(ed, "Cannot read %s: %s", path, strerror(errno));
        return -1;
    }
    int rc = ai_config_parse(c, text, &err);
    free(text);
    if (rc < 0) {
        editor_error(ed, "ai.conf line %d: %s", err.line, err.msg);
        return -1;
    }
    if (!c->model[0]) {
        editor_error(ed, "No model chosen: set it in :e ~/.config/soap/ai.conf");
        return -1;
    }
    return merge_project(ed, root, c);
}

int ai_config_create(SoapEditor *ed, const char *path)
{
    const char *text = ai_config_template();
    size_t len = strlen(text);
    int fd = -1; /* only for the user: a proxy address may hold a password */
    if (conf_make_parent_dirs(path) == 0)
        fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0 && errno == EEXIST)
        return 0;
    int ok = fd >= 0 && write(fd, text, len) == (ssize_t)len;
    if (fd >= 0 && close(fd) < 0)
        ok = 0;
    if (ok)
        return 1;
    editor_error(ed, "Cannot write %s: %s", path, strerror(errno));
    return -1;
}
