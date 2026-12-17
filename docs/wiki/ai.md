# AI — talk to a language model in its own workspace

`:ai` opens a chat with a model from Anthropic, or from any server that
speaks the OpenAI "chat completions" format: OpenRouter, or a local
llama.cpp, Ollama or vLLM. The answer streams in while you go on editing. The model can look
things up in your project, answer questions, and write a Mission Brief:
what to change, where, and how to check it (SCOPE mode). Then it carries
the Brief out in a copy of your project, and you accept or reject its
edits one by one (RUN mode). In a git repository your own files change
only when you accept something. It can run commands such as `make test`
there, and asks you first about anything outside the Brief's scope.

## Set it up

1. Install curl (soap runs it to talk to the server).
2. `:ai` writes ~/.config/soap/ai.conf and opens it. Set `model` to a
   name your server knows, then :w.
3. Put your API key in the environment, not in the file, and start soap
   from that shell:

       export OPENROUTER_API_KEY=...

4. `:ai` again opens the AI workspace.

For a local server that needs no key:

    [provider]
    base_url    = http://localhost:8080/v1
    model       = my-model
    api_key_env =

## Use it

    :ai            open the AI workspace, or go back to it
    i              write in the Prompt
    Enter          send it, while you type or in NORMAL; Esc goes to
                   NORMAL in the Prompt, with all of Vim's keys
    \ Enter        a new line: the \ goes; also Ctrl+j and Alt+Enter
    Ctrl+c         stop the answer or the command; then say how to go on
    send, while it works   steer it: what you send is queued, shown as
                   "↳ queued steer: ...", and goes with its next request.
                   If it finishes first, it answers that next; Ctrl+c
                   puts the text back in the Prompt
    gas, :ai send  send it too, from any window of the AI workspace
    :ai inspect    show exactly what would be sent now, and its size
    :ai clear      forget the conversation (the Prompt and pins stay);
                   :ai! clear also drops edits you have not reviewed
    :ai diff       review the edits it proposes
    gal, :ai land  accept all of them
    gax, :ai drop  throw all of them away; it asks for a second time
    :ai resume     go on with edits that an earlier soap left
    :ai cleanup    remove copies that were left and have no edits;
                   :ai! cleanup also those that have
    gam            switch between SCOPE and RUN mode; :ai scope and
                   :ai run go to one of them
    :ai brief      show the Mission Brief
    Enter, empty   in SCOPE mode with a Brief: launch it (Go); also /go
                   in the Prompt, or :ai go
    /run TASK      in the Prompt: do TASK at once in RUN mode

More /commands in the Prompt; a /word that is none of them is sent as
text:

    /go            launch the Brief
    /land, /drop   land or drop all its edits, as gal and gax
    /compact       older tool results go to the model as one line each
                   from now on (the Transcript keeps them)
    /model NAME    ask [model.NAME] of ai.conf from now on, in every mode;
                   /model alone goes back to what ai.conf says
    /term          a terminal in the folder where the AI works
    /spawn ROLE GOAL  another agent works on GOAL at once (Several
                   agents, below)
    gac, :ai context  show or hide what is pinned
    za             in the Transcript: open or close a tool call
    :ai log        every tool call with all of its output

The Prompt's title bar shows these keys.

## The Flight Deck

The AI workspace has three parts:

    ┌ Mission & Map ┬ viewer: the Spotlight, a file or a tool ┐
    │               ├──────────────────────────────────────────┤
    │               │ Transcript                               │
    │               ├──────────────────────────────────────────┤
    │               │ Prompt                                   │
    └───────────────┴──────────────────────────────────────────┘

    gm             show or hide Mission & Map

Below 120 columns the sidebar and Mission & Map are hidden: the viewer
and the conversation have the whole width, and gm brings the Mission
back.

## Mission & Map

The left side shows the Brief at a glance: the mode (with the requests
the launched mission has used, [RUN 4/25]), the title, where the model may
write and what it may run, the tokens, the steps and the map. Below it,
Explored / Touched: the files the model read (R) or changed (M) and the
commands it ran (T), the newest first.

    Enter          on a file there or in the map: show it in the
                   Spotlight; it stops following until f
    e              edit the Brief
    f              follow the AI again in the Spotlight, or stop

