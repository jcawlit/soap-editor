/* clipboard.c — the system clipboard. See clipboard.h. */
#include "clipboard.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "runner.h"
#include "term.h"

#define OSC52_MAX (1u << 20) /* terminals drop much bigger ones anyway */

/* Run argv with `text` on its stdin, output thrown away. 0 if it exited 0. */
static int pipe_to(char *const argv[], const char *text, size_t len)
{
    int fd[2];
    if (pipe(fd) < 0)
        return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(fd[0]);
        close(fd[1]);
        return -1;
    }
    if (pid == 0) {
        int null = open("/dev/null", O_WRONLY);
        dup2(fd[0], STDIN_FILENO);
        if (null >= 0) {
            dup2(null, STDOUT_FILENO);
            dup2(null, STDERR_FILENO);
        }
        close(fd[0]);
        close(fd[1]);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(fd[0]);
    void (*old)(int) = signal(SIGPIPE, SIG_IGN); /* the tool may be missing */
    for (size_t off = 0; off < len;) {
        ssize_t w = write(fd[1], text + off, len - off);
        if (w <= 0)
            break;
        off += (size_t)w;
    }
    close(fd[1]);
    signal(SIGPIPE, old);
    int status;
    while (waitpid(pid, &status, 0) < 0)
        ;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : -1;
}

static int is_wsl(void)
{
    if (getenv("WSL_DISTRO_NAME"))
        return 1;
    FILE *f = fopen("/proc/version", "r");
    char line[256] = "";
    if (f) {
        if (!fgets(line, sizeof line, f))
            line[0] = '\0';
        fclose(f);
    }
    return strstr(line, "icrosoft") != NULL;
}

char *clipboard_osc52(const char *text, size_t len, size_t *out_len)
{
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (len > OSC52_MAX)
        return NULL;
    size_t cap = 8 + (len + 2) / 3 * 4 + 2;
    char *s = malloc(cap); /* the caller frees it */
    if (!s)
        return NULL;
    size_t n = (size_t)snprintf(s, cap, "\x1b]52;c;");
    for (size_t i = 0; i < len; i += 3) {
        unsigned v = (unsigned char)text[i] << 16;
        if (i + 1 < len)
            v |= (unsigned char)text[i + 1] << 8;
        if (i + 2 < len)
            v |= (unsigned char)text[i + 2];
        s[n++] = b64[(v >> 18) & 63];
        s[n++] = b64[(v >> 12) & 63];
        s[n++] = i + 1 < len ? b64[(v >> 6) & 63] : '=';
        s[n++] = i + 2 < len ? b64[v & 63] : '=';
    }
    s[n++] = '\a';
    s[n] = '\0';
    *out_len = n;
    return s;
}

int clipboard_copy(const char *text, size_t len)
{
    static char *const wl[] = { "wl-copy", NULL };
    static char *const xclip[] = { "xclip", "-selection", "clipboard", NULL };
    static char *const xsel[] = { "xsel", "--clipboard", "--input", NULL };
    static char *const clip[] = { "clip.exe", NULL };
    int ssh = getenv("SSH_TTY") != NULL || getenv("SSH_CONNECTION") != NULL;
    if (!ssh) {
        if (getenv("WAYLAND_DISPLAY") && pipe_to(wl, text, len) == 0)
            return CLIP_WAYLAND;
        if (getenv("DISPLAY") && pipe_to(xclip, text, len) == 0)
            return CLIP_XCLIP;
        if (getenv("DISPLAY") && pipe_to(xsel, text, len) == 0)
            return CLIP_XSEL;
        if (is_wsl() && pipe_to(clip, text, len) == 0)
            return CLIP_WRITE_ONLY;
    }
    size_t n;
    char *osc = clipboard_osc52(text, len, &n);
    int rc = osc ? term_write(osc, n) : -1;
    free(osc);
    return rc == 0 ? CLIP_WRITE_ONLY : -1;
}

/* The program that owns the clipboard may hang: do not wait for it for long. */
static int waited_enough(void *ctx) { return ++*(int *)ctx > 4; }

static int read_with(char *const argv[], char **text, size_t *len)
{
    int code, polls = 0;
    if (runner_capture(argv, NULL, NULL, waited_enough, &polls, text, len, &code) < 0)
        return -1;
    if (code == 0)
        return 0;
    free(*text);
    *text = NULL;
    return -1;
}

int clipboard_read(int tool, char **text, size_t *len)
{
    static char *const wl[] = { "wl-paste", "--no-newline", "--type", "text", NULL };
    static char *const xclip[] = { "xclip", "-selection", "clipboard", "-o", NULL };
    static char *const xsel[] = { "xsel", "--clipboard", "--output", NULL };
    int any = tool == CLIP_NONE;
    if ((any || tool == CLIP_WAYLAND) && getenv("WAYLAND_DISPLAY") && read_with(wl, text, len) == 0)
        return 0;
    if (!getenv("DISPLAY"))
        return -1;
    if ((any || tool == CLIP_XCLIP) && read_with(xclip, text, len) == 0)
        return 0;
    return (any || tool == CLIP_XSEL) ? read_with(xsel, text, len) : -1;
}
