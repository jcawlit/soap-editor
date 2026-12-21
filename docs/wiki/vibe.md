# Vibe — 2-pane Agent Cockpit: CLI agent + live code spotlight

In short: :vibe opens a calm 2-pane workspace with your CLI agent on the
left and a live Spotlight pane on the right that automatically shows
files and docs your agent touches. Use gs to send @file:line directly to
the agent, Alt+g to toggle between agent and code, and Alt+r to review
diffs.

    :vibe              your agent (see "Which agent")
    :vibe claude -c    this command instead
    :vibe ~/app        your agent, working in that folder
    :vibe ~/app codex  both

    ┌───────────────────┬───────────────────┐
    │                   │ live spotlight    │
    │   CLI agent       │ (code / docs)     │
    │                   │                   │
    └───────────────────┴───────────────────┘

## The workflow

    write, Enter       tell the agent what you want
    (it works)         files & docs it writes appear automatically on the right
    Alt+g              toggle focus between the agent and your code pane
    gs                 in NORMAL or VISUAL: send @file:line(s) straight to the agent
    gS                 in NORMAL or VISUAL: send @file:line(s) + fenced code block
    Alt+r              review all diffs the agent made (accept / reject hunks)
    Ctrl+t             open a shell split whenever you want one
    Alt+z              zoom this window alone, and back
    Alt+m              pick any Markdown doc, newest first
    Alt+e              scroll and search the agent's output; again to type

The spotlight pane follows both Markdown files (project root, docs/,
doc/) and git-modified source files. It never steals the window while
you are focused in it or have unsaved edits.

In :make or :grep output windows, gs sends the current diagnostic line
straight to the agent so it can fix errors in one keystroke.

The sidebar is hidden to make room: Ctrl+b shows it. On screens narrower
than 96 columns the agent starts zoomed; Alt+g or Alt+l shows the rest.

## Which folder & agent

Without a folder, :vibe uses the current workspace folder. With one,
the agent, spotlight, Ctrl+f and git all work in that folder, and the
workspace is named after it. Tab completes folders; end with a slash
(`:vibe claude/`) if a folder shares an agent's name.

Without a program, :vibe uses $SOAP_AGENT, else the first installed
agent from agy, antigravity, claude, codex, gemini.

## Several agents

Run one :vibe per task (or git worktree) and switch with Alt+i / Alt+u
or click the workspace bar. Alt+w lists every workspace and which agent
is waiting for you (`!`) or finished (`✓`).

## Change it yourself

In src/vibe.c: AGENT_WIDTH / SIDE_WIDTH set the split ratio, arrange()
builds the 2-pane layout, and send_context() formats gs / gS.
