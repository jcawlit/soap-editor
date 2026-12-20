# Vibe — work through an agent: it, its docs and a shell on one screen

In short: :vibe opens a workspace with your agent on the left, the docs
it writes at the top right and a shell at the bottom right. Talk to the
agent, read what it wrote, try the result. Alt+h/j/k/l goes between
them, also while you type; i types in the one you get to.

    :vibe              your agent (see "Which agent")
    :vibe claude -c    this command instead
    :vibe ~/app        your agent, working in that folder
    :vibe ~/app codex  both

    ┌───────────────┬─────────────┐
    │               │ docs        │
    │ the agent     ├─────────────┤
    │               │ a shell     │
    └───────────────┴─────────────┘

## A round

    write, Enter       tell the agent what you want
    (it works)         a .md file it writes appears at the top right
    Alt+l              go there and read; Ctrl+d / Ctrl+u scroll
    Alt+j  i           the shell: start your program, run the tests
    Alt+h  i           back to the agent, and type

    Alt+z              this window alone on the screen, and back
    Alt+m              pick another doc, newest first
    Alt+e              scroll and search the agent's answer; again: type
    Alt+r              if you do want to see the code: what it changed

The docs window follows Markdown files at the top of the project and in
docs/ or doc/. It stays as it is while you are in it, and while it has
unsaved changes. Alt+m finds the .md files in every folder.

The sidebar is hidden to make room: Ctrl+b shows it. On a screen
narrower than 100 columns the agent starts alone; Alt+l shows the rest.

## Get docs worth reading

The agent only writes them if you ask. Put something like this into the
instructions file it reads (AGENTS.md, CLAUDE.md, GEMINI.md ...):

    Work in steps that I can test. After each step, update PLAN.md:
    what works now, how to try it, how it is built, what you decided.
    Commit, then stop and wait for me.

A step you do not like: tell the agent to revert that commit.

## Which folder

Without one, :vibe works where the workspace you are in does. With one,
the agent, its docs, the shell, Ctrl+f and git are all in that folder,
and the workspace is named after it.

    :vibe ../a<Tab>    Tab completes folders; again: looks inside

The path is relative to the window you are in, as for :e. If a folder
has the name of an agent, end it with a slash: `:vibe claude/`.

## Which agent

Without a name, :vibe takes $SOAP_AGENT (`export SOAP_AGENT=claude` in
your shell's startup file), else the first one it finds installed: agy,
antigravity, claude, codex, gemini ...

The command is typed into a shell, so aliases work, and the shell is
still there when the agent ends. Everything else is a normal workspace:
:q closes a window, :ws! close all of it (:wiki windows).

## Several agents

One :vibe each, and Alt+i / Alt+u between them. Agents in one folder
overwrite each other's work: give each a copy of the project.

    git worktree add ../app-login -b login      (in a shell)
    :vibe ../app-login                          an agent in it

The top bar marks a workspace with ! when its agent waits for you.
Alt+w lists them all with the last thing each one said; a number goes
there (:wiki windows, "What needs me?").

## Change it yourself

In src/vibe.c: the sizes are the numbers at the top, the three windows
are made in arrange(), the folders with docs are places[] in
newest_doc(). The agents soap knows are agents[] in src/turn_watch.c.