With several agents, the Squad comes first: a line for each, with what
it does and the tokens since its launch, and the Mission below it is the
one in focus. The Transcript, the Spotlight, the diff and the Prompt are
that agent's too; the status bar names it ([AI #2 search:RUN ...]).

    SQUAD (2 at work)   16.0k
    ▸1 lead       · idle
     2 search     8.4k  ▶ at work, step 2/3
     3 audit      ○ waits for search
     4 builder4   ? asks to run a command

    ▶ at work   ? asks to run a command   ○ waits   ✓ done
    ✗ failed or stopped   · idle

    1-6            in the Mission: that agent in focus
    Enter          on its line: the same

## The Spotlight

When the model reads, outlines, edits or writes a file, the Spotlight
shows that file at that line, as the model has it in its copy of the
project, with its reason in the title bar ("Follow: ON · name it"). In a
git repository the gutter marks the lines that differ from your own
file: what landing would change. The Spotlight takes the viewer, but not
from the window you are in, the diff, the Brief, a terminal or a file
with unsaved edits.

    move in it     it stops following: "Follow: PAUSED"
    f              in the Spotlight: follow the AI again, or stop
    :ai follow     the same from anywhere

The Transcript is read-only: search it with /, copy with v
and y. Each turn starts with a line: "── you ──" or "── ai · model ──".
Its title bar says "streaming" while an answer comes in. While its
cursor is at the bottom it follows the answer; move or scroll up and it
stays where you are, G follows again.

The viewer shows the file you were in when you typed :ai. It is the
same file, not a copy: edits and u work in both windows. Without a file
it shows the Spotlight. Files opened from the conversation or the
Mission go to the viewer, never over them; :wiki, :make, K, :grep and
the AI's own windows (Brief, diff, log, :ai inspect) share one window
there, below a file. q closes it.

After an error, Enter in the empty Prompt goes on from there (before it
launches anything). u in the
Prompt brings back the text you sent.

## What the model looks up

It sees your unsaved edits, until it starts to edit itself: from then
on it sees its own copy (see "Review its edits"). Its
tools for this:

    read_file      up to 300 lines of a file, with their numbers
    file_outline   the functions, types, classes or headings of a file
                   and their lines: C, C++, Python, JavaScript,
                   TypeScript, Rust, Go, shell, Markdown
    search_grep    a text or a regular expression in all files; with
                   lines around it, or only the names of the files
    list_files     the files; folders deeper than 4 are only counted

Each use is one line in the Transcript, with the reason if the model
gives one:

    ▸ read_file src/main.c:1-80 (80 lines) · see how it starts

`za` on it shows what the model got, `za` again hides it. Results over
25 KiB are cut in the middle; `:ai log` has all of them. After 50 steps
it pauses; Enter in the empty Prompt lets it go on.

A model that thinks before it answers gets a line "▸ thinking (12
lines)"; za opens that too.

## Show it something yourself

Write these in the Prompt. What they name is pinned: it goes with every
message until you drop it. The model gets each item once, and again with
your next message if it has changed since. Dropping one takes it out of
what is sent from then on.

    @src/main.c    a file, read again for each message
    @"my file.c"   the same for a name with spaces
    @output        a copy of the last :make, :grep or :run window
    @term          a copy of a terminal: the one that printed last
    #selection     select text (v or V), then type `:ai`

Paths start in the project: the folder at the top of the sidebar.
Text in `backquotes` is never looked up.

`gac` lists what is pinned; dd drops the item under the cursor, q or
`gac` brings back the window that was there. The status bar counts them:
3ctx. Of each item at most 64 KiB are sent, its start and its end.

## Review its edits

