/* ai_bars.c — what AI mode writes into the title bars and the status bar:
 * the keys of the Prompt and the diff, whether an answer is coming, the model. Only reads the
 * state. See ai_ui.h. */
#include <stdio.h>
#include <string.h>

#include "ai.h"
#include "ai_ui.h"
#include "keymap.h"

/* Moves with every piece received, so that a stalled answer shows. */
static const char *spinner(const AiSession *ai)
{
    static const char *const frames[] = { "⠋", "⠙", "⠹", "⠸", "⠼", "⠴", "⠦", "⠧" };
    return frames[ai->spin % 8];
}

/* "Enter:send", with the key that is bound now; "" if there is none. */
static void key_hint(const SoapEditor *ed, const char *action, const char *does, char *out,
                     size_t cap)
{
    char key[32];
    out[0] = '\0';
    if (keymap_key_for(ed, KM_NORMAL, action, key, sizeof key) == 0)
        snprintf(out, cap, "%s:%s", key, does);
}

void ai_ui_title(const SoapEditor *ed, const Buffer *b, int room, char *out, size_t cap)
{
    const AiSession *ai = ed->ai;
    char first[64] = "", more[64] = "";
    out[0] = '\0';
    if (ai && b && b == ai->transcript && ai->state == AI_TOOLS) {
        snprintf(first, sizeof first, "reading");
    } else if (ai && b && b == ai->transcript && ai->state == AI_APPROVE) {
        snprintf(first, sizeof first, "asks to run a command");
    } else if (ai && b && b == ai->transcript && ai->state == AI_RUNNING) {
        snprintf(first, sizeof first, "%s running", spinner(ai));
    } else if (ai && b && b == ai->transcript && ai->state == AI_STREAMING) {
        snprintf(first, sizeof first, "%s streaming", spinner(ai));
    } else if (ai && b && b == ai->transcript && ai->state == AI_STOPPING) {
        snprintf(first, sizeof first, "stopping");
    } else if (ai && b && b == ai->prompt) {
        key_hint(ed, "follow", "send", first, sizeof first);
        if (!first[0])
            key_hint(ed, "ai_send", "send", first, sizeof first);
        key_hint(ed, "quit_hint", "stop", more, sizeof more);
    } else if (ai && b && b == ai->spot && ai->spot_path.len) {
        int paused = ai_spot_paused(ed); /* then the reason may not be for what it shows */
        snprintf(first, sizeof first, "Follow: %s", paused ? "PAUSED" : "ON");
        int n = paused ? 0 : ai->spot_intent.len > 60 ? 60 : (int)ai->spot_intent.len;
        while (n > 0 && (size_t)n < ai->spot_intent.len && utf8_cont(ai->spot_intent.s[n]))
            n--; /* whole characters */
        snprintf(more, sizeof more, "%.*s", n, ai_strbuf_str(&ai->spot_intent));
    } else if (ai && b && b == ai->diff && ai->hunks) {
        key_hint(ed, "append", "accept", first, sizeof first);
        key_hint(ed, "delete_char", "reject", more, sizeof more);
        char land[48] = "";
        key_hint(ed, "ai_review_land", "land all", land, sizeof land);
        if (land[0] && strlen(more) + 3 + strlen(land) < sizeof more)
            snprintf(more + strlen(more), sizeof more - strlen(more), " · %s", land);
    }
    int need = 1 + utf8_columns(first); /* whole parts only: no "Enter:se" */
    if (!first[0] || need > room)
        return;
    int both = more[0] && need + 3 + utf8_columns(more) <= room;
    snprintf(out, cap, " %s%s%s", first, both ? " · " : "", both ? more : "");
}

void ai_ui_status(const SoapEditor *ed, char *out, size_t cap)
{
    const AiSession *ai = ed->ai;
    out[0] = '\0';
    if (!ai || (ai->state == AI_IDLE && !ai_ui_on_screen(ed)))
        return;
    const char *doing = ai->state == AI_IDLE ? "" : ai->state == AI_STOPPING ? "stopping"
                        : ai->state == AI_APPROVE ? "asks!" : spinner(ai);
    long tok = ai_tokens(ai);
    char count[32];
    if (tok < 1000)
        snprintf(count, sizeof count, "%ld", tok);
    else if (tok < 10000)
        snprintf(count, sizeof count, "%ld.%ldk", tok / 1000, tok % 1000 / 100);
    else
        snprintf(count, sizeof count, "%ldk", tok / 1000);
    char kept[32] = ""; /* cheaper: the server still had it */
    if (ai->cached > 0 && ai->in > 0)
        snprintf(kept, sizeof kept, " (%ld%% cached)", 100 * ai->cached / ai->in);
    char pins[32] = "";
    if (ai->pins.n)
        snprintf(pins, sizeof pins, " · %zuctx", ai->pins.n);
    char hunks[32] = "";
    if (ai->hunks)
        snprintf(hunks, sizeof hunks, " · %zuhunk%s", ai->hunks, ai->hunks == 1 ? "" : "s");
    const char *direct = ai->work.kind == AI_WT_SNAPSHOT ? " · no-git: snapshot" : "";
    char who[AI_BRIEF_NAME_MAX + 16] = ""; /* which agent, if there are several */
    if (ai->nagents > 1)
        snprintf(who, sizeof who, " #%zu %s", ai->focus + 1, ai->name[0] ? ai->name : "lead");
    int n = snprintf(out, cap, "[AI%s:%s %s%s%s%s · ~%s tok%s%s%s] ", who,
                     ai->mode == AI_SCOPE ? "SCOPE" : "RUN", doing, doing[0] ? " " : "",
                     ai_config_model_name(&ai->conf), pins, count, kept, hunks, direct);
    if (ai->saved && !ai->chat.n && n > 0 && (size_t)n < cap)
        snprintf(out + n, cap - (size_t)n, "[%zu saved worktree%s · :ai resume / :ai cleanup] ",
                 ai->saved, ai->saved == 1 ? "" : "s");
}
