/* ai_settings.c — what each setting of ai.conf accepts. See ai_settings.h. */
#include "ai_settings.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int ai_setting_fail(const AiSetting *x, const char *fmt, ...)
{
    va_list ap;
    x->err->line = x->line;
    va_start(ap, fmt);
    vsnprintf(x->err->msg, sizeof x->err->msg, fmt, ap);
    va_end(ap);
    return -1;
}

/* ---- providers and models ------------------------------------------------------------ */

static int copy(const AiSetting *x, char *out, size_t cap, const char *v)
{
    return (size_t)snprintf(out, cap, "%s", v) < cap ? 0 : ai_setting_fail(x, "that value is too long");
}

static int starts(const char *s, const char *with) { return !strncmp(s, with, strlen(with)); }

static int set_base_url(const AiSetting *x, const char *v)
{
    const char *host = starts(v, "https://") ? v + 8 : starts(v, "http://") ? v + 7 : NULL;
    if (!host || !*host || strpbrk(v, "@?# \t"))
        return ai_setting_fail(x, "base_url must look like https://host/path");
    if (copy(x, x->provider->base_url, sizeof x->provider->base_url, v) < 0)
        return -1;
    size_t n = strlen(x->provider->base_url);
    while (n && x->provider->base_url[n - 1] == '/')
        x->provider->base_url[--n] = '\0';
    return 0;
}

static int set_api(const AiSetting *x, const char *v)
{
    int anthropic = strcmp(v, "anthropic") == 0;
    x->provider->api = anthropic ? AI_API_ANTHROPIC : AI_API_OPENAI;
    return anthropic || strcmp(v, "openai") == 0
               ? 0 : ai_setting_fail(x, "api must be openai or anthropic");
}

static int set_provider(const AiSetting *x, const char *v)
{
    return copy(x, x->model->provider, sizeof x->model->provider, v);
}

static int set_model(const AiSetting *x, const char *v)
{
    return copy(x, x->model->model, sizeof x->model->model, v);
}

/* People paste the key itself here: refuse it, and do not repeat it. */
static int set_key_env(const AiSetting *x, const char *v)
{
    for (size_t i = 0; v[i]; i++)
        if (!isalnum((unsigned char)v[i]) && v[i] != '_')
            return ai_setting_fail(x, "api_key_env is the NAME of a variable, not the key itself");
    if (isdigit((unsigned char)v[0]))
        return ai_setting_fail(x, "api_key_env: a variable name cannot start with a digit");
    x->provider->key_set = 1;
    return copy(x, x->provider->api_key_env, sizeof x->provider->api_key_env, v);
}

static int set_max_tokens(const AiSetting *x, const char *v)
{
    char *end;
    long n = strtol(v, &end, 10);
    if (!*v || *end || n < 1 || n > 10000000)
        return ai_setting_fail(x, "max_tokens must be a number above 0");
    x->model->max_tokens = n;
    return 0;
}

/* Older models take a number of tokens, newer ones only "adaptive". */
static int set_thinking(const AiSetting *x, const char *v)
{
    char *end;
    long n = strtol(v, &end, 10);
    if (strcmp(v, "adaptive") == 0)
        n = AI_THINK_ADAPTIVE;
    else if (!*v || *end || (n && n < 1024) || n > 10000000)
        return ai_setting_fail(x, "thinking must be 0, adaptive, or a number from 1024 on");
    x->model->thinking = n;
    return 0;
}

static int set_tools(const AiSetting *x, const char *v)
{
    x->model->tools = strcmp(v, "true") == 0;
    return x->model->tools || strcmp(v, "false") == 0 ? 0 : ai_setting_fail(x, "tools must be true or false");
}

static int set_proxy(const AiSetting *x, const char *v)
{
    if (*v && !starts(v, "http://") && !starts(v, "https://") && !starts(v, "socks5h://"))
        return ai_setting_fail(x, "proxy_url must start with http://, https:// or socks5h://");
    return copy(x, x->c->proxy_url, sizeof x->c->proxy_url, v);
}

static int set_scrub(const AiSetting *x, const char *v)
{
    if (strcmp(v, "true") == 0)
        return ai_setting_fail(x, "scrub_secrets is not available yet: nothing would be removed");
    return strcmp(v, "false") == 0 ? 0 : ai_setting_fail(x, "scrub_secrets must be true or false");
}

/* ---- lists ------------------------------------------------------------------------------ */

