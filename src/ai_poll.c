/* ai_poll.c — AI mode in main.c's event loop: which pipes to wait for, how
 * long, and what to do when something came. See ai.h. */
#include "ai.h"
#include "ai_ui.h"
#include "editor.h"

#define REAP_MS 20   /* how often to ask whether an ending child is gone */
#define WATCH_MS 100 /* ...and whether a command has ended: something it started
                      * may keep its pipe open */

/* The child that runs now for an agent, the command or curl; NULL = none. */
static const AiProc *child(const AiSession *part)
{
    return part->run.proc.pid ? &part->run.proc : part->net.proc.pid ? &part->net.proc : NULL;
}

void ai_poll_fill(const SoapEditor *ed, struct pollfd fds[AI_POLL_FDS])
{
    const AiSession *ai = ed->ai;
    for (size_t k = 0; k < AI_AGENTS; k++) {
        const AiProc *p = ai && k < ai->nagents ? child(ai_agent_part(ai, k)) : NULL;
        int on = p != NULL;
        fds[3 * k] = (struct pollfd){ .fd = on ? p->in : -1, .events = POLLOUT };
        fds[3 * k + 1] = (struct pollfd){ .fd = on ? p->out : -1, .events = POLLIN };
        fds[3 * k + 2] = (struct pollfd){ .fd = on ? p->err : -1, .events = POLLIN };
    }
}

static int timeout_of(const AiSession *part)
{
    const AiProc *p = child(part);
    if (part->state == AI_TOOLS)
        return 0; /* ai_tick() runs the next tool at once */
    if (p && (p->kill_at || ai_proc_ended(p)))
        return REAP_MS;
    return p && p == &part->run.proc ? WATCH_MS : -1;
}

/* The soonest of two, where -1 means never. */
static int sooner(int a, int b) { return a < 0 ? b : b < 0 || a < b ? a : b; }

int ai_timeout(const SoapEditor *ed)
{
    const AiSession *ai = ed->ai;
    int ms = -1;
    for (size_t k = 0; ai && k < ai->nagents; k++)
        ms = sooner(ms, timeout_of(ai_agent_part(ai, k)));
    return ms;
}

/* The agent in the session now: its pipes are ready. 1 = something came. */
static int pump_one(SoapEditor *ed, const struct pollfd fds[3])
{
    AiSession *ai = ed->ai;
    if (ai->run.proc.pid) {
        if (!fds[1].revents || !ai_run_pump(ed))
            return 0;
        ai->spin++;
        return 1;
    }
    int ready[3];
    for (int i = 0; i < 3; i++)
        ready[i] = fds[i].revents != 0;
    if (!ai_transport_pump(&ai->net, ready, ai_agent_event, ed))
        return 0;
    ai->spin++;
    return 1;
}

int ai_pump(SoapEditor *ed, const struct pollfd fds[AI_POLL_FDS])
{
    AiSession *ai = ed->ai;
    int any = 0;
    for (size_t k = 0; ai && k < ai->nagents; k++) {
        const struct pollfd *f = fds + 3 * k;
        if (!child(ai_agent_part(ai, k)) || !(f[0].revents | f[1].revents | f[2].revents))
            continue;
        ai_orch_use(ed, k);
        any |= pump_one(ed, f);
    }
    if (ai)
        ai_orch_use(ed, ai->focus);
    return any && ai_ui_on_screen(ed); /* elsewhere nothing of it shows */
}

/* An agent that is not in focus asks to run a command: say so once. */
static int ask_later(SoapEditor *ed)
{
    AiSession *ai = ed->ai;
    if (ai->run.told || ed->msg[0])
        return 0;
    ai->run.told = 1;
    editor_msg(ed, "#%zu %s asks to run a command  ·  %zu in the Squad goes there", ai->agent_no + 1,
               ai->name, ai->agent_no + 1);
    return 1;
}

/* The agent in the session now. 1 = draw. */
static int tick_one(SoapEditor *ed, long long now, int focused)
{
    AiSession *ai = ed->ai;
    if (ai->state == AI_TOOLS) {
        ai_agent_tool(ed); /* one at a time: keys and the screen go between */
        if (ai->state == AI_APPROVE && focused)
            ai_approve_tick(ed, now); /* now: poll() may sleep until a key comes */
        return 1;
    }
    if (ai->state == AI_APPROVE)
        return focused ? ai_approve_tick(ed, now) : ask_later(ed);
    if (ai->run.proc.pid)
        return ai_run_tick(ed, now);
    if (!ai->net.proc.pid || timeout_of(ai) < 0 || !ai_proc_tick(&ai->net.proc, now))
        return 0;
    ai_agent_step_done(ed);
    return 1;
}

int ai_tick(SoapEditor *ed, long long now)
{
    AiSession *ai = ed->ai;
    if (!ai)
        return 0;
    int draw = 0;
    for (size_t k = 0; k < ai->nagents; k++) {
        ai_orch_use(ed, k);
        if (k == 0 && ai->brief_due)
            draw |= ai_ui_brief(ed);
        AiState was = ai->state;
        draw |= tick_one(ed, now, k == ai->focus);
        if (was != AI_IDLE && ai->state == AI_IDLE && !ai->done)
            ai->done = ai->failed || ai->error.len ? -1 : 1; /* the turn is over */
    }
    ai_orch_use(ed, ai->focus);
    draw |= ai_squad_tick(ed);
    draw |= ai_ui_mission(ed);
    return draw;
}
