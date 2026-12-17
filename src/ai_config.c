/* ai_config.c — parse ai.conf and merge a project's file; which commands it
 * lets run. See ai_config.h. */
#include "ai_config.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "ai_settings.h"

static const char template_text[] =
    "# soap AI mode (:ai). Save with :w; it is read again for every message.\n"
    "# :wiki ai-setup explains each setting, and how to name several servers and models.\n"
    "\n"
    "[provider]\n"
    "base_url    = https://openrouter.ai/api/v1   # any OpenAI-compatible server\n"
    "model       =                                # required: e.g. the name openrouter.ai shows\n"
    "api_key_env = OPENROUTER_API_KEY             # the variable holding the key; empty: no key\n"
    "max_tokens  = 8192                           # the longest answer\n"
    "tools       = true                           # false: for models that cannot use tools\n"
    "thinking    = 0                              # Claude: adaptive, or tokens for older models\n"
    "\n"
    "[worktree]\n"
    "link = node_modules, .venv                   # ignored folders that commands need\n"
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

/* An empty file: what it does not say is still missing. */
static void start(AiConfig *c)
{
    memset(c, 0, sizeof *c);
    c->nproviders = c->nmodels = 1;
    c->providers[0] = (AiProvider){ .name = "default" };
    c->models[0] = (AiModel){ .name = "default", .provider = "default",
                              .max_tokens = AI_MAX_TOKENS, .tools = 1 };
    c->nlinks = 2;
    snprintf(c->links[0], sizeof c->links[0], "node_modules");
    snprintf(c->links[1], sizeof c->links[1], ".venv");
}

void ai_config_defaults(AiConfig *c)
{
    AiConfigError err;
    start(c);
    ai_config_resolve(c, &err); /* nothing in it can be wrong */
}

/* ---- sections ------------------------------------------------------------------------- */

/* Where in the file the parser is. */
typedef struct {
    const char *section;     /* as in ai_settings[], or "provider"; NULL at first */
    int named;               /* a section with a name of its own */
    int seen[2][AI_NSETTINGS]; /* the line of each setting; [1]: in this named section */
} Place;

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

/* [provider.NAME]: the one to fill in, added if it is new. 0 or -1. */
static int open_provider(AiSetting *x, const char *name)
{
    AiConfig *c = x->c;
    size_t i = 0;
    while (i < c->nproviders && strcmp(c->providers[i].name, name) != 0)
        i++;
    if (i == AI_PROVIDERS_MAX)
        return ai_setting_fail(x, "at most %d providers", AI_PROVIDERS_MAX);
    if (i < c->nproviders && c->providers[i].line)
        return ai_setting_fail(x, "that provider is already on line %d", c->providers[i].line);
    if (i == c->nproviders)
        c->providers[c->nproviders++] = (AiProvider){ 0 };
    x->provider = &c->providers[i];
    x->provider->line = x->line;
    snprintf(x->provider->name, AI_NAME_MAX, "%s", name);
    return 0;
}

static int open_model(AiSetting *x, const char *name)
{
    AiConfig *c = x->c;
    size_t i = 0;
    while (i < c->nmodels && strcmp(c->models[i].name, name) != 0)
        i++;
    if (i == AI_MODELS_MAX)
        return ai_setting_fail(x, "at most %d models", AI_MODELS_MAX);
    if (i < c->nmodels && c->models[i].line)
        return ai_setting_fail(x, "that model is already on line %d", c->models[i].line);
    if (i == c->nmodels)
        c->models[c->nmodels++] = (AiModel){ .max_tokens = AI_MAX_TOKENS, .tools = 1 };
    x->model = &c->models[i];
    x->model->line = x->line;
    snprintf(x->model->name, AI_NAME_MAX, "%s", name);
    return 0;
}

static int open_named(AiSetting *x, Place *at, const char *name)
{
    size_t n = strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_");
    if (!n || name[n] || n >= AI_NAME_MAX)
        return ai_setting_fail(x, "a name has up to %d letters, digits, - and _",
                               AI_NAME_MAX - 1);
    at->named = 1;
    memset(at->seen[1], 0, sizeof at->seen[1]);
    return at->section[0] == 'm' ? open_model(x, name) : open_provider(x, name);
}

/* The plain [provider]: a server and a model on it, both called "default". */
static int open_plain(AiSetting *x, const Place *at)
{
    for (size_t i = 0; i < AI_NSETTINGS; i++)
        if (at->seen[0][i] && strchr(ai_settings[i].section, '.')) { /* here once more */
            x->provider = &x->c->providers[0];
            x->model = &x->c->models[0];
            return 0;
        }
    return open_provider(x, "default") < 0 || open_model(x, "default") < 0 ? -1 : 0;
}