In RUN mode the model has more tools: edit_file,
write_file (a new file, or all of one) and delete_file. It does not use
them on your files. Before its first edit or command, soap makes a copy
of the project, a git worktree, and the model works there. The status
bar counts what is waiting (4hunks). `:ai diff` shows it:

    ]c  [c         next, previous hunk
    a              accept this hunk
    A              accept the whole file
    x              reject this hunk
    r              reject it, and say why: the place is written into the
                   Prompt and you go on typing there
    gf, Enter      open your file at this line; :ai diff comes back
    q              close the window; nothing is lost
    L, gal         land everything that is left: :ai land, /land
    X X, gax gax   drop everything, asking first: :ai drop, /drop;
                   :ai! drop does not ask

What you accept is written into your files on disk, and open windows
follow. It is not staged: look at it with `git diff`, or in the sidebar.
Your index, your branches and your stash are never changed.

Did you change the file meanwhile? Changes in other places go together.
In the same place you get both, between <<<<<<< and >>>>>>>, and soap
names the files: resolve them, then reject the hunk with x, or use gax
when all is done. If a file has unsaved edits, soap asks you to :w first.

Good to know:

- The copy starts from your files as they are on disk, also what you have
  not committed. Files that git does not know yet (`git add` them) and
  unsaved edits are not in it; the Transcript names them.
- What git ignores is not in it either. If your build needs a folder such
  as node_modules, name it under `[worktree] link` in ai.conf: the copy
  gets a link to yours. Submodules are empty.
- Without edits that wait, each message starts from a new copy.
- soap closed, or crashed, with edits that wait? They are kept. `:ai`
  then says [1 saved worktree · :ai resume / :ai cleanup]. The copies are
  in ~/.cache/soap/wt (or $XDG_CACHE_HOME/soap/wt).
- A file that has no hunks to show (it is binary, or only its mode is
  new) has a line that starts with \, and goes as a whole.
- ␍ at the end of a line is a Windows line end.
- The model cannot edit .gitignore, .aiignore or .soap-ai.conf. Your own
  .aiignore counts in the copy, too.

### Without git

In a folder that is no git repository, or has no commit yet, there is no
copy: the model changes your files directly, and the status bar says
"no-git: snapshot". soap remembers how each file was. `:ai diff` and its
keys work the same: x takes a hunk back, a keeps it, gax takes back all.
A file that you, or a command, changed after the model is left out of
gax. soap remembers this only until it closes, and does not know what a
command changed or deleted in other files.

## Let it run commands

The model has a tool run_cmd. It writes a command line, and /bin/sh runs
it in the model's copy of the project, so pipes, && and ; work:

    make test 2>&1 | tail -20
    make && ./soap --version

Each program in the line must be in scope; what is not asks you first.
In scope is what `[exec]` in ai.conf allows, and what starts like one of
the `run` entries of the Mission Brief (`run = make, make test`). After a
| filters that only read need neither: head, tail, grep, rg, wc, sort,
uniq, cut, tr, cat, nl, tee, sed -n and awk (not with -i, -o, -f,
system() and the like, which make them do more).

    [exec]
    allow = git status, git diff, git log    # run at once
    ask   = make install                     # you are asked each time
    deny  = git push                         # never
    plan  = git status                       # also in SCOPE mode

An entry matches a command that starts with the same words. deny beats
ask, ask beats allow. Without `[exec]` entries or Brief `run` entries
the model has no such tool.

Whatever ai.conf and the Brief say, a line asks you first if

- it reaches the network or another machine: curl, wget, ssh, scp, sftp,
  rsync, nc, socat, ftp, telnet, gh, docker, podman, git push, git remote,
  npm publish, cargo publish (also behind env, xargs, timeout ...)
- it wants more privileges: sudo, su, doas
- a word or a > < file points outside the project: /etc/x, ~/x, ../x,
  or a link that leads out (> /dev/null is fine)
- it names a file that may hold secrets (.env, *.pem, *.key, id_*,
  .netrc), or one the model may not see; also through a pattern such as
  *.log or .*
- it uses what soap does not follow: $VAR, $( ), backquotes, ( ), a
  lone &, here-documents, a # comment

Characters that would make the line look like something else (control
characters, right-to-left marks, zero-width spaces) are refused.

When it asks, the two bottom rows show exactly what would run, and why:

     RUN?  pytest -x tests/
    [y] run once  [s] add to mission scope  [n] deny  ·  it is not in the mission's run scope

    y              run it this time
    s              run it, and add the program to the Brief's run entries
                   (pytest; cargo test for programs with subcommands), so
                   that it does not ask again; only when that is the only
                   reason it asks. :ai clear forgets it
    n, Esc         no; the model is told and goes on without it
    Ctrl+c         no, and stop the whole turn
    v              if it is too long for the row or has several lines:
                   show all of it. j and k move; y and s work once you
                   have seen the end

These keys are fixed, and all others do nothing. The question comes only
while the AI workspace is on the screen in NORMAL; until then the status
bar says "asks!" and the top bar marks the workspace: [2: ai !]. Keys
pressed just as it appears do not count, so a y meant for something else
is no answer.

In SCOPE mode commands run in your own files:
only what `[exec]` lists under both plan and allow, read-only filters
after a |, nothing that writes a file and no shell syntax beyond quotes.

A command runs in the model's copy of the project and sees its edits, so
the model can build and test them before you look. What the command
writes is an edit like the others. Without git it runs in your own
folder and sees the files on disk; if you have unsaved edits, the
question says "not on disk" and the result begins with their names:

    [soap: ran on the files on disk, without the unsaved edits in src/a.c]

Commands run in the background, one at a time, without input. The result
begins with how it ended and how long it took, [exit 0 · 0.6s]; of long
output the model gets the start and the end (12 KiB), and `:ai log` has
all. After 10 minutes a command is stopped. Ctrl+c stops it with everything
it started. The model then knows what had been printed so far and that
you interrupted it, so just write what to do instead and send.

This is a check, not a sandbox. A program you allow can do all that you
can do, also outside the copy, and make or a test runs code the model may
have written. The API key is not in its environment. Links
made by a command, options such as -I/usr, and what a script does inside
are not looked at. `git -C . push` does not start with "git push": so
allow few, exact commands (git status) rather than whole programs (git).

## The Mission Brief

In SCOPE mode (gam, :ai scope) the model reads and answers, but cannot
edit. When you ask for a change, it writes the Mission Brief with its
tool update_brief, and the Brief window (:ai brief) shows it:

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

    write    where edits may go: globs as in list_files ("*.c" in any
             folder, "src/" all in it). Empty: anywhere in the project
    run      commands that run without asking; an entry matches what
             starts with its words (make matches make test)
    budget   requests to the model and tokens for the mission, from its
             launch; default 25 steps, 80k tok. Tokens count what the
             server read anew and wrote, not what it still had
    model    a [model.NAME] of ai.conf for RUN mode; else [roles] builder
    base     accepted, used by later versions

A Brief can split the work between agents, each in a section after the
map:

    [agent.search]
    role   = builder
    write  = src/ai_search.c, tests/test_ai_tools.c
    steps  = Add POSIX regex, Add tests

    [agent.audit]
    role   = reviewer
    after  = search

    role     builder (edits, in a worktree of its own), reviewer or
             scout (both only read)
    steps    its steps, separated by commas
    after    agents it waits for
    mode     compete: its write may overlap another builder's, for two
             approaches to the same task
    model, write, run, budget
             its own; else the Brief's

Go starts each section as an agent of its own (Several agents, below);
the lead stays to talk to. One with `after` starts when those are done,
with what they changed in its first message; if one of them failed, it
does not start, and says why. Builders write in places of their own: Go
refuses two that share a file, a folder or a pattern, and names them,
unless one says mode = compete. At most 5 sections.

Edit it like any text, with all of Vim: what you write counts from the
next request on. If a line has an error, soap says which, and the last
Brief without errors counts until you fix it. The model gets your version
with your next message. An answer never replaces the Brief.

## Several agents

Up to 6 agents can work at once, the one you talk to first (#1, the
lead) too. Each has its own conversation, Transcript, worktree, commands
and budget; they share the Prompt, which goes to the agent in focus.

    /spawn ROLE [--model=NAME] [--compete] GOAL
                   a new agent starts on GOAL with the Brief's scope:
                   builder (edits, in a worktree of its own), reviewer
                   or scout (both only read). --model a [model.NAME];
                   else [roles] says. Two builders that may write the
                   same files are refused unless --compete

Most words of the Prompt are for the agent in focus; these name others:

    /land #N, /drop #N, /term #N
                   land, drop or open a terminal in the worktree of
                   agent N (or its name: /land search)
    /land all      every agent's edits, from #1 on, one after another;
                   the first that cannot land (a conflict, an agent at
                   work) stops it, and soap says what landed before
    @all NOTE      every agent at work gets NOTE with its next request

An agent that is not in focus and asks to run a command waits for you
and says so, while the others go on: put it in focus (1-6 in the
Mission) and answer it.
Ctrl+c stops the agent in focus. A soap that is killed takes every
agent's command with it.

## Launch it

soap starts in SCOPE mode. Ask a question and the model answers it; ask
for a change and it writes the Brief, then stops. Read and edit the
Brief, then press Enter in the empty Prompt (or send /go, or :ai go).
That is Go: soap switches to RUN mode and the model starts anew. Its
first request holds only the system text, the tools, and the Brief with
its map; the conversation so far stays in the Transcript, but is not
sent. Pinned items go with your next message. Go on talking to it as
usual: the mission's conversation continues.

For a small task, /run TASK skips the Brief: it launches at once, with
TASK as the Brief's title if the Brief is empty, and the Brief's scope
as it is (empty: anywhere, and the commands ai.conf allows).

When the mission has spent its budget, the turn stops and says so.
Raise `budget` in the Brief, then Enter in the empty Prompt goes on.
`:ai clear` ends the launch; the Brief stays.

In RUN mode (gam, :ai run) the Brief is the scope: edit_file, write_file
and delete_file refuse a file outside `write`, and run_cmd asks about a
command outside `run`. The model marks its progress, [>] for the step it
works on, [x] for one that is done, [!] for one that failed, and adds to
the map, but cannot change the scope. The Brief is not a file; to keep it,
copy it into one. `:ai clear` keeps it.

## What the model cannot see

- Anything outside the project, also not through a link.
- .git, and what .gitignore ignores.
- Files that usually hold secrets: .env*, *.pem, *.key, id_*, .netrc
- What a file named .aiignore lists. It is written like .gitignore and
  has the last word: `!` there allows something again (a `!` in
  .gitignore does not open a secret file):

      private/
      !.env.example

  soap says so in the Transcript when a file that usually holds secrets
  was sent because of such a line.

This is for tools and @mentions. It does not look inside files: a
password in src/main.c is sent with it, and so is all you select or pin
from a terminal. What a command prints is sent too. Global git ignore
files and .git/info/exclude are not read.

You can close the windows or work in another workspace meanwhile. The
status bar shows [AI:RUN model · 3ctx · ~12k tok · 4hunks] with a
moving sign while text arrives; the tokens are about how long the
conversation is. The top bar marks the workspace: ✓ the answer is
complete, ! it failed or asks to run a command. The conversation is gone
when soap closes; edits that wait are kept.

## Settings — ~/.config/soap/ai.conf

It is read again for every message, so :w is enough.

    [provider]
    base_url       the server's address up to, not including,
                   /chat/completions
    model          required; soap does not choose one
    api_key_env    the NAME of the variable that holds the key;
                   empty: no key is sent
    max_tokens     the longest answer (it says so when cut off)
    tools          true; false for a model that cannot use tools: it then
                   sees only what you send
    api            openai (chat completions, which most servers speak) or
                   anthropic
    thinking       0, adaptive, or a number of tokens; see below

    [worktree]
    link           ignored folders that commands need, such as
                   node_modules: names with commas

    [privacy]
    proxy_url      send everything through this proxy: http://,
                   https:// or socks5h:// (which also hides the server's
                   name from your network)
    scrub_secrets  not available yet; true is refused

    [exec]
    allow, ask, deny, plan   which commands may run: lists with commas,
                   see "Let it run commands" above

