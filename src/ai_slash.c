/* ai_slash.c — /commands in the Prompt: what the Prompt can do besides
 * talking to the model. A word after / that is not one of them is sent as
 * it is. See ai.h. */
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "editor.h"

static int idle(SoapEditor *ed, const char *what)
{
    if (ed->ai->state == AI_IDLE)
        return 1;
    editor_error(ed, "%s waits until the AI is done (Ctrl+c stops it)", what);
    return 0;
}

static int do_go(SoapEditor *ed, const char *arg, size_t n)
{
    (void)arg;
    (void)n;
    return idle(ed, "/go") ? ai_go(ed) : -1;
}

static int do_run(SoapEditor *ed, const char *arg, size_t n)
{
    return idle(ed, "/run") ? ai_quick_run(ed, arg, n) : -1;
}

static int do_land(SoapEditor *ed, const char *arg, size_t n)
{
    if (n) /* #N, a name, all */
        return ai_squad_land(ed, arg, n);
    return idle(ed, "/land") ? ai_land(ed) : -1;
}

static int do_drop(SoapEditor *ed, const char *arg, size_t n)
{
    if (n)
        return ai_squad_drop(ed, arg, n);
    return idle(ed, "/drop") ? ai_drop(ed, 0) : -1;
}

static int do_spawn(SoapEditor *ed, const char *arg, size_t n)
{
    return ai_squad_spawn(ed, arg, n);
}

static int do_compact(SoapEditor *ed, const char *arg, size_t n)
{
    (void)arg;
    (void)n;
    size_t aged = ai_chat_compact(&ed->ai->chat);
    if (aged)
        editor_msg(ed, "Compacted: %zu older tool results go as a line each from now on", aged);
    else
        editor_msg(ed, "Nothing to compact: no tool result the model has answered to is left");
    return 0;
}

static int do_model(SoapEditor *ed, const char *arg, size_t n)
{
    AiSession *ai = ed->ai;
    if (!n) {
        ai->model_pick[0] = '\0';
        editor_msg(ed, "The model is as ai.conf says again");
        return 0;
    }
    char name[AI_NAME_MAX];
    if (n >= sizeof name || memchr(arg, ' ', n)) {
        editor_error(ed, "/model NAME: the name of a [model.NAME] in ai.conf");
        return -1;
    }
    memcpy(name, arg, n);
    name[n] = '\0';
    AiConfig test = ai->conf; /* only to ask */
    if (ai_config_use_named(&test, name) < 0) {
        editor_error(ed, "ai.conf has no [model.%s]", name);
        return -1;
    }
    memcpy(ai->model_pick, name, n + 1);
    editor_msg(ed, "From the next request on: %s (/model alone goes back)", name);
    return 0;
}

static int do_term(SoapEditor *ed, const char *arg, size_t n)
{
    return ai_squad_term(ed, arg, n);
}

static const struct {
    const char *name;
    int (*fn)(SoapEditor *ed, const char *arg, size_t n);
} slashes[] = {
    { "go", do_go },       { "run", do_run },         { "land", do_land }, { "drop", do_drop },
    { "compact", do_compact }, { "model", do_model }, { "term", do_term },
    { "spawn", do_spawn },
};

/* "@all NOTE": to every agent at work. */
static int to_all(SoapEditor *ed, const char *text, size_t len, int *rc)
{
    if (len < 4 || memcmp(text, "@all", 4) || (len > 4 && !strchr(" \n", text[4])))
        return 0;
    text += 4;
    len -= 4;
    while (len && strchr(" \n", *text)) {
        text++;
        len--;
    }
    *rc = ai_squad_all(ed, text, len);
    return 1;
}

int ai_slash(SoapEditor *ed, const char *text, size_t len, int *rc)
{
    if (to_all(ed, text, len, rc))
        return 1; /* (the Prompt is empty if it went) */
    if (!len || text[0] != '/')
        return 0;
    size_t word = 1;
    while (word < len && !strchr(" \n", text[word]))
        word++;
    for (size_t i = 0; i < sizeof slashes / sizeof slashes[0]; i++) {
        if (strlen(slashes[i].name) != word - 1 || memcmp(slashes[i].name, text + 1, word - 1))
            continue;
        const char *arg = text + word;
        size_t n = len - word;
        while (n && strchr(" \n", *arg)) {
            arg++;
            n--;
        }
        *rc = slashes[i].fn(ed, arg, n);
        if (*rc == 0 && ed->ai)
            ai_ui_clear_prompt(ed);
        return 1;
    }
    return 0;
}
