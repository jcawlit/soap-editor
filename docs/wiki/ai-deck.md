# AI deck — the AI workspace: Mission & Map, Spotlight, Transcript, pins

In short: the AI workspace shows the plan on the left, and on the right
what the model looks at, the conversation and your Prompt. You can
work in other workspaces meanwhile; the top bar marks this one when it
is done (✓) or needs you (!). Overview: :wiki ai

    ┌ Mission & Map ┬ viewer: the Spotlight, a file or a tool ┐
    │               ├──────────────────────────────────────────┤
    │               │ Transcript                               │
    │               ├──────────────────────────────────────────┤
    │               │ Prompt                                   │
    └───────────────┴──────────────────────────────────────────┘

    gm             show or hide Mission & Map (hidden below 120 columns)

## Mission & Map (left)

The Brief at a glance: mode and requests used ([RUN 4/25]), title,
where it may write and what it may run, tokens, steps and the map.
Below: Explored / Touched, the files it read (R) or changed (M) and the
commands it ran (T), newest first. With several agents the Squad comes
first (:wiki ai-squad).

    Enter          on a file there: show it in the Spotlight
    e              edit the Brief
    f              follow the AI in the Spotlight again, or stop

## The Spotlight (viewer)

When the model reads or edits a file, the Spotlight shows it at that
line, as the model has it in its copy, with its reason in the title. In
a git repository the gutter marks what landing would change. It never
takes the window you are in, the diff, the Brief, a terminal or a file
with unsaved edits.

    move in it     it stops following ("Follow: PAUSED")
    f, :ai follow  follow again

At first the viewer shows the file you were in when you typed :ai: the
same buffer, so edits and u work in both. Tools (:wiki, :make, :grep,
the diff, :ai log) share one window there; q closes it.

## Transcript

Read-only: / searches, v and y copy. Each turn starts with "── you ──"
or "── ai · model ──". At the bottom it follows the answer; scroll up
and it stays, G follows again. A tool call is one line, with its reason:

    ▸ read_file src/main.c:1-80 (80 lines) · see how it starts

za opens it (also "▸ thinking"). Results over 25 KiB are cut in the
middle; :ai log has all. After 50 steps it pauses: Enter in the empty
Prompt goes on.

## What the model looks up

    read_file      up to 300 lines of a file, numbered
    file_outline   functions, types or headings and their lines (C, C++,
                   Python, JavaScript, TypeScript, Rust, Go, shell, md)
    search_grep    text or a regular expression in all files
    list_files     the files; folders deeper than 4 are only counted

It sees your unsaved edits until it starts to edit; then its own copy.

## Pin something (in the Prompt)

A pin goes with every message until you drop it; it is sent again only
when it changed.

    @src/main.c    a file (@"my file.c" with spaces)
    @output        the last :make, :grep or :run window
    @term          the terminal that printed last
    #selection     select text (v or V), then type :ai

Paths start at the top of the sidebar; `backquoted` text is never looked
up. gac lists the pins (dd drops one); the status bar counts them, 3ctx.
At most 64 KiB of each is sent.

## The status bar

    [AI:RUN model · 3ctx · ~12k tok · 4hunks]

A moving sign while text arrives; "asks!" when it waits for a RUN?
answer. The conversation is gone when soap closes; edits that wait stay.
