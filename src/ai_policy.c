/* ai_policy.c — which paths the AI may see and which commands it may run. See
 * ai_policy.h. */
#include "ai_policy.h"

#include <string.h>

#include "runner.h"

/* Files that usually hold secrets. Same syntax as .gitignore. */
static const char secrets[] = ".env*\n*.pem\n*.key\nid_*\n.netrc\n";

int ai_rules_init(AiRules *r)
{
    *r = (AiRules){ 0 };
    return ai_ignore_add(&r->built_in, "", "built in", secrets, strlen(secrets));
}

void ai_rules_free(AiRules *r)
{
    ai_ignore_free(&r->built_in);
    ai_ignore_free(&r->git);
    ai_ignore_free(&r->ai);
}

const char *ai_policy_spelling(const char *path, size_t len)
{
    if (len == 0)
        return "the path is empty";
    if (len >= AI_PATH_MAX)
        return "the path is too long";
    if (path[0] == '/')
        return "use a path relative to the project, not an absolute one";
    for (size_t i = 0; i < len; i++)
        if ((unsigned char)path[i] < 32 || path[i] == 127)
            return "the path has a control character in it";
    for (size_t i = 0; i < len;) {
        const char *slash = memchr(path + i, '/', len - i);
        size_t end = slash ? (size_t)(slash - path) : len;
        if (end - i == 2 && path[i] == '.' && path[i + 1] == '.')
            return "\"..\" is not allowed: use a path from the project's folder";
        i = end + 1;
    }
    return NULL;
}

const char *ai_policy_inside(const char *root, const char *full)
{
    size_t n = strlen(root);
    while (n && root[n - 1] == '/') /* "/" itself */
        n--;
    if (strncmp(root, full, n) != 0 || (full[n] && full[n] != '/'))
        return NULL;
    return full[n] ? full + n + 1 : full + n;
}

AiVerdict ai_policy_entry(const AiRules *r, const char *path, size_t len, int is_dir)
{
    size_t name = len;
    while (name && path[name - 1] != '/')
        name--;
    if (len - name == 4 && memcmp(path + name, ".git", 4) == 0)
        return (AiVerdict){ .blocked = 1 }; /* its config can hold a password */
    const AiIgnoreRule *secret = ai_ignore_match(&r->built_in, path, len, is_dir);
    const AiIgnoreRule *rule = ai_ignore_match(&r->ai, path, len, is_dir);
    if (!rule) /* before .gitignore: a ! there only means "commit it" */
        rule = secret;
    if (!rule)
        rule = ai_ignore_match(&r->git, path, len, is_dir);
    AiVerdict v = { .blocked = rule && !rule->negate, .rule = rule };
    v.secret = !v.blocked && secret != NULL;
    return v;
}

AiVerdict ai_policy_path(const AiRules *r, const char *path, size_t from, int is_dir)
{
    size_t len = strlen(path);
    int secret = 0;
    for (size_t i = from; i < len;) {
        const char *slash = strchr(path + i, '/');
        size_t end = slash ? (size_t)(slash - path) : len;
        AiVerdict v = ai_policy_entry(r, path, end, end < len || is_dir);
        if (v.blocked)
            return v;
        secret |= v.secret;
        i = end + 1;
    }
    return (AiVerdict){ .secret = secret };
}

void ai_policy_why(const AiVerdict *v, AiStrBuf *out)
{
    if (!v->rule) {
        ai_strbuf_puts(out, "blocked: .git is never read");
        return;
    }
    ai_strbuf_puts(out, "blocked by ");
    ai_strbuf_add_line(out, v->rule->line, strlen(v->rule->line), 60);
    ai_strbuf_printf(out, v->rule->file[0] == '.' ? " in %s%s" : " (%s%s)", v->rule->base,
                     v->rule->file);
}

/* ---- commands --------------------------------------------------------------------------- */

/* Characters that change or hide what the user sees in the approval bar. */
static int is_hidden(unsigned long cp)
{
    static const struct {
        unsigned long from, to;
    } list[] = {
        { 0x80, 0x9F }, { 0xAD, 0xAD }, { 0x61C, 0x61C }, { 0x115F, 0x1160 },
        { 0x180B, 0x180F }, { 0x200B, 0x200F }, { 0x2028, 0x202E }, { 0x2060, 0x206F },
        { 0x3164, 0x3164 }, { 0xFE00, 0xFE0F }, { 0xFEFF, 0xFEFF }, { 0xFFA0, 0xFFA0 },
        { 0xFFF9, 0xFFFB }, { 0xE0000, 0xE0FFF },
    };
    for (size_t i = 0; i < sizeof list / sizeof list[0]; i++)
        if (cp >= list[i].from && cp <= list[i].to)
            return 1;
    return 0;
}

/* Asked about the raw text, so quotes and backslashes make no difference. */
static const char *bad_command(const char *s, size_t len)
{
    for (size_t i = 0; i < len;) {
        unsigned char c = (unsigned char)s[i];
        unsigned long cp;
        if (c == '\n' || c == '\r')
            return "a command is one line, without line breaks";
        if (c < 32 || c == 127)
            return "the command has a control character in it";
        if (strchr(";|&<>`", c) || (c == '$' && i + 1 < len && s[i + 1] == '('))
            return "there is no shell: ; | & < > ` and $( are refused, also in quotes. "
                   "Run one program, with plain arguments";
        size_t n = ai_utf8_decode(s + i, len - i, &cp);
        if (!n || is_hidden(cp))
            return "the command has a character that cannot be shown";
        i += n;
    }
    return NULL;
}

int ai_policy_split(const char *cmd, size_t len, char ***argv, const char **why)
{
    char line[AI_CMD_MAX + 1];
    *argv = NULL;
    *why = len > AI_CMD_MAX ? "the command is too long" : bad_command(cmd, len);
    if (*why)
        return -1;
    memcpy(line, cmd, len);
    line[len] = '\0';
    if (runner_split_args(line, argv, NULL) < 0) {
        *why = "a quote is not closed";
        return -1;
    }
    if ((*argv)[0] && (*argv)[0][0])
        return 0;
    runner_free_args(*argv);
    *argv = NULL;
    *why = "the command is empty";
    return -1;
}

/* "/etc", "~/x", "a/../../x", and the same after = : or , as in --file=/etc/x */
static int points_outside(const char *arg)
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

/* -o file, --output=file: git diff and many others then write a file. */
static int writes_file(const char *arg)
{
    return strncmp(arg, "-o", 2) == 0 || strncmp(arg, "--ou", 4) == 0;
}

AiExec ai_policy_exec(const AiConfig *c, const char *const *argv, int plan)
{
    AiTier tier = argv[0] ? ai_config_tier(c, argv) : AI_TIER_DENY;
    if (tier == AI_TIER_DENY)
        return (AiExec){ AI_TIER_DENY, "the user's settings do not allow this command" };
    if (plan && (tier != AI_TIER_ALLOW || !ai_config_in_plan(c, argv)))
        return (AiExec){ AI_TIER_DENY, "the user's settings do not allow it in PLAN mode" };
    if (tier == AI_TIER_ASK)
        return (AiExec){ AI_TIER_ASK, "listed under ask" };
    for (size_t i = 1; argv[i]; i++) {
        if (points_outside(argv[i]))
            return (AiExec){ AI_TIER_ASK, "points outside the project" };
        if (writes_file(argv[i]))
            return (AiExec){ AI_TIER_ASK, "may write a file" };
    }
    return (AiExec){ AI_TIER_ALLOW, NULL };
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
