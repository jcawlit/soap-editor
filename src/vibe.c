/* vibe.c — the :vibe Agent Cockpit: clean 2-pane layout, live Spotlight for
 * files/docs touched by the agent, and gs/gS to send context to the agent. */
#include "vibe.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "actions.h"
#include "ai_strbuf.h"
#include "commands.h"
#include "editor.h"
#include "editor_find.h"
#include "editor_paths.h"
#include "editor_root.h"
#include "editor_term.h"
#include "keymap.h"
#include "syntax.h"
#include "turn.h"

#define AGENT_WIDTH 108 /* clean 2-pane split: ~54% agent, ~46% live spotlight */
#define SIDE_WIDTH 92
#define NARROW 96       /* columns; below this the agent starts zoomed */

/* ---- live spotlight (docs + git-changed files) ----------------------------------------- */

int doc_name(const char *path)
{
    const char *dot = strrchr(path, '.');
    return dot && (strcmp(dot, ".md") == 0 || strcmp(dot, ".markdown") == 0);
}

long long doc_changed(const char *path)
{
    struct stat st;
    if (stat(path, &st) < 0 || !S_ISREG(st.st_mode))
        return 0;
    return (long long)st.st_mtim.tv_sec * 1000000000 + st.st_mtim.tv_nsec;
}

/* The doc changed last: at the top of the project, or in docs/ or doc/. */
static long long newest_doc(const char *root, char *out, size_t cap)
{
    static const char *const places[] = { "", "/docs", "/doc" };
    long long best = 0;
    for (size_t i = 0; i < sizeof places / sizeof *places; i++) {
        char dir[4096], path[4400];
        if (snprintf(dir, sizeof dir, "%s%s", root, places[i]) >= (int)sizeof dir)
            continue;
        DIR *d = opendir(dir);
        for (struct dirent *e; d && (e = readdir(d));) {
            if (e->d_name[0] == '.' || !doc_name(e->d_name) ||
                snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= (int)sizeof path)
                continue;
            long long t = doc_changed(path);
            if (t > best && strlen(path) < cap) {
                best = t;
                snprintf(out, cap, "%s", path);
            }
        }
        if (d)
            closedir(d);
    }
    return best;
}

/* Also check files git reports as modified/untracked in this repo. */
static long long newest_changed(const SoapEditor *ed, const char *root, char *out, size_t cap)
{
    long long best = newest_doc(root, out, cap);
    if (!ed->git.ok || !ed->git.top)
        return best;
    for (size_t i = 0; i < ed->git.st.changes.n; i++) {
        const GitEntry *c = &ed->git.st.changes.items[i];
        char path[4400];
        if (snprintf(path, sizeof path, "%s/%s", ed->git.top, c->path) >= (int)sizeof path)
            continue;
        long long t = doc_changed(path);
        if (t > best && strlen(path) < cap) {
            best = t;
            snprintf(out, cap, "%s", path);
        }
    }
    return best;
}

/* The spotlight window's index in w; SIZE_MAX if it was closed or shows something else. */
static size_t docs_window(const Workspace *w)
{
    for (size_t i = 0; w && w->docs && i < w->npanes; i++) {
        const View *v = &w->panes[i].view;
        if (w->panes[i].id == w->docs)
            return view_empty(v) || (v->buf && v->buf->kind == BUF_FILE) ? i : SIZE_MAX;
    }
    return SIZE_MAX;
}

/* Show `path` in window `at`; the focus stays where it is. */
static int show_doc(SoapEditor *ed, size_t at, const char *path)
{
    size_t from = layout_ws(&ed->layout)->active;
    layout_focus_pane(&ed->layout, at);
    int rc = layout_open(&ed->layout, path);
    Buffer *b = layout_buf(&ed->layout);
    if (rc == 0 && !b->syntax)
        b->syntax = syntax_for_path(b->path);
    layout_focus_pane(&ed->layout, from);
    return rc;
}

int vibe_tick(SoapEditor *ed)
{
    Workspace *w = layout_ws(&ed->layout);
    size_t at = docs_window(w);
    const char *root = editor_root(ed);
    char path[4400], key[32];
    if (at == SIZE_MAX || !root || (ed->mode != MODE_TERM && ed->mode != MODE_NORMAL))
        return 0; /* you are typing or selecting: the next look shows it */
    long long newest = newest_changed(ed, root, path, sizeof path);
    if (newest <= w->docs_seen)
        return 0;
    const Buffer *b = w->panes[at].view.buf;
    int same = b && doc_changed(b->path) > w->docs_seen; /* it is reread where it is */
    w->docs_seen = newest;
    if (same)
        return 0;
    int reading = w->active == at || (b && b->dirty);
    if (!reading && show_doc(ed, at, path) < 0)
        return 0;
    if (!ed->msg[0])
        editor_msg(ed, "%s was written%s%s", editor_display_path(ed, path),
                   keymap_label(ed, KM_NORMAL, "docs", key, sizeof key) < 0 ? "" : "  ·  docs: ",
                   keymap_label(ed, KM_NORMAL, "docs", key, sizeof key) < 0 ? "" : key);
    return 1;
}

