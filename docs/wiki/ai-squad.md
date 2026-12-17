# AI squad — several agents at once: /spawn, the Squad, 1-6, /land all

In short: up to 6 agents work at the same time, each with its own
conversation, copy of the project, commands and budget. Start them with
/spawn, or from [agent.NAME] sections of the Brief (:wiki ai-brief). The
Squad lists them; 1-6 puts one in focus, and the Prompt, Transcript,
Spotlight and diff are then that agent's. Overview: :wiki ai

## Start agents

    /spawn ROLE [--model=NAME] [--compete] GOAL
                   a new agent on GOAL, with the Brief's scope
    ROLE           builder (edits, in its own copy), reviewer or scout
                   (both only read)
    --model        a [model.NAME]; else [roles] says
    --compete      allow a second builder that may write the same files

Agent #1, the lead, is the one you talked to first.

## The Squad (Mission & Map, gm)

    SQUAD (2 at work)   16.0k
    ▸1 lead       · idle
     2 search     8.4k  ▶ at work, step 2/3
     3 audit      ○ waits for search
     4 builder4   ? asks to run a command

    ▶ at work   ? asks to run a command   ○ waits   ✓ done
    ✗ failed or stopped   · idle

    1-6            in the Mission: put that agent in focus
    Enter          on its line: the same

The status bar names the agent in focus: [AI #2 search:RUN ...].
An agent out of focus that asks to run a command waits and says so; the
others go on. Put it in focus and answer. Ctrl+c stops the agent in
focus.

## Commands for other agents (in the Prompt)

    /land #N, /drop #N, /term #N
                   land, drop, or open a terminal in agent N's copy
                   (a name works too: /land search)
    /land all      each agent's edits in turn, from #1; the first that
                   cannot land stops it, and soap says what landed
    @all NOTE      every agent at work gets NOTE with its next request

A reviewer with `after =` starts when its builders finish well, with
their diffs in its first message; if one failed, it says so instead.
