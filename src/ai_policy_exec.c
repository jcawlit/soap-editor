/* ai_policy_exec.c — which command lines the AI may run, and which ask the
 * user first. See ai_policy.h. */
#include <string.h>

#include "ai_brief.h"
#include "ai_policy.h"

/* ---- what never runs without the user -------------------------------------------------- */

static int in(const char *const *list, const char *w)
{
    for (; *list; list++)
        if (!strcmp(*list, w))
            return 1;
    return 0;
}

static const char *base_name(const char *w)
{
    const char *slash = strrchr(w, '/');
    return slash ? slash + 1 : w;
}

/* The program a segment runs, past VAR=x and programs that run another one:
 * "env A=1 timeout 5 curl x" runs curl. Its index, or n if there is none. */
static size_t program(const char *const *w, size_t n)
{
    static const char *const wrappers[] = {
        "env", "xargs", "timeout", "nice", "nohup", "time", "command", "exec", "stdbuf",
        "ionice", "unbuffer", "watch", "setsid", "chrt", "taskset", NULL,
    };
    size_t i = 0;
    while (i < n && strchr(w[i], '=') && w[i][0] != '=')
        i++;
    while (i < n && in(wrappers, base_name(w[i]))) {
        for (i++; i < n && (w[i][0] == '-' || strchr(w[i], '=') ||
                            (w[i][0] >= '0' && w[i][0] <= '9')); i++)
            ;
    }
    return i;
}

static int has_word(const char *const *w, const char *word)
{
    for (; *w; w++)
        if (!strcmp(*w, word))
            return 1;
    return 0;
}

/* Why it asks whatever ai.conf and the Brief say, or NULL. */
static const char *hard(const char *const *w, size_t n)
{
    static const char *const network[] = {
        "curl", "wget", "ssh", "scp", "sftp", "rsync", "nc", "ncat", "netcat", "socat", "ftp",
        "telnet", "gh", "docker", "podman", NULL,
    };
    static const char *const privileged[] = { "sudo", "su", "doas", "pkexec", NULL };
    static const char *const packagers[] = { "npm", "cargo", "yarn", "pnpm", "twine", NULL };
    size_t p = program(w, n);
    if (p == n)
        return NULL;
    const char *prog = base_name(w[p]);
    if (in(network, prog))
        return "it reaches the network";
    if (in(privileged, prog))
        return "it asks for more privileges";
    if (!strcmp(prog, "git") && (has_word(w + p, "push") || has_word(w + p, "remote")))
        return "it talks to a remote";
    if (in(packagers, prog) && has_word(w + p, "publish"))
        return "it publishes";
    return NULL;
}

int ai_policy_outside(const char *arg)
{
    for (const char *p = arg; *p;) {
        size_t n = strcspn(p, "/=:,");
        int starts = p == arg || p[-1] != '/';
        if ((starts && (*p == '/' || *p == '~')) ||
            (n == 2 && p[0] == '.' && p[1] == '.'))
            return 1;
        p += n + (p[n] != '\0');
    }
    return 0;
}

int ai_policy_secret_name(const char *word)
{
    static const char *const secrets[] = { ".env*", "*.pem", "*.key", "id_*", ".netrc" };
    for (const char *p = word;; p++) { /* the word, or a part of it after = : or , */
        const char *end = p + strcspn(p, "=:,"), *name = end;
        while (name > p && name[-1] != '/')
            name--;
        for (size_t i = 0; end > name && i < sizeof secrets / sizeof secrets[0]; i++)
            if (ai_glob(secrets[i], strlen(secrets[i]), name, (size_t)(end - name)))
                return 1;
        if (!*end)
            return 0;
        p = end;
    }
}

/* A pattern sh expands: it could stand for a hidden file. */
static int pattern_hidden(const char *word)
{
    return word[0] == '.' || strstr(word, "/.") != NULL;
}

/* -o file, --output=file: git diff and many others then write a file. */
static int writes_file(const char *arg)
{
    return strncmp(arg, "-o", 2) == 0 || strncmp(arg, "--ou", 4) == 0;
}

/* ---- filters that only read ---------------------------------------------------------------- */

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
static int safe_filter(const char *const *w, int plan)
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

/* ---- one segment ------------------------------------------------------------------------------ */

/* Keep the strictest: deny, then ask for another reason, then ask for scope. */
static void worse(AiExec *e, AiTier tier, const char *why, int scopable)
{
    int rank_new = tier == AI_TIER_DENY ? 3 : tier == AI_TIER_ASK ? 2 - scopable : 0;
    int rank_old = e->tier == AI_TIER_DENY ? 3 : e->tier == AI_TIER_ASK ? 2 - e->scopable : 0;
    if (rank_new > rank_old)
        *e = (AiExec){ tier, why, scopable };
}

/* The word that is sed's script or awk's program: /re/p is no path. 0 = none. */
static size_t script_at(const char *const *w)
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

