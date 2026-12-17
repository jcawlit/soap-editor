# AI hacking — where the AI code lives, to change or extend it

In short: every AI file is src/ai_*.c. curl's and commands' pipes are in
main.c's poll(); src/ai_poll.c reads them. Try anything without a
server: tests/test_ai_help.c writes a fake curl. Overview: :wiki ai;
the rest of soap: :wiki hacking

## How a turn flows

poll() in src/main.c → ai_pump() in src/ai_poll.c → src/ai_sse.c finds
the events → src/ai_agent.c adds them to the conversation
(src/ai_chat.c), runs the tools one by one and asks again.

## Where to change what

    keys           :keys: follow, ai_send (gas), ai_stop, ai_mode (gam),
                   ai_context (gac), ai_land (gal), ai_drop (gax),
                   ai_fold (za) (:wiki keybindings)
    first message  ai_chat_system() in src/ai_request.c
    a new tool     a function and a row in tools[], src/ai_tools.c; reach
                   files only through src/ai_fs.h; test in
                   tests/test_ai_tools.c
    review keys    keys[] at the end of ai_review_action(), src/ai_review.c
    the copy       ai_worktree_open() in src/ai_worktree.c; landing in
                   src/ai_land.c; no git: src/ai_snapshot.c; gal / gax
                   in src/ai_work.c (test: tests/test_ai_worktree.c)
    diff context   AI_DIFF_CONTEXT in src/ai_diff.h
    secret files   secrets[] in src/ai_policy.c
    command rules  bad_command() and ai_policy_exec() in src/ai_policy.c,
                   names_hidden() in src/ai_exec.c; add a line to the
                   tables in tests/test_ai_exec.c
    RUN? question  ai_approve_key() in src/ai_approve.c; limits at the
                   top of src/ai_run.h
    limits         top of src/ai_tools.c, AI_STEPS_MAX in src/ai.h,
                   AI_PIN_BYTES in src/ai_context.h
    ageing         ageing[] in src/ai_age.c; AI_AGED_KEEP / AI_AGED_BATCH
                   in src/ai_chat.h
    a request format   like ai_request_claude() in
                   src/ai_request_claude.c; events in src/ai_event.c;
                   path and key header in src/ai_transport.c
    file_outline   a row in languages[] in src/ai_outline.c
    @mentions      pin_mention() in src/ai_mention.c
    :ai subcommand sub_xxx() and a row in subs[], src/ai_cmd.c
    a setting      set_xxx() and a row in ai_settings[], src/ai_settings.c;
                   the template in src/ai_config.c; models in
                   src/ai_models.c; test in tests/test_ai.c
    middleware     AiMiddleware (src/ai_transport.h), set in
                   ai_session_start() in src/ai.c: before_send sees the
                   JSON and can refuse it, after_delta each piece
    windows        sizes at the top of src/ai_ui.c; build() makes them,
                   ai_ui_tool_window() places tools; src/ai_deck.c the
                   Flight Deck; src/ai_spotlight.c the Spotlight
    bars           src/ai_bars.c; the turn line: put_rule() in
                   src/ai_chat_text.c, its colour in src/syntax_md.c
    the Brief      parse: src/ai_brief.c, [agent] sections:
                   src/ai_brief_agents.c; Mission pane: src/ai_mission.c
    several agents src/ai_orch.c (one AiSession, other agents' parts
                   moved in and out), src/ai_squad.c (/spawn, Go, after),
                   src/ai_squad_cmd.c (/land all ...), src/ai_roster.c
                   (the Squad); test: tests/test_ai_orch.c
