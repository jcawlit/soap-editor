/* ai_poll.c — AI mode in main.c's event loop: which pipes to wait for, how
 * long, and what to do when something came. See ai.h. */
#include "ai.h"
#include "ai_ui.h"

#define REAP_MS 20   /* how often to ask whether an ending child is gone */
#define WATCH_MS 100 /* ...and whether a command has ended: something it started
                      * may keep its pipe open */

/* The child that runs now, the command or curl; NULL = none. */
static const AiProc *child(const AiSession *ai)
{
    return !ai ? NULL : ai->run.proc.pid ? &ai->run.proc : ai->net.proc.pid ? &ai->net.proc : NULL;
}

void ai_poll_fill(const SoapEditor *ed, struct pollfd fds[AI_POLL_FDS])
{
    const AiProc *p = child(ed->ai);
    int on = p != NULL;
    fds[0] = (struct pollfd){ .fd = on ? p->in : -1, .events = POLLOUT };
    fds[1] = (struct pollfd){ .fd = on ? p->out : -1, .events = POLLIN };
    fds[2] = (struct pollfd){ .fd = on ? p->err : -1, .events = POLLIN };
}

int ai_timeout(const SoapEditor *ed)
{
    const AiProc *p = child(ed->ai);
    if (ed->ai && ed->ai->state == AI_TOOLS)
        return 0; /* ai_tick() runs the next tool at once */
    if (p && (p->kill_at || ai_proc_ended(p)))
        return REAP_MS;
    return p && p == &ed->ai->run.proc ? WATCH_MS : -1;
}

int ai_pump(SoapEditor *ed, const struct pollfd fds[AI_POLL_FDS])
{
    AiSession *ai = ed->ai;
    if (!child(ai))
        return 0;
    if (ai->run.proc.pid) {
        if (!fds[1].revents || !ai_run_pump(ed))
            return 0;
        ai->spin++;
        return ai_ui_on_screen(ed);
    }
    int ready[AI_POLL_FDS];
    for (int i = 0; i < AI_POLL_FDS; i++)
        ready[i] = fds[i].revents != 0;
    if (!ai_transport_pump(&ai->net, ready, ai_agent_event, ed))
        return 0;
    ai->spin++;
    return ai_ui_on_screen(ed); /* elsewhere nothing of it shows */
}

int ai_tick(SoapEditor *ed, long long now)
{
    AiSession *ai = ed->ai;
    if (!ai)
        return 0;
    int draw = ai->brief_due && ai_ui_brief(ed);
    draw |= ai_ui_mission(ed);
    if (ai->state == AI_TOOLS) {
        ai_agent_tool(ed); /* one at a time: keys and the screen go between */
        if (ai->state == AI_APPROVE)
            ai_approve_tick(ed, now); /* now: poll() may sleep until a key comes */
        return 1;
    }
    if (ai->state == AI_APPROVE)
        return ai_approve_tick(ed, now) || draw;
    if (ai->run.proc.pid)
        return ai_run_tick(ed, now) || draw;
    if (!ai->net.proc.pid || ai_timeout(ed) < 0 || !ai_proc_tick(&ai->net.proc, now))
        return draw;
    ai_agent_step_done(ed);
    return 1;
}

pid_t ai_command_group(const SoapEditor *ed) { return ed->ai ? ed->ai->run.proc.pid : 0; }
