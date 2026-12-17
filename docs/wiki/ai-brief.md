# AI brief — SCOPE and RUN, the Mission Brief, Go, budget

In short: in SCOPE mode the model only reads and answers. Ask for a
change and it writes the Mission Brief: what to change, where it may
write, what it may run. You edit it like any text. Go (Enter in the
empty Prompt) switches to RUN mode, where it does the work inside that
scope. Overview: :wiki ai

## A Brief

    # Mission: Regex in search_grep
    write  = src/ai_search.c, tests/
    run    = make, make test
    budget = 20 steps, 60k tok

    ## Steps
    [ ] 1. Read how find() matches
    [ ] 2. Use regcomp when regex is true
    [ ] 3. Test it

    ## Codebase Map
    - src/ai_search.c:22  find(): the literal loop

    write    where edits may go: globs ("*.c" in any folder, "src/" all
             in it). Empty: anywhere in the project
    run      commands that run without asking; an entry matches what
             starts with its words (make matches make test)
    budget   requests and tokens from launch; default 25 steps, 80k tok
             (tokens the server read anew and wrote)
    model    a [model.NAME] of ai.conf for RUN; else [roles] builder

:ai brief shows it. Your edits count from the next request; a line with
an error is named, and the last good Brief counts until you fix it. An
answer never replaces your Brief. The Brief is not a file: copy it into
one to keep it.

## Go

Enter in the empty Prompt (or /go, or :ai go) launches the Brief: RUN
mode, and the model starts anew with only the system text, the tools
and the Brief. The conversation stays in the Transcript but is not sent.

In RUN mode edits outside `write` are refused and commands outside
`run` ask you (:wiki ai-run). The model marks steps [>] working,
[x] done, [!] failed, and adds to the map, but cannot change the scope.

    /run TASK      skip the Brief: launch at once with TASK as its title
                   (if it is empty) and its scope as it is
    gam            switch SCOPE / RUN by hand (:ai scope, :ai run)

When the budget is spent the turn stops and says so: raise `budget`,
then Enter in the empty Prompt goes on. :ai clear ends the launch and
keeps the Brief.

## Split the work between agents

Sections after the map each become an agent at Go (:wiki ai-squad):

    [agent.search]
    role   = builder
    write  = src/ai_search.c, tests/test_ai_tools.c
    steps  = Add POSIX regex, Add tests

    [agent.audit]
    role   = reviewer
    after  = search

    role     builder (edits, in its own copy), reviewer or scout (read)
    steps    its steps, separated by commas
    after    agents it waits for; it gets what they changed
    mode     compete: may write where another builder does
    model, write, run, budget   its own; else the Brief's

Go refuses two builders that may write the same file and names both,
unless one says mode = compete. At most 5 sections; the lead stays for
you to talk to.
