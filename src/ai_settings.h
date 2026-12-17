/* ai_settings.h — the settings of ai.conf: a table, and what each accepts.
 *
 * Only for ai_config.c, which reads the file and finds the setting a line is
 * about. To add one: a set_xxx() and a row in ai_settings[]. Pure.
 */
#ifndef SOAP_AI_SETTINGS_H
#define SOAP_AI_SETTINGS_H

#include "ai_config.h"
#include "ai_strbuf.h" /* AI_PRINTF */

typedef struct {
    AiConfig *c;
    AiConfigError *err;
    int line;
    int project;          /* this is a project's file */
    AiProvider *provider; /* what the section is about: one of these, or in */
    AiModel *model;       /* [provider] both, or neither */
} AiSetting;

/* Sets x->err. Always -1. */
int ai_setting_fail(const AiSetting *x, const char *fmt, ...) AI_PRINTF(2, 3);

typedef struct {
    const char *section; /* "provider." and "model." take a name */
    const char *key;
    int (*set)(const AiSetting *x, const char *value); /* 0, or -1 and x->err */
    int project_ok;      /* a project's file may use it */
} AiSettingRow;

#define AI_NSETTINGS 19
extern const AiSettingRow ai_settings[AI_NSETTINGS];

#endif
