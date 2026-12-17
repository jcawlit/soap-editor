/* ai_config.c — parse ai.conf and merge a project's file. See ai_config.h. */
#include "ai_config.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai_strbuf.h" /* AI_PRINTF */

static const char template_text[] =
    "# soap AI mode (:ai). Save with :w; it is read again for every message.\n"
    "# :wiki ai explains each setting.\n"
    "\n"
    "[provider]\n"
    "base_url    = https://openrouter.ai/api/v1   # any OpenAI-compatible server\n"
    "model       =                                # required: e.g. the name openrouter.ai shows\n"
    "api_key_env = OPENROUTER_API_KEY             # the variable holding the key; empty: no key\n"
    "max_tokens  = 8192                           # the longest answer\n"
    "tools       = true                           # false: for models that cannot use tools\n"
    "\n"
    "[exec]\n"
    "# Commands the AI may run: those that start with these words, without a shell.\n"
    "# deny beats ask, ask beats allow; what is not listed is refused.\n"
    "allow = git status, git diff, git log\n"
    "ask   = make                                 # you are asked each time\n"
    "deny  = git push\n"
    "plan  =                                      # of allow: also in PLAN mode\n"
    "\n"
    "[privacy]\n"
    "proxy_url     =                              # http://, https:// or socks5h://\n"
    "scrub_secrets = false                        # not available yet\n";

const char *ai_config_template(void) { return template_text; }

void ai_config_defaults(AiConfig *c)
{
    memset(c, 0, sizeof *c);
    snprintf(c->base_url, sizeof c->base_url, "https://openrouter.ai/api/v1");
    snprintf(c->api_key_env, sizeof c->api_key_env, "OPENROUTER_API_KEY");
    c->max_tokens = 8192;
    c->tools = 1;
}

/* ---- one setting -------------------------------------------------------------------- */

typedef struct {
    AiConfig *c;
    AiConfigError *err;
    int line;
    int project;
} Ctx;

static int fail(const Ctx *x, const char *fmt, ...) AI_PRINTF(2, 3);
static int fail(const Ctx *x, const char *fmt, ...)
{
    va_list ap;
    x->err->line = x->line;
    va_start(ap, fmt);
    vsnprintf(x->err->msg, sizeof x->err->msg, fmt, ap);
    va_end(ap);
    return -1;
}

static int copy(const Ctx *x, char *out, size_t cap, const char *v)
{
    return (size_t)snprintf(out, cap, "%s", v) < cap ? 0 : fail(x, "that value is too long");
}

static int starts(const char *s, const char *with) { return !strncmp(s, with, strlen(with)); }

static int set_base_url(const Ctx *x, const char *v)
{
    const char *host = starts(v, "https://") ? v + 8 : starts(v, "http://") ? v + 7 : NULL;
    if (!host || !*host || strpbrk(v, "@?# \t"))
        return fail(x, "base_url must look like https://host/path");
    if (copy(x, x->c->base_url, sizeof x->c->base_url, v) < 0)
        return -1;
    size_t n = strlen(x->c->base_url);
    while (n && x->c->base_url[n - 1] == '/')
        x->c->base_url[--n] = '\0';
    return 0;
}

static int set_model(const Ctx *x, const char *v)
{
    return copy(x, x->c->model, sizeof x->c->model, v);
}

/* People paste the key itself here: refuse it, and do not repeat it. */
static int set_key_env(const Ctx *x, const char *v)
{
    for (size_t i = 0; v[i]; i++)
        if (!isalnum((unsigned char)v[i]) && v[i] != '_')
            return fail(x, "api_key_env is the NAME of a variable, not the key itself");
    if (isdigit((unsigned char)v[0]))
        return fail(x, "api_key_env: a variable name cannot start with a digit");
    return copy(x, x->c->api_key_env, sizeof x->c->api_key_env, v);
}

static int set_max_tokens(const Ctx *x, const char *v)
{
    char *end;
    long n = strtol(v, &end, 10);
    if (!*v || *end || n < 1 || n > 10000000)
        return fail(x, "max_tokens must be a number above 0");
    x->c->max_tokens = n;
    return 0;
}

