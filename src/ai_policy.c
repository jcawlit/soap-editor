/* ai_policy.c — which paths the AI may see and which commands it may run. See
 * ai_policy.h. */
#include "ai_policy.h"

#include <string.h>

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
