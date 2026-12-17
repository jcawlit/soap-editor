/* ai_models.c — which model is asked, on which server: the names in ai.conf
 * followed to what they stand for. See ai_config.h. */
#include <stdio.h>
#include <string.h>

#include "ai_config.h"

static AiProvider *find_provider(AiConfig *c, const char *name)
{
    for (size_t i = 0; i < c->nproviders; i++)
        if (strcmp(c->providers[i].name, name) == 0)
            return &c->providers[i];
    return NULL;
}

static AiModel *find_model(AiConfig *c, const char *name)
{
    for (size_t i = 0; i < c->nmodels; i++)
        if (strcmp(c->models[i].name, name) == 0)
            return &c->models[i];
    return NULL;
}

/* The one with this role; without [roles] the plain [provider]'s, or else the
 * first that has a name. */
static AiModel *model_for(AiConfig *c, AiRole role)
{
    const char *name = c->roles[role][0] ? c->roles[role] : c->roles[AI_ROLE_DEFAULT];
    AiModel *m = name[0] ? find_model(c, name) : NULL;
    if (m)
        return m;
    return !c->models[0].model[0] && c->nmodels > 1 ? &c->models[1] : &c->models[0];
}

void ai_config_use(AiConfig *c, AiRole role)
{
    const AiModel *m = model_for(c, role);
    const AiProvider *p = find_provider(c, m->provider);
    p = p ? p : &c->providers[0];
    c->api = p->api;
    c->max_tokens = m->max_tokens;
    c->thinking = m->thinking;
    c->tools = m->tools;
    snprintf(c->base_url, sizeof c->base_url, "%s", p->base_url);
    snprintf(c->api_key_env, sizeof c->api_key_env, "%s", p->api_key_env);
    snprintf(c->model, sizeof c->model, "%s", m->model);
}

int ai_config_use_named(AiConfig *c, const char *name)
{
    if (!find_model(c, name))
        return -1;
    snprintf(c->roles[AI_ROLE_BUILDER], sizeof c->roles[AI_ROLE_BUILDER], "%s", name);
    ai_config_use(c, AI_ROLE_BUILDER); /* model_for() takes what [roles] says */
    return 0;
}

static int fail(AiConfigError *err, int line, const char *what, const char *name)
{
    err->line = line;
    snprintf(err->msg, sizeof err->msg, what, name);
    return -1;
}

/* The usual address, and the usual variable for the key. */
static int resolve_provider(AiProvider *p, int is_default, AiConfigError *err)
{
    int anthropic = p->api == AI_API_ANTHROPIC;
    if (!p->base_url[0] && !anthropic && !is_default)
        return fail(err, p->line, "[provider.%s] needs a base_url", p->name);
    if (!p->base_url[0])
        snprintf(p->base_url, sizeof p->base_url, "%s",
                 anthropic ? "https://api.anthropic.com/v1" : "https://openrouter.ai/api/v1");
    if (!p->key_set && (anthropic || is_default))
        snprintf(p->api_key_env, sizeof p->api_key_env, "%s",
                 anthropic ? "ANTHROPIC_API_KEY" : "OPENROUTER_API_KEY");
    return 0;
}

static int resolve_model(AiConfig *c, const AiModel *m, AiConfigError *err)
{
    if (!m->provider[0])
        return fail(err, m->line, "[model.%s] needs provider = NAME", m->name);
    const AiProvider *p = find_provider(c, m->provider);
    if (!p)
        return fail(err, m->line, "there is no [provider.%s]", m->provider);
    if (!m->model[0] && m != &c->models[0]) /* the plain one may wait for the user */
        return fail(err, m->line, "[model.%s] needs model = what the server calls it", m->name);
    if (p->api == AI_API_ANTHROPIC && m->thinking > 0 && m->thinking >= m->max_tokens)
        return fail(err, m->line, "[model.%s]: thinking must be less than max_tokens", m->name);
    return 0;
}

int ai_config_resolve(AiConfig *c, AiConfigError *err)
{
    for (size_t i = 0; i < c->nproviders; i++)
        if (resolve_provider(&c->providers[i], i == 0, err) < 0)
            return -1;
    for (size_t i = 0; i < c->nmodels; i++)
        if (resolve_model(c, &c->models[i], err) < 0)
            return -1;
    for (int r = 0; r < AI_ROLES; r++)
        if (c->roles[r][0] && !find_model(c, c->roles[r]))
            return fail(err, c->role_line[r], "there is no [model.%s]", c->roles[r]);
    ai_config_use(c, AI_ROLE_DEFAULT);
    return 0;
}

static int starts(const char *s, const char *with) { return !strncmp(s, with, strlen(with)); }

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