/* Paths in its words and redirections. */
static void paths(const AiShellSeg *g, int plan, AiExec *e)
{
    const char *const *words = (const char *const *)g->words;
    size_t script = safe_filter(words, plan) ? script_at(words) : 0; /* only if it just prints */
    for (size_t i = 0; i < g->nwords; i++) {
        const char *w = g->words[i];
        if (i && i == script)
            continue; /* printing_sed() and safe_awk() look at it */
        if (ai_policy_outside(w))
            worse(e, AI_TIER_ASK, "it points outside the project", 0);
        else if (ai_policy_secret_name(w))
            worse(e, AI_TIER_ASK, "it names a file that may hold secrets", 0);
        else if (g->globbed[i] && pattern_hidden(w))
            worse(e, AI_TIER_ASK, "a pattern in it may stand for hidden files", 0);
        else if (plan && i && writes_file(w))
            worse(e, AI_TIER_ASK, "it may write a file", 0);
    }
    for (size_t i = 0; i < g->nredirs; i++) {
        const AiShellRedir *d = &g->redirs[i];
        if (!d->target || !strcmp(d->target, "/dev/null"))
            continue;
        if (plan && d->writes)
            worse(e, AI_TIER_DENY, "in SCOPE mode commands only read: no > into a file", 0);
        else if (ai_policy_outside(d->target))
            worse(e, AI_TIER_ASK, d->writes ? "it writes outside the project"
                                            : "it reads from outside the project", 0);
        else if (ai_policy_secret_name(d->target))
            worse(e, AI_TIER_ASK, "it names a file that may hold secrets", 0);
    }
}

/* Is the program itself allowed here? */
static void allowed(const AiConfig *c, const AiBrief *b, const AiShellSeg *g, int primary,
                    int plan, AiExec *e)
{
    const char *const *w = (const char *const *)g->words;
    int listed;
    AiTier t = ai_config_listed(c, w, &listed);
    int filter = !primary && safe_filter(w, plan);
    if (t == AI_TIER_DENY && (listed || !filter)) {
        worse(e, AI_TIER_DENY, listed ? "the user's settings do not allow this command"
                                      : "the project's settings do not allow this command", 0);
    } else if (plan) {
        if (!filter && (!listed || t != AI_TIER_ALLOW || !ai_config_in_plan(c, w)))
            worse(e, AI_TIER_DENY, "the user's settings do not allow it in SCOPE mode", 0);
    } else if (t == AI_TIER_ASK && !filter) {
        worse(e, AI_TIER_ASK, "listed under ask", 0);
    } else if (!listed && !filter && !(b && ai_brief_may_run(b, w))) {
        int addable = !strchr(w[0], '/') && !strchr(w[0], '='); /* else [s] would add nothing */
        worse(e, AI_TIER_ASK, "it is not in the mission's run scope", addable);
    }
}

AiExec ai_policy_exec(const AiConfig *c, const AiBrief *brief, const AiShell *sh, int plan)
{
    AiExec e = { AI_TIER_ALLOW, NULL, 0 };
    if (sh->odd)
        worse(&e, plan ? AI_TIER_DENY : AI_TIER_ASK, plan ? "SCOPE mode runs no shell syntax "
              "but quotes, | && || ; and > /dev/null" : "it uses shell syntax soap cannot check", 0);
    for (size_t i = 0; i < sh->n; i++) {
        const AiShellSeg *g = &sh->segs[i];
        const char *why = hard((const char *const *)g->words, g->nwords);
        if (why)
            worse(&e, plan ? AI_TIER_DENY : AI_TIER_ASK, why, 0);
        allowed(c, brief, g, ai_shell_primary(sh, i), plan, &e);
        paths(g, plan, &e);
    }
    return e;
}

/* "cargo test": the program, and its subcommand if it is one that has some. */
static void entry(const char *const *w, AiStrBuf *out)
{
    static const char word[] = "abcdefghijklmnopqrstuvwxyz0123456789-_";
    static const char *const commanders[] = {
        "git", "go", "cargo", "npm", "yarn", "pnpm", "npx", "bun", "deno", "dotnet", "mvn",
        "gradle", "bundle", "rake", "poetry", "uv", "pip", "zig", "swift", "mix", "stack",
        "cabal", "dune", "opam", "composer", "flutter", "dart", NULL,
    };
    AiStrBuf one = { 0 }; /* freed below */
    ai_strbuf_puts(&one, w[0]);
    if (in(commanders, w[0]) && w[1] && w[1][0] != '-' && !w[1][strspn(w[1], word)])
        ai_strbuf_printf(&one, " %s", w[1]);
    if (!ai_strbuf_has_line(out, ai_strbuf_str(&one), one.len))
        ai_strbuf_printf(out, "%s\n", ai_strbuf_str(&one));
    out->oom |= one.oom;
    ai_strbuf_free(&one);
}

void ai_policy_scope(const AiConfig *c, const AiBrief *brief, const AiShell *sh, AiStrBuf *out)
{
    for (size_t i = 0; i < sh->n; i++) {
        const AiShellSeg *g = &sh->segs[i];
        AiExec e = { AI_TIER_ALLOW, NULL, 0 };
        allowed(c, brief, g, ai_shell_primary(sh, i), 0, &e);
        if (e.scopable && !strchr(g->words[0], '/') && !strchr(g->words[0], '='))
            entry((const char *const *)g->words, out);
    }
}

void ai_policy_show(const char *const *argv, AiStrBuf *out)
{
    static const char plain[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                "0123456789_-./=:,@%+";
    for (size_t i = 0; argv[i]; i++) {
        const char *w = argv[i];
        ai_strbuf_puts(out, i ? " " : "");
        if (*w && !w[strspn(w, plain)]) {
            ai_strbuf_puts(out, w);
            continue;
        }
        ai_strbuf_puts(out, "'");
        for (; *w; w++)
            ai_strbuf_add(out, *w == '\'' ? "'\\''" : w, *w == '\'' ? 4 : 1);
        ai_strbuf_puts(out, "'");
    }
}

void ai_policy_commands(const AiConfig *c, int plan, AiStrBuf *out)
{
    const char *sep = "";
    for (size_t i = 0; i < c->nrules; i++) {
        const AiRule *r = &c->rules[i];
        if (plan ? !r->plan : r->plan || r->project || r->tier == AI_TIER_DENY)
            continue;
        ai_strbuf_printf(out, "%s%s", sep, r->words);
        sep = ", ";
    }
}