static int set_tools(const Ctx *x, const char *v)
{
    x->c->tools = strcmp(v, "true") == 0;
    return x->c->tools || strcmp(v, "false") == 0 ? 0 : fail(x, "tools must be true or false");
}

static int set_proxy(const Ctx *x, const char *v)
{
    if (*v && !starts(v, "http://") && !starts(v, "https://") && !starts(v, "socks5h://"))
        return fail(x, "proxy_url must start with http://, https:// or socks5h://");
    return copy(x, x->c->proxy_url, sizeof x->c->proxy_url, v);
}

static int set_scrub(const Ctx *x, const char *v)
{
    if (strcmp(v, "true") == 0)
        return fail(x, "scrub_secrets is not available yet: nothing would be removed");
    return strcmp(v, "false") == 0 ? 0 : fail(x, "scrub_secrets must be true or false");
}

/* "git status, make" -> a rule each, with single spaces between words. */
static int add_rules(const Ctx *x, const char *v, AiTier tier, int plan)
{
    while (*v) {
        AiRule r = { .tier = tier, .project = x->project, .plan = plan };
        size_t n = 0;
        for (; *v && *v != ','; v++) {
            int blank = isspace((unsigned char)*v);
            if (blank && (n == 0 || r.words[n - 1] == ' '))
                continue;
            if (n + 1 >= sizeof r.words)
                return fail(x, "a command in this list is too long");
            r.words[n++] = blank ? ' ' : *v;
        }
        while (n && r.words[n - 1] == ' ')
            n--;
        r.words[n] = '\0';
        v += *v == ',';
        if (!n)
            continue;
        if (x->c->nrules == AI_RULES_MAX)
            return fail(x, "at most %d commands in all lists together", AI_RULES_MAX);
        x->c->rules[x->c->nrules++] = r;
    }
    return 0;
}

static int set_allow(const Ctx *x, const char *v) { return add_rules(x, v, AI_TIER_ALLOW, 0); }
static int set_ask(const Ctx *x, const char *v) { return add_rules(x, v, AI_TIER_ASK, 0); }
static int set_deny(const Ctx *x, const char *v) { return add_rules(x, v, AI_TIER_DENY, 0); }
static int set_plan(const Ctx *x, const char *v) { return add_rules(x, v, AI_TIER_DENY, 1); }

/* Every setting. A project's file may only use the last column's. */
static const struct {
    const char *section, *key;
    int (*set)(const Ctx *x, const char *value);
    int project_ok;
} settings[] = {
    { "provider", "base_url",      set_base_url,   0 },
    { "provider", "model",         set_model,      0 },
    { "provider", "api_key_env",   set_key_env,    0 },
    { "provider", "max_tokens",    set_max_tokens, 0 },
    { "provider", "tools",         set_tools,      0 },
    { "exec",     "allow",         set_allow,      0 },
    { "exec",     "ask",           set_ask,        1 },
    { "exec",     "deny",          set_deny,       1 },
    { "exec",     "plan",          set_plan,       0 },
    { "privacy",  "proxy_url",     set_proxy,      0 },
    { "privacy",  "scrub_secrets", set_scrub,      0 },
};
#define NSETTINGS (sizeof settings / sizeof settings[0])

/* ---- the file ------------------------------------------------------------------------- */

static char *strip(char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1]))
        s[--n] = '\0';
    return s;
}

/* As in keys.conf: '#' starts a comment at the start or after a blank. */
static void strip_comment(char *s)
{
    for (size_t i = 0; s[i]; i++)
        if (s[i] == '#' && (i == 0 || isspace((unsigned char)s[i - 1]))) {
            s[i] = '\0';
            return;
        }
}

static int parse_section(const Ctx *x, char *p, const char **section)
{
    size_t n = strlen(p);
    if (n < 2 || p[n - 1] != ']')
        return fail(x, "bad section header (expected [name])");
    p[n - 1] = '\0';
    p = strip(p + 1);
    for (size_t i = 0; i < NSETTINGS; i++)
        if (strcmp(settings[i].section, p) == 0) {
            *section = settings[i].section;
            return 0;
        }
    return fail(x, "unknown section [%.40s] (use provider, exec or privacy)", p);
}