[provider] describes one server and one model. For more, give them names:
a server is [provider.NAME], a model [model.NAME] with the name of its
server, and [roles] says which model answers. NAME has letters, digits,
- and _.

    [provider.claude]
    api         = anthropic
    [provider.local]
    base_url    = http://localhost:8080/v1

    [model.code]
    provider    = claude
    model       = claude-sonnet-4-6
    max_tokens  = 16384
    thinking    = 4096
    [model.fast]
    provider    = local
    model       = my-model

    [roles]
    default     = code

With api = anthropic, base_url and api_key_env may be left out: they are
https://api.anthropic.com/v1 and ANTHROPIC_API_KEY. Other named servers
need a base_url, and send no key unless api_key_env names one. The plain
[provider] is the server and the model called "default". Without [roles]
it answers if it has a model, else the first [model.NAME] does. builder
answers in RUN mode, unless the Brief names a model; scout and reviewer
are checked but not used yet.

thinking only counts with api = anthropic, where newer Claude models take
only adaptive and the older ones (before 4.6) only a number. A number must
be less than max_tokens.

A project can have its own .soap-ai.conf in the folder soap started in.
It can only make [exec] stricter (ask and deny); anything else in it is
an error, so a project you downloaded cannot redirect your messages.

## What it costs, and how soap keeps it low