/* The next item of "git status, make", with single spaces between words, into
 * out. Returns what is behind it, or NULL if it is too long. */
static const char *next_item(const char *v, char *out, size_t cap)
{
    size_t n = 0;
    for (; *v && *v != ','; v++) {
        int blank = isspace((unsigned char)*v);
        if (blank && (n == 0 || out[n - 1] == ' '))
            continue;
        if (n + 1 >= cap)
            return NULL;
        out[n++] = blank ? ' ' : *v;
    }
    while (n && out[n - 1] == ' ')
        n--;
    out[n] = '\0';
    return v + (*v == ',');
}

static int add_rules(const AiSetting *x, const char *v, AiTier tier, int plan)
{
    while (*v) {
        AiRule r = { .tier = tier, .project = x->project, .plan = plan };
        v = next_item(v, r.words, sizeof r.words);
        if (!v)
            return ai_setting_fail(x, "a command in this list is too long");
        if (!r.words[0])
            continue;
        if (x->c->nrules == AI_RULES_MAX)
            return ai_setting_fail(x, "at most %d commands in all lists together", AI_RULES_MAX);
        x->c->rules[x->c->nrules++] = r;
    }
    return 0;
}

static int set_allow(const AiSetting *x, const char *v) { return add_rules(x, v, AI_TIER_ALLOW, 0); }
static int set_ask(const AiSetting *x, const char *v) { return add_rules(x, v, AI_TIER_ASK, 0); }
static int set_deny(const AiSetting *x, const char *v) { return add_rules(x, v, AI_TIER_DENY, 0); }
static int set_plan(const AiSetting *x, const char *v) { return add_rules(x, v, AI_TIER_DENY, 1); }

/* Folders in the project: nothing that leads out of it, or into .git. */
static int set_link(const AiSetting *x, const char *v)
{
    x->c->nlinks = 0;
    while (*v) {
        char name[sizeof x->c->links[0]];
        v = next_item(v, name, sizeof name);
        if (!v)
            return ai_setting_fail(x, "a name in this list is too long");
        if (!name[0])
            continue;
        if (name[0] == '/' || strstr(name, "..") || strcmp(name, ".git") == 0 ||
            starts(name, ".git/"))
            return ai_setting_fail(x, "link takes names of folders in the project");
        if (x->c->nlinks == AI_LINKS_MAX)
            return ai_setting_fail(x, "at most %d folders", AI_LINKS_MAX);
        snprintf(x->c->links[x->c->nlinks++], sizeof name, "%s", name);
    }
    return 0;
}

static int set_role(const AiSetting *x, AiRole role, const char *v)
{
    x->c->role_line[role] = x->line;
    return copy(x, x->c->roles[role], AI_NAME_MAX, v);
}

static int set_default(const AiSetting *x, const char *v) { return set_role(x, AI_ROLE_DEFAULT, v); }
static int set_scout(const AiSetting *x, const char *v) { return set_role(x, AI_ROLE_SCOUT, v); }
static int set_builder(const AiSetting *x, const char *v) { return set_role(x, AI_ROLE_BUILDER, v); }
static int set_reviewer(const AiSetting *x, const char *v) { return set_role(x, AI_ROLE_REVIEWER, v); }

/* ---- the table ---------------------------------------------------------------------------- */

/* The plain [provider] takes what is in "provider." and "model.". */
const AiSettingRow ai_settings[AI_NSETTINGS] = {
    { "provider.", "api",           set_api,        0 },
    { "provider.", "base_url",      set_base_url,   0 },
    { "provider.", "api_key_env",   set_key_env,    0 },
    { "model.",    "provider",      set_provider,   0 },
    { "model.",    "model",         set_model,      0 },
    { "model.",    "max_tokens",    set_max_tokens, 0 },
    { "model.",    "thinking",      set_thinking,   0 },
    { "model.",    "tools",         set_tools,      0 },
    { "roles",     "default",       set_default,    0 },
    { "roles",     "scout",         set_scout,      0 },
    { "roles",     "builder",       set_builder,    0 },
    { "roles",     "reviewer",      set_reviewer,   0 },
    { "worktree",  "link",          set_link,       0 },
    { "exec",      "allow",         set_allow,      0 },
    { "exec",      "ask",           set_ask,        1 },
    { "exec",      "deny",          set_deny,       1 },
    { "exec",      "plan",          set_plan,       0 },
    { "privacy",   "proxy_url",     set_proxy,      0 },
    { "privacy",   "scrub_secrets", set_scrub,      0 },
};
