/* history.c — Up/Down in the ':' and '/' prompts. See history.h.
 *
 * Like Vim, what is already typed filters the history: ":e" then Up only
 * recalls earlier commands that start with "e".
 */
#include "history.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "complete.h"

void history_add(History *h, const char *line)
{
    if (!*line || (h->n && strcmp(h->items[h->n - 1], line) == 0))
        return;
    char *copy = strdup(line);
    if (!copy)
        return;
    if (h->n == SOAP_HIST_MAX) { /* full: forget the oldest */
        free(h->items[0]);
        memmove(h->items, h->items + 1, (SOAP_HIST_MAX - 1) * sizeof *h->items);
        h->n--;
    }
    h->items[h->n++] = copy;
    h->pos = h->n;
}

void history_free(History *h)
{
    for (size_t i = 0; i < h->n; i++)
        free(h->items[i]);
    memset(h, 0, sizeof *h);
}

History *history_for(SoapEditor *ed)
{
    if (ed->mode == MODE_COMMAND)
        return &ed->hist[0];
    return ed->mode == MODE_SEARCH ? &ed->hist[1] : NULL;
}

void history_reset(SoapEditor *ed)
{
    ed->hist[0].pos = ed->hist[0].n;
    ed->hist[1].pos = ed->hist[1].n;
}

static void set_prompt(SoapEditor *ed, const char *s)
{
    snprintf(ed->prompt, sizeof ed->prompt, "%s", s);
    ed->prompt_len = strlen(ed->prompt);
    search_preview(ed);
}

/* Step to the next entry (dir -1 older, +1 newer) that starts with the
 * draft; past the newest, the draft itself comes back. */
static void step(SoapEditor *ed, int dir)
{
    History *h = history_for(ed);
    if (!h)
        return;
    complete_reset(ed);
    if (h->pos >= h->n) /* leaving the line being typed: keep it */
        snprintf(h->draft, sizeof h->draft, "%s", ed->prompt);
    size_t dlen = strlen(h->draft), i = h->pos;
    for (;;) {
        if (dir < 0 ? i == 0 : i >= h->n)
            break;
        i = dir < 0 ? i - 1 : i + 1;
        if (i == h->n) {
            h->pos = i;
            set_prompt(ed, h->draft);
            return;
        }
        if (strncmp(h->items[i], h->draft, dlen) == 0) {
            h->pos = i;
            set_prompt(ed, h->items[i]);
            return;
        }
    }
}

void act_prompt_older(SoapEditor *ed) { step(ed, -1); }
void act_prompt_newer(SoapEditor *ed) { step(ed, 1); }