/* ai_settings[]'s name for section p, or NULL. */
static const char *find_section(const char *p)
{
    if (strcmp(p, "provider") == 0)
        return "provider";
    for (size_t i = 0; i < AI_NSETTINGS; i++) {
        const char *s = ai_settings[i].section;
        size_t n = strlen(s);
        if (s[n - 1] == '.' ? strncmp(p, s, n) == 0 : strcmp(p, s) == 0)
            return s;
    }
    return NULL;
}

static int parse_section(AiSetting *x, char *p, Place *at)
{
    size_t n = strlen(p);
    if (n < 2 || p[n - 1] != ']')
        return ai_setting_fail(x, "bad section header (expected [name])");
    p[n - 1] = '\0';
    p = strip(p + 1);
    at->section = find_section(p);
    at->named = 0;
    x->provider = NULL;
    x->model = NULL;
    if (!at->section)
        return ai_setting_fail(x, "unknown section [%.40s] (there are provider, provider.NAME, "
                                  "model.NAME, roles, worktree, exec, privacy)", p);
    if (x->project)
        return 0; /* its settings will be refused */
    if (strcmp(at->section, "provider") == 0)
        return open_plain(x, at);
    return strchr(at->section, '.') ? open_named(x, at, strchr(p, '.') + 1) : 0;
}

/* ---- lines ------------------------------------------------------------------------------- */

/* Is ai_settings[i] one of this section's? [provider] has those of two, but
 * not which provider its model is on. */
static int belongs(size_t i, const char *section)
{
    const char *s = ai_settings[i].section;
    if (section && strcmp(section, "provider") == 0)
        return strchr(s, '.') && strcmp(ai_settings[i].key, "provider") != 0;
    return section && strcmp(s, section) == 0;
}

static int parse_line(AiSetting *x, char *raw, Place *at)
{
    strip_comment(raw);
    char *p = strip(raw);
    for (const char *c = p; *c; c++)
        if (iscntrl((unsigned char)*c) && *c != '\t')
            return ai_setting_fail(x, "control character in this line");
    if (!*p)
        return 0;
    if (*p == '[')
        return parse_section(x, p, at);
    char *eq = strchr(p, '=');
    if (!eq)
        return ai_setting_fail(x, "expected 'name = value'");
    *eq = '\0';
    const char *key = strip(p);
    for (size_t i = 0; i < AI_NSETTINGS; i++) {
        int *seen = &at->seen[at->named][i];
        if (!belongs(i, at->section) || strcmp(ai_settings[i].key, key) != 0)
            continue;
        if (x->project && !ai_settings[i].project_ok)
            return ai_setting_fail(x, "a project may not set %s (only [exec] ask and deny)", key);
        if (*seen)
            return ai_setting_fail(x, "%s is already set on line %d", key, *seen);
        *seen = x->line;
        return ai_settings[i].set(x, strip(eq + 1));
    }
    return ai_setting_fail(x, "unknown setting '%.40s' in [%s]", key,
                           at->section ? at->section : "");
}

static int parse(AiConfig *c, const char *text, int project, AiConfigError *err)
{
    AiSetting x = { .c = c, .err = err, .project = project };
    Place at = { 0 };
    *err = (AiConfigError){ 0 };
    while (*text) {
        char buf[1024];
        size_t len = strcspn(text, "\n");
        x.line++;
        if (len >= sizeof buf)
            return ai_setting_fail(&x, "line is too long");
        memcpy(buf, text, len);
        buf[len] = '\0';
        if (parse_line(&x, buf, &at) < 0)
            return -1;
        text += len + (text[len] == '\n');
    }
    return 0;
}

int ai_config_parse(AiConfig *c, const char *text, AiConfigError *err)
{
    start(c);
    return parse(c, text, 0, err) < 0 ? -1 : ai_config_resolve(c, err);
}

int ai_config_merge_project(AiConfig *c, const char *text, AiConfigError *err)
{
    return parse(c, text, 1, err);
}

/* ---- commands --------------------------------------------------------------------------- */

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

AiTier ai_config_listed(const AiConfig *c, const char *const *argv, int *listed)
{
    AiTier global = AI_TIER_ALLOW, project = AI_TIER_ALLOW; /* the strictest match */
    *listed = 0;
    for (size_t i = 0; i < c->nrules; i++) {
        const AiRule *r = &c->rules[i];
        AiTier *t = r->project ? &project : &global;
        if (r->plan || !matches(r, argv))
            continue;
        *listed |= !r->project;
        *t = r->tier < *t ? r->tier : *t;
    }
    return project < global ? project : global;
}

AiTier ai_config_tier(const AiConfig *c, const char *const *argv)
{
    int listed;
    AiTier t = ai_config_listed(c, argv, &listed);
    return listed ? t : AI_TIER_DENY;
}

int ai_config_in_plan(const AiConfig *c, const char *const *argv)
{
    for (size_t i = 0; i < c->nrules; i++)
        if (c->rules[i].plan && matches(&c->rules[i], argv))
            return 1;
    return 0;
}
