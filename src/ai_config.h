/* ai_config.h — the ai.conf format: parsing, checks, and who may say what.
 *
 *   [provider]
 *   model = some/model        # '#' starts a comment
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

typedef struct {
    char base_url[512]; /* no / at the end */
    char model[128];    /* "" until the user chooses one */
    char api_key_env[64]; /* the variable that holds the key; "" = no key */
    long max_tokens;
    int tools;          /* may the model read the project? */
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
/* Does [exec] plan list it? (Its tier must be ALLOW as well.) */
int ai_config_in_plan(const AiConfig *c, const char *const *argv);
/* May the key go to base_url? Not over plain http, unless it is this machine. */
int ai_config_key_is_safe(const AiConfig *c);

#endif