Every request holds the whole conversation, but servers keep the start of
the last one for some minutes and charge much less for what is still the
same. So soap only adds at the end: changed files come again with your
next message, and earlier text stays as it was. The status bar shows how
much of the last request the server still had: ~8.4k tok (87% cached).
Not every server says so. A switch between SCOPE and RUN, another model
or a dropped pin starts anew.

Old results of these tools, and of run_cmd, are replaced by one line in
what is sent, "[Earlier read_file src/a.c:1-80 (80 lines) omitted —
re-read if needed]". The newest four always stay whole, and so do older
ones until eight can go at once, because each such change makes the
server read the rest again. The Transcript and `:ai log` keep everything.

## Where your key and text go

- The key goes to curl through a pipe. It is never in a file, in the
  process list, in soap's windows or in `:ai inspect`. Commands the
  model runs do not get the variable.
- With a key set, http:// is refused unless the server is this computer.
- Redirects are not followed, and ~/.curlrc is ignored.
- Control characters in an answer are replaced, so a model cannot send
  commands to your terminal.

## Change it yourself

- Keys: `:keys`, follow (Enter), ai_send (gas), quit_hint and ai_stop
  (Ctrl+c in NORMAL and INSERT), ai_mode (gam), ai_context (gac),
  ai_land (gal), ai_drop (gax),
  ai_fold (za). The title bar shows what you choose
  (:wiki keybindings).
