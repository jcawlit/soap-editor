/* render_sidebar.c — the sidebar: the file tree with git's marks, or the
 * list of git changes. (render.c draws everything else.) */
#include <stdio.h>
#include <string.h>

#include "editor.h"
#include "editor_git.h"
#include "render.h"

static int columns(const char *s)
{
    int n = 0;
    for (; *s; s++)
        n += !utf8_cont(*s);
    return n;
}

static const char *mark_color(const Theme *th, GitMark m)
{
    switch (m) {
    case GIT_STAGED:    return th->git_staged;
    case GIT_UNTRACKED: return th->git_untracked;
    case GIT_MODIFIED:  return th->git_modified;
    case GIT_CONFLICT:  return th->git_conflict;
    default:            return th->git_ignored;
    }
}

/* " soap/       main ↑1 ●3 ": when it gets tight, the counts stay whole, the
 * folder keeps 7 columns and the branch name is cut. */
static void draw_title(const SoapEditor *ed, ABuf *ab, int w)
{
    const GitPanel *g = &ed->git;
    char name[96], counts[64] = "";
    size_t n = 0;
    snprintf(name, sizeof name, " %s%s",
             g->show_changes ? "changes" : ed->tree.root.name ? ed->tree.root.name : "",
             g->show_changes ? "" : "/");
    if (g->ok && g->st.ahead)
        n += (size_t)snprintf(counts + n, sizeof counts - n, " ↑%d", g->st.ahead);
    if (g->ok && g->st.behind)
        n += (size_t)snprintf(counts + n, sizeof counts - n, " ↓%d", g->st.behind);
    if (g->ok && g->st.changes.n)
        snprintf(counts + n, sizeof counts - n, " ●%zu", g->st.changes.n);
    int room = w - columns(counts) - 1; /* for name, a space and branch */
    int name_w = columns(name), branch_w = g->ok ? columns(g->st.branch) + 1 : 0;
    if (name_w + branch_w > room) {
        int least = name_w < 8 ? name_w : 8;
        name_w = room - branch_w > least ? room - branch_w : least;
        branch_w = room - name_w > 0 ? room - name_w : 0;
    }
    ab_puts(ab, editor_sidebar_focused(ed) ? ed->theme->tab_active : ed->theme->sidebar_title);
    int used = ab_put_clipped(ab, name, name_w < w ? name_w : w);
    ab_pad(ab, room - branch_w - used);
    used = room - branch_w > used ? room - branch_w : used;
    if (branch_w > 1) {
        ab_puts(ab, " ");
        used += 1 + ab_put_clipped(ab, g->st.branch, branch_w - 1);
    }
    used += ab_put_clipped(ab, counts, w - used);
    ab_pad(ab, w - used);
}

/* A folder shows ● when something inside changed; a file shows a letter. */
static void draw_tree_row(const SoapEditor *ed, ABuf *ab, size_t idx, int w, const char *active)
{
    const Theme *th = ed->theme;
    const Tree *t = &ed->tree;
    const TreeNode *n = t->visible[idx];
    int is_active = !n->is_dir && active && strcmp(n->path, active) == 0;
    int selected = idx == t->sel && editor_sidebar_focused(ed);
    GitMark m = git_panel_mark(ed, n->path, n->is_dir);
    static const char *const letter[] = { "", "", "S", "?", "M", "U" }; /* by GitMark */
    const char *sign = n->is_dir && m > GIT_IGNORED ? "●" : letter[m];
    const char *color = selected           ? th->tree_sel
                        : is_active        ? th->tree_active
                        : m == GIT_IGNORED ? th->git_ignored
                        : n->is_dir        ? th->tree_dir
                                           : th->tree_file;
    const char *icon = n->is_dir ? (n->expanded ? "▾ " : "▸ ") : is_active ? "● " : "  ";
    int indent = 1 + 2 * n->depth, names = *sign && w > 6 ? w - 3 : w;
    if (indent > names)
        indent = names;
    ab_puts(ab, color);
    ab_pad(ab, indent);
    int used = indent + ab_put_clipped(ab, icon, names - indent);
    used += ab_put_clipped(ab, n->name, names - used);
    if (n->is_dir)
        used += ab_put_clipped(ab, "/", names - used);
    ab_pad(ab, names - used);
    if (names < w) { /* " M " */
        ab_puts(ab, " ");
        ab_puts(ab, selected ? color : mark_color(th, m));
        ab_puts(ab, sign);
        ab_puts(ab, color);
        ab_puts(ab, " ");
    }
}

/* " MM src/main.c": git's two letters (staged, not staged) and the path; a
 * long path loses its start, not the file name. */
static void draw_change_row(const SoapEditor *ed, ABuf *ab, size_t idx, int w,
                            const char *active)
{
    const Theme *th = ed->theme;
    const GitEntry *e = &ed->git.st.changes.items[idx];
    const char *top = ed->git.top, *path = e->path;
    int selected = idx == ed->git.sel && editor_sidebar_focused(ed);
    size_t tn = strlen(top);
    int is_active = active && strncmp(active, top, tn) == 0 && active[tn] == '/' &&
                    strcmp(active + tn + 1, path) == 0;
    GitMark m = git_entry_mark(e);
    const char *color = selected ? th->tree_sel : is_active ? th->tree_active : th->tree_file;
    char x[2] = { e->x == '.' ? ' ' : e->x, '\0' }, y[2] = { e->y == '.' ? ' ' : e->y, '\0' };

    ab_puts(ab, color);
    ab_puts(ab, " ");
    ab_puts(ab, selected ? color : mark_color(th, m > GIT_STAGED && m != GIT_MODIFIED
                                                      ? m : GIT_STAGED));
    ab_puts(ab, x);
    ab_puts(ab, selected ? color : mark_color(th, m == GIT_STAGED ? GIT_MODIFIED : m));
    ab_puts(ab, y);
    ab_puts(ab, color);
    ab_puts(ab, " ");
    int used = 4, cut = columns(path) - (w - used);
    if (cut > 0) {
        used += ab_put_clipped(ab, "…", w - used);
        for (cut++; cut > 0 && *path; cut--)
            do
                path++;
            while (utf8_cont(*path));
    }
    used += ab_put_clipped(ab, path, w - used);
    ab_pad(ab, w - used);
}

void render_sidebar_row(const SoapEditor *ed, ABuf *ab, int r, int w, const char *active)
{
    const GitPanel *g = &ed->git;
    if (r == 0) {
        draw_title(ed, ab, w);
        return;
    }
    size_t idx = (g->show_changes ? g->scroll : ed->tree.scroll) + (size_t)(r - 1);
    if (g->show_changes && idx < g->st.changes.n)
        draw_change_row(ed, ab, idx, w, active);
    else if (!g->show_changes && idx < ed->tree.nvisible)
        draw_tree_row(ed, ab, idx, w, active);
    else if (g->show_changes && r == 1)
        ab_put_field(ab, ed->theme->git_ignored, g->ok ? " no changes" : " git status failed", w);
    else
        ab_put_field(ab, ed->theme->sidebar, "", w);
}