static int parse_line(const Ctx *x, char *raw, const char **section, int *seen)
{
    strip_comment(raw);
    char *p = strip(raw);
    for (const char *c = p; *c; c++)
        if (iscntrl((unsigned char)*c) && *c != '\t')
            return fail(x, "control character in this line");
    if (!*p)
        return 0;
    if (*p == '[')
        return parse_section(x, p, section);
    char *eq = strchr(p, '=');
    if (!eq)
        return fail(x, "expected 'name = value'");
    *eq = '\0';
    const char *key = strip(p);
    for (size_t i = 0; i < NSETTINGS; i++) {
        if (!*section || strcmp(settings[i].section, *section) || strcmp(settings[i].key, key))
            continue;
        if (x->project && !settings[i].project_ok)
            return fail(x, "a project may not set %s (only [exec] ask and deny)", key);
        if (seen[i])
            return fail(x, "%s is already set on line %d", key, seen[i]);
        seen[i] = x->line;
        return settings[i].set(x, strip(eq + 1));
    }
    return fail(x, "unknown setting '%.40s' in [%s]", key, *section ? *section : "");
}

static int parse(AiConfig *c, const char *text, int project, AiConfigError *err)
{
    Ctx x = { .c = c, .err = err, .project = project };
    const char *section = NULL;
    int seen[NSETTINGS] = { 0 };
    *err = (AiConfigError){ 0 };
    while (*text) {
        char buf[1024];
        size_t len = strcspn(text, "\n");
        x.line++;
        if (len >= sizeof buf)
            return fail(&x, "line is too long");
        memcpy(buf, text, len);
        buf[len] = '\0';
        if (parse_line(&x, buf, &section, seen) < 0)
            return -1;
        text += len + (text[len] == '\n');
    }
    return 0;
}

int ai_config_parse(AiConfig *c, const char *text, AiConfigError *err)
{
    ai_config_defaults(c);
    return parse(c, text, 0, err);
}

int ai_config_merge_project(AiConfig *c, const char *text, AiConfigError *err)
{
    return parse(c, text, 1, err);
}

/* ---- decisions -------------------------------------------------------------------------- */

/* Does argv start with the rule's words? */
static int matches(const AiRule *r, const char *const *argv)
{
    const char *w = r->words;
    for (; *w; argv++) {
        size_t n = strcspn(w, " ");
        if (!*argv || strlen(*argv) != n || memcmp(*argv, w, n) != 0)
            return 0;
        w += n + (w[n] == ' ');
    }
    return 1;
}

AiTier ai_config_tier(const AiConfig *c, const char *const *argv)
{
    AiTier global = AI_TIER_ALLOW, project = AI_TIER_ALLOW; /* the strictest match */
    int listed = 0;
    for (size_t i = 0; i < c->nrules; i++) {
        const AiRule *r = &c->rules[i];
        AiTier *t = r->project ? &project : &global;
        if (r->plan || !matches(r, argv))
            continue;
        listed |= !r->project;
        *t = r->tier < *t ? r->tier : *t;
    }
    if (!listed)
        return AI_TIER_DENY;
    return project < global ? project : global;
}

int ai_config_in_plan(const AiConfig *c, const char *const *argv)
{
    for (size_t i = 0; i < c->nrules; i++)
        if (c->rules[i].plan && matches(&c->rules[i], argv))
            return 1;
    return 0;
}

int ai_config_key_is_safe(const AiConfig *c)
{
    if (starts(c->base_url, "https://"))
        return 1;
    const char *host = c->base_url + strlen("http://");
    size_t n = host[0] == '[' ? strcspn(host, "]") + 1 : strcspn(host, ":/");
    if ((n == 9 && !memcmp(host, "localhost", 9)) || (n == 5 && !memcmp(host, "[::1]", 5)))
        return host[n] == '\0' || host[n] == ':' || host[n] == '/';
    return starts(host, "127.") && strspn(host, "0123456789.") == n;
}

const char *ai_config_model_name(const AiConfig *c)
{
    const char *slash = strrchr(c->model, '/');
    return slash ? slash + 1 : c->model;
}