- What the model is told first: ai_chat_system() in src/ai_request.c.
- A new tool: a function and a row in tools[] in src/ai_tools.c. Reach
  files only through src/ai_fs.h, which enforces the rules above, and
  add a test to tests/test_ai_tools.c.
- The keys in the review: keys[] at the end of ai_review_action() in
  src/ai_review.c. They follow your own keys: if you move append from a
  to another key, that one accepts.
- The model's copy: ai_worktree_open() in src/ai_worktree.c makes it,
  src/ai_land.c brings edits into your files, src/ai_snapshot.c is for
  folders without git, src/ai_work.c has gal, gax and what they say. Try
  changes with tests/test_ai_worktree.c, which makes real repositories.
- Lines around a change: AI_DIFF_CONTEXT in src/ai_diff.h.
- The built-in list of secret files: secrets[] in src/ai_policy.c.
- What a command may contain: bad_command() there. When an allowed one
  asks: ai_policy_exec() there and names_hidden() in src/ai_exec.c. Add
  a line to the tables in tests/test_ai_exec.c.
- The question and its keys: ai_approve_key() in src/ai_approve.c. Time
  and size limits of commands: the top of src/ai_run.h.
- Limits: the top of src/ai_tools.c, AI_STEPS_MAX in src/ai.h,
  AI_PIN_BYTES in src/ai_context.h.
- What ages: ageing[] in src/ai_age.c; how much, and how often:
  AI_AGED_KEEP and AI_AGED_BATCH in src/ai_chat.h.
- Another format of requests: one function like ai_request_claude() in
  src/ai_request_claude.c, its events in src/ai_event.c, its path and
  key header in src/ai_transport.c.
- A language for file_outline: a row in languages[] in src/ai_outline.c,
  with its keywords or a function that looks at one line.
- A new @mention: pin_mention() in src/ai_mention.c.
- A new :ai subcommand: write sub_xxx() in src/ai_cmd.c and add a row to
  subs[]; Tab completes it.
- A new setting: set_xxx() and a row in ai_settings[] in
  src/ai_settings.c, the template in src/ai_config.c, and a test in
  tests/test_ai.c. Which model is asked: src/ai_models.c.
- Change what is sent or shown (remove names, log, translate): fill in
  AiMiddleware (src/ai_transport.h) in ai_session_start(), src/ai.c.
  before_send gets the whole JSON and can refuse it; after_delta gets
  each piece of the answer. `:ai inspect` shows the result of before_send.
- Window sizes: CHAT_WIDTH, PROMPT_HEIGHT and so on at the top of
  src/ai_ui.c; build() makes the windows, ai_ui_tool_window() decides
  where tools go.
- The line before each turn: put_rule() in src/ai_chat_text.c; its colour:
  is_turn() in src/syntax_md.c.
- The status bar and the title bars: src/ai_bars.c. Line numbers in the
  conversation: editor_gutter_width() in src/editor.c.
- How it works: the pipes of curl, or of a command, are in the poll() of
  src/main.c. ai_pump() in src/ai_poll.c reads them, ai_sse.c finds the
  events, src/ai_agent.c adds them to the conversation (src/ai_chat.c),
  runs the tools one by one and asks again.
- Try it without a server: tests/test_ai_help.c writes a fake curl.
