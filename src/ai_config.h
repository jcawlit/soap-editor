/* ai_config.h — the ai.conf format: parsing, checks, and who may say what.
 *
 *   [provider]
 *   model = some/model        # '#' starts a comment
 *
 * That is one server and one model, both called "default". Those who want
 * more give them names: [provider.NAME] is a server, [model.NAME] a model on
 * one, and [roles] says which model does what (ai_models.c).
 *
 * ~/.config/soap/ai.conf is the user's own. A project may add
 * .soap-ai.conf, which comes with whatever repository was cloned, so it can
 * only take permissions away: [exec] ask and deny, nothing else. Pure.
 */
#ifndef SOAP_AI_CONFIG_H
#define SOAP_AI_CONFIG_H

#include <stddef.h>

#define AI_RULES_MAX 64

/* What may happen to a command, strictest first. */
typedef enum { AI_TIER_DENY, AI_TIER_ASK, AI_TIER_ALLOW } AiTier;

typedef struct {
    char words[96];     /* "git status": matches commands that start like this */
    AiTier tier;
    int project;        /* from .soap-ai.conf */
    int plan;           /* listed in [exec] plan instead of a tier */
} AiRule;

/* How a server is talked to: what is sent and what comes back differ. */
typedef enum {
    AI_API_OPENAI,      /* base_url/chat/completions, which most servers have */
    AI_API_ANTHROPIC,   /* base_url/messages */
} AiApi;

#define AI_NAME_MAX 32      /* of a provider or a model, with the NUL */
#define AI_PROVIDERS_MAX 8
#define AI_MODELS_MAX 16
#define AI_LINKS_MAX 8
#define AI_MAX_TOKENS 8192     /* of an answer, if ai.conf does not say */
#define AI_THINK_ADAPTIVE (-1L) /* the model decides how long */

typedef struct {
    char name[AI_NAME_MAX];
    int line;           /* of its section; 0 = not in the file */
    AiApi api;
    char base_url[512]; /* no / at the end; "" = the usual one */
    char api_key_env[64]; /* the variable that holds the key; "" = no key */
    int key_set;        /* api_key_env was given, if only as empty */
} AiProvider;

typedef struct {
    char name[AI_NAME_MAX];
    int line;
    char provider[AI_NAME_MAX];
    char model[128];    /* what the server calls it */
    long max_tokens;
    long thinking;      /* tokens it may think; 0 = not asked for; AI_THINK_ADAPTIVE */
    int tools;
} AiModel;

typedef enum { AI_ROLE_DEFAULT, AI_ROLE_SCOUT, AI_ROLE_BUILDER, AI_ROLE_REVIEWER } AiRole;
#define AI_ROLES (AI_ROLE_REVIEWER + 1)

typedef struct {
    /* The model in use and its server: ai_config_use() fills these in. */
    AiApi api;
    char base_url[512];
    char model[128];    /* "" until the user chooses one */
    char api_key_env[64];
    long max_tokens;
    long thinking;
    int tools;          /* may the model read the project? */
    /* All there are; the first of each is "default". */
    AiProvider providers[AI_PROVIDERS_MAX];
    size_t nproviders;
    AiModel models[AI_MODELS_MAX];
    size_t nmodels;
    char roles[AI_ROLES][AI_NAME_MAX]; /* a model's name; "" = as the default */
    int role_line[AI_ROLES];
    char links[AI_LINKS_MAX][64]; /* [worktree] link: folders in the project */
    size_t nlinks;
    char proxy_url[256];
    AiRule rules[AI_RULES_MAX];
    size_t nrules;
} AiConfig;

const char *ai_config_model_name(const AiConfig *c); /* "maker/model" -> "model" */

typedef struct {
    int line;           /* 1-based; 0 if not tied to a line */
    char msg[160];
} AiConfigError;

void ai_config_defaults(AiConfig *c);
/* Apply the text of ai.conf. 0, or -1 with `err` set (c is then unspecified). */
int ai_config_parse(AiConfig *c, const char *text, AiConfigError *err);
/* Apply a project's .soap-ai.conf on top: it can only make things stricter. */
int ai_config_merge_project(AiConfig *c, const char *text, AiConfigError *err);
const char *ai_config_template(void); /* a commented ai.conf with the defaults */

/* The tier of a command. Not listed means denied; the project's opinion only
 * counts where it is stricter. */
AiTier ai_config_tier(const AiConfig *c, const char *const *argv);
/* The same, but what the user's ai.conf does not list is ALLOW, unless the
 * project's file says otherwise; *listed says whether it lists it. */
AiTier ai_config_listed(const AiConfig *c, const char *const *argv, int *listed);
/* Does [exec] plan list it? (Its tier must be ALLOW as well.) */
int ai_config_in_plan(const AiConfig *c, const char *const *argv);
/* Make the model with this role the one in use. */
void ai_config_use(AiConfig *c, AiRole role);
/* The same with [model.NAME] as the builder: 0, or -1 if there is none. */
int ai_config_use_named(AiConfig *c, const char *name);
/* After parsing: fill in what was left out, and check that the names lead
 * somewhere. 0, or -1 + err. */
int ai_config_resolve(AiConfig *c, AiConfigError *err);
/* May the key go to base_url? Not over plain http, unless it is this machine. */
int ai_config_key_is_safe(const AiConfig *c);

#endif