void act_docs(SoapEditor *ed) { find_open_docs(ed); }

void vibe_focus_docs(SoapEditor *ed)
{
    Workspace *w = layout_ws(&ed->layout);
    size_t at = docs_window(w);
    if (at == SIZE_MAX || at == w->active)
        return;
    w->zoom = 0;
    layout_focus_pane(&ed->layout, at);
}

/* ---- gs / gS: send file:line or code snippet straight to the agent pane ---------------- */

/* Find the live terminal pane in this workspace to send context to. */
static TermPane *find_agent_term(const SoapEditor *ed, size_t *out_idx)
{
    const Workspace *w = layout_ws(&ed->layout);
    if (!w)
        return NULL;
    for (size_t i = 0; i < w->npanes; i++) {
        TermPane *tp = w->panes[i].view.term;
        if (tp && !tp->exited && i != w->active) {
            if (out_idx)
                *out_idx = i;
            return tp;
        }
    }
    return NULL;
}

static void send_context(SoapEditor *ed, int with_snippet)
{
    TermPane *tp = find_agent_term(ed, NULL);
    if (!tp) {
        editor_error(ed, "No live terminal/agent window in this workspace (try :vibe or Ctrl+t)");
        return;
    }
    const Buffer *b = editor_buf(ed);
    if (!b || b->nlines == 0) {
        editor_error(ed, "Nothing to send from this window");
        return;
    }
    AiStrBuf out = { 0 };
    char label[256];
    if (b->kind == BUF_OUTPUT) {
        const Line *l = buffer_line(b, b->cur.row);
        ai_strbuf_add(&out, l->s, l->len);
        ai_strbuf_puts(&out, " ");
        snprintf(label, sizeof label, "line %zu", b->cur.row + 1);
    } else {
        const char *rel = editor_display_path(ed, b->path);
        Pos s = b->cur, e = b->cur;
        int visual = ed->mode == MODE_VISUAL || ed->mode == MODE_VLINE;
        if (visual)
            editor_visual_bounds(ed, &s, &e);
        if (s.row == e.row) {
            ai_strbuf_printf(&out, "@%s:%zu ", rel, s.row + 1);
            snprintf(label, sizeof label, "@%s:%zu", rel, s.row + 1);
        } else {
            ai_strbuf_printf(&out, "@%s:L%zu-L%zu ", rel, s.row + 1, e.row + 1);
            snprintf(label, sizeof label, "@%s:L%zu-L%zu", rel, s.row + 1, e.row + 1);
        }
        if (with_snippet) {
            const char *lang = b->syntax ? b->syntax->name : "";
            ai_strbuf_printf(&out, "\n```%s\n", lang);
            for (size_t r = s.row; r <= e.row && r < b->nlines; r++) {
                ai_strbuf_add(&out, b->lines[r].s, b->lines[r].len);
                ai_strbuf_puts(&out, "\n");
            }
            ai_strbuf_puts(&out, "```\n");
        }
        if (visual)
            editor_set_mode(ed, MODE_NORMAL);
    }
    int rc = termpane_paste(tp, ai_strbuf_str(&out), out.len);
    ai_strbuf_free(&out);
    if (rc < 0) {
        editor_error(ed, "Failed sending to %s", tp->name[0] ? tp->name : "terminal");
        return;
    }
    char who[64];
    termpane_title(tp, who, sizeof who);
    editor_msg(ed, "Sent %s → %s", label, who);
}

void act_send_to_agent(SoapEditor *ed) { send_context(ed, 0); }
void act_send_snippet(SoapEditor *ed)  { send_context(ed, 1); }

/* Alt+g: toggle focus between the workspace's agent terminal and your code pane. */
void act_agent_toggle(SoapEditor *ed)
{
    Workspace *w = layout_ws(&ed->layout);
    if (!w || w->npanes < 2) {
        editor_msg(ed, "Open a terminal (Ctrl+t) or :vibe to toggle with an agent");
        return;
    }
    size_t target = SIZE_MAX;
    if (w->panes[w->active].view.term) {
        /* Currently on terminal -> jump to spotlight or first non-terminal pane. */
        target = docs_window(w);
        if (target == SIZE_MAX || target == w->active) {
            for (size_t i = 0; i < w->npanes; i++)
                if (i != w->active && !w->panes[i].view.term) {
                    target = i;
                    break;
                }
        }
        if (target == SIZE_MAX)
            target = (w->active + 1) % w->npanes;
        focus_leave(ed);
        w->zoom = 0;
        layout_focus_pane(&ed->layout, target);
        focus_track(ed);
        focus_arrive(ed);
    } else if (find_agent_term(ed, &target)) {
        focus_leave(ed);
        w->zoom = 0;
        layout_focus_pane(&ed->layout, target);
        focus_track(ed);
        editor_set_mode(ed, MODE_TERM);
    } else {
        editor_msg(ed, "No live terminal in this workspace");
    }
}

/* ---- :vibe ----------------------------------------------------------------------------- */

