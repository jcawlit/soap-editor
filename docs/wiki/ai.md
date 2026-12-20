# AI — a model that plans, edits a copy of your project, and asks first

Paused: this part of soap is experimental and is not being worked on for
now. To work with a coding agent, run it in a terminal (:wiki review).

In short: `:ai` opens the AI workspace. Ask a question and the model
answers. Ask for a change and it writes a plan, the Mission Brief; you
edit it and press Enter to launch it. Then it works in a copy of your
project, and you accept or reject each edit. Your files change only
when you accept.

It talks to Anthropic, or to any server that speaks the OpenAI "chat
completions" format: OpenRouter, or a local llama.cpp, Ollama or vLLM.

## Start

1. Install curl. `:ai` writes ~/.config/soap/ai.conf and opens it: set
   `model`, then :w.
2. Put the key in the environment and start soap from that shell:
   `export OPENROUTER_API_KEY=...` (more in :wiki ai-setup).
3. `:ai` again: the AI workspace opens.

## How a change goes

    ask      i, write, Enter. In SCOPE mode it reads and answers
    plan     ask for a change: it writes the Brief (:wiki ai-brief)
    go       Enter in the empty Prompt: RUN mode, it edits its copy
    watch    the Spotlight shows what it reads and edits (:wiki ai-deck)
    allow    RUN? y / s / n when it wants a command (:wiki ai-run)
    review   :ai diff: a accepts a hunk, x rejects it (:wiki ai-review)
    land     gal or /land: all that is left goes into your files

For a small task, `/run TASK` skips the plan and starts at once.

## Keys

    :ai            open the AI workspace, or go back to it
    i, Enter       write in the Prompt, send it (also while you type)
    \ Enter        a new line; also Ctrl+j and Alt+Enter
    send while it works   steer it: the text goes with its next request
    Ctrl+c         stop the answer or the command, then say how to go on
    gam            switch SCOPE / RUN (:ai scope, :ai run)
    gm             show or hide Mission & Map
    gas            send, from any window of the AI workspace (:ai send)
    gac            show or hide what is pinned (:ai context)
    za             in the Transcript: open or close a tool call
    u              in the Prompt: bring back what you sent
    Enter, empty   after an error or a pause: go on; with a Brief: Go

## Prompt commands

A /word that is none of these is sent as text.

    /go            launch the Brief (also :ai go)
    /run TASK      do TASK at once in RUN mode
    /land, /drop   land or drop all its edits (gal, gax)
    /compact       older tool results go as one line each from now on
    /model NAME    use [model.NAME] of ai.conf; /model alone: the default
    /term          a terminal in the folder where the AI works
    /spawn ROLE GOAL, /land all, /land #N, @all NOTE   :wiki ai-squad
    @file, @output, @term   pin something it should see (:wiki ai-deck)

## :ai commands

    :ai brief      show the Mission Brief
    :ai diff       review its edits; :ai land, :ai drop
    :ai inspect    exactly what would be sent now, and its size
    :ai log        every tool call with all of its output
    :ai clear      forget the conversation (Prompt, pins and Brief stay);
                   :ai! clear also drops edits you have not reviewed
    :ai resume     go on with edits an earlier soap left
    :ai cleanup    remove left copies without edits (:ai! cleanup: all)
    :ai follow     the Spotlight follows the AI again

## More

    :wiki ai-setup     ai.conf, servers and models, cost, privacy
    :wiki ai-deck      the screen: Mission & Map, Spotlight, pins, tools
    :wiki ai-brief     SCOPE and RUN, the Mission Brief, Go, budget
    :wiki ai-review    accept and reject edits; the copy; without git
    :wiki ai-run       the commands it may run, and when it asks
    :wiki ai-squad     several agents at once
    :wiki ai-hacking   where the code is, to change it