static int installed(const char *name)
{
    const char *p = getenv("PATH");
    while (p && *p) {
        char full[4096];
        size_t n = strcspn(p, ":");
        if (n && snprintf(full, sizeof full, "%.*s/%s", (int)n, p, name) < (int)sizeof full &&
            access(full, X_OK) == 0)
            return 1;
        p += n + (p[n] == ':');
    }
    return 0;
}

static const char *default_agent(void)
{
    const char *name = getenv("SOAP_AGENT");
    if (name && *name)
        return name;
    for (size_t i = 0; (name = turn_agent(i)); i++)
        if (installed(name))
            return name;
    return "";
}

static int names_agent(const char *word)
{
    const char *name = getenv("SOAP_AGENT");
    if (name && strcmp(name, word) == 0)
        return 1;
    for (size_t i = 0; (name = turn_agent(i)); i++)
        if (strcmp(name, word) == 0)
            return 1;
    return 0;
}

static int split_folder(SoapEditor *ed, const char *args, char *dir, size_t cap, const char **run)
{
    char word[SOAP_PROMPT_MAX];
    struct stat st;
    size_t first = strcspn(args, " ");
    *run = args;
    for (size_t n = strlen(args); n > 0; n--) {
        if ((args[n] && args[n] != ' ') || args[n - 1] == ' ')
            continue;
        snprintf(word, sizeof word, "%.*s", (int)n, args);
        if (names_agent(word))
            break;
        if (path_resolve(ed, word, PATH_EXISTING, dir, cap) < 0)
            return -1;
        if (stat(dir, &st) == 0 && S_ISDIR(st.st_mode)) {
            *run = args + n + strspn(args + n, " ");
            return 0;
        }
        if (n == first && (strchr("/.~", word[0]) || word[n - 1] == '/') && stat(dir, &st) < 0) {
            editor_error(ed, "No folder or program %s", word);
            return -1;
        }
    }
    dir[0] = '\0';
    return 0;
}

/* Clean 2-pane cockpit: agent on left, live code/doc spotlight on right. */
static int arrange(SoapEditor *ed, const char *root)
{
    Layout *L = &ed->layout;
    Workspace *w = layout_ws(L);
    char path[4400];
    if (editor_term_open_in(ed, TERM_AUTO, root) < 0 || layout_split(L, SPLIT_RIGHT) < 0)
        return -1;
    layout_pane(L)->id = w->docs = ++ed->win_ids;
    w->docs_seen = newest_changed(ed, root, path, sizeof path);
    if (w->docs_seen)
        show_doc(ed, w->active, path);
    w->width[0] = AGENT_WIDTH;
    w->width[1] = SIDE_WIDTH;
    layout_focus_pane(L, 0);
    ed->last_focus = editor_term(ed);
    editor_set_mode(ed, MODE_TERM);
    return 0;
}

/* :vibe [DIR] [program [args]] */
int cmd_vibe(SoapEditor *ed, const CmdArgs *a)
{
    Layout *L = &ed->layout;
    const Workspace *now = layout_ws(L);
    const char *run;
    char line[SOAP_PROMPT_MAX + 2], root[4096], dir[4096];
    if (split_folder(ed, a->args, dir, sizeof dir, &run) < 0)
        return -1;
    if (!*run)
        run = default_agent();
    int fresh = now->npanes == 1 && view_empty(&now->panes[0].view);
    if (!fresh && layout_tabnew(L) < 0) {
        editor_error(ed, "%d workspaces is the most: close one with :ws close",
                     LAYOUT_MAX_WORKSPACES);
        return -1;
    }
    Workspace *w = layout_ws(L);
    if (dir[0] && editor_root_set(ed, dir) < 0)
        return -1;
    snprintf(root, sizeof root, "%s", editor_root(ed) ? editor_root(ed) : ".");
    const char *base = strrchr(root, '/');
    if (!w->name[0])
        snprintf(w->name, sizeof w->name, "%.*s", LAYOUT_NAME_MAX - 1,
                 dir[0] && base && base[1] ? base + 1 : "vibe");
    ed->sidebar_visible = 0;
    if (arrange(ed, root) < 0)
        return -1;
    w->zoom = ed->screen_cols < NARROW;
    if (!*run) {
        editor_msg(ed, "No agent found: start yours here, or :vibe PROGRAM");
        return 0;
    }
    const char *slash = strrchr(run, '/');
    const char *name = slash && slash < run + strcspn(run, " ") ? slash + 1 : run;
    TermPane *tp = editor_term(ed);
    snprintf(tp->name, sizeof tp->name, "%.*s", (int)strcspn(name, " "), name);
    int n = snprintf(line, sizeof line, "%s\n", run);
    if (n < 0 || (size_t)n >= sizeof line ||
        termpane_paste(tp, line, (size_t)n) < 0) {
        editor_error(ed, "Cannot start %s", run);
        return -1;
    }
    editor_msg(ed, "Alt+g: toggle agent/code  ·  gs: send @file:line  ·  Alt+r: review diffs  ·  Ctrl+t: shell");
    return 0;
}
