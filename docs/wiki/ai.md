# AI — talk to a language model in its own workspace

`:ai` opens a chat with a model from Anthropic, or from any server that
speaks the OpenAI "chat completions" format: OpenRouter, or a local
llama.cpp, Ollama or vLLM. The answer streams in while you go on editing. The model can look
things up in your project and edit a copy of it; you accept or reject
its edits one by one (STAGE mode). Or it only reads and writes you a
plan (PLAN mode). In a git repository your own files change only when
you accept something. It can run the commands you allow in
ai.conf, such as `make test`, and asks you first if you want that.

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
    i              write in the Prompt (bottom left); Enter is a new line
    Esc, Enter     send it: in NORMAL, Enter in the Prompt sends
    Ctrl+c         stop the answer or the command; then say how to go on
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
    gam            switch between STAGE and PLAN mode; :ai stage and
                   :ai plan go to one of them
    gac, :ai context  show or hide what is pinned
    za             in the Transcript: open or close a tool call
    :ai log        every tool call with all of its output

The Prompt's title bar shows these keys. In INSERT, Enter never sends.

The Transcript (top left) is read-only: search it with /, copy with v
and y. Each turn starts with a line: "── you ──" or "── ai · model ──".
Its title bar says "streaming" while an answer comes in. While its
cursor is at the bottom it follows the answer; move or scroll up and it
stays where you are, G follows again.

The right side shows the file you were in when you typed :ai. It is the
same file, not a copy: edits and u work in both windows. Without a file
the conversation has the whole width until you open one. Files opened
from the conversation appear on the right; :wiki, :make, K, :grep and
the AI's own windows (Plan, diff, log, :ai inspect) share one window there,
below the file. q closes it.

After an error, Enter in the empty Prompt goes on from there. u in the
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

In STAGE mode (how soap starts) the model has more tools: edit_file,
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
    gal            accept everything: :ai land
    gax, gax       drop everything: :ai drop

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

The model has a tool run_cmd for the commands that `[exec]` in ai.conf
lists. A command belongs to an entry if it starts with the same words:

    [exec]
    allow = git status, git diff, git log    # run at once
    ask   = make                             # you are asked each time
    deny  = git push                         # never
    plan  = git status                       # also in PLAN mode

deny beats ask, ask beats allow, and what is not listed is refused. In
PLAN mode only what is under both plan and allow can run; an empty plan
means nothing. Without any entry the model has no such tool.

When it asks, the two bottom rows show exactly what would run:

     RUN?  make test
    [y] run once  [a] allow session  [n] deny

    y              run it this time
    a              and do not ask again about exactly these words, until
                   `:ai clear` or until soap closes
    n, Esc         no; the model is told and goes on without it
    Ctrl+c         no, and stop the whole turn
    v              if it is too long for the row: show all of it. j and k
                   move; y and a work once you have seen the end

These keys are fixed, and all others do nothing. The question comes only
while the AI workspace is on the screen in NORMAL; until then the status
bar says "asks!" and the top bar marks the workspace: [2: ai !]. Keys
pressed just as it appears do not count, so a y meant for something else
is no answer.

Quotes in the row show where a word begins and ends: 'a b' is one word.
There is no shell. A command with ; | & < > ` or $( in it, or with a
line break, is refused, even inside quotes, and * or $HOME stay as they
are. To run something longer, put it into a script or the Makefile,
read it, and allow that.

An allowed command asks all the same if one of its words points outside
the project (/etc/x, ~/x, ../x, or a link that leads out), names a file
the model may not see (.env), or looks like an output file (-o x,
--output=x).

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
have written. Links
made by a command, options such as -I/usr, and what a script does inside
are not looked at. `git -C . push` does not start with "git push": so
allow few, exact commands (git status) rather than whole programs (git).

## The Plan

In PLAN mode (gam) the model cannot propose edits. The last answer of
each turn goes into the Plan window. Edit it like any text: the model
gets your version with the next message.
Its next answer replaces it; u brings yours back. Then gam and "do it":
in STAGE mode the Plan goes along, and again when you change it, until you empty it. The
Plan is not a file; to keep it, copy it into one.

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
status bar shows [AI:STAGE model · 3ctx · ~12k tok · 4hunks] with a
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
it answers if it has a model, else the first [model.NAME] does. The roles
scout, builder and reviewer are checked but not used yet.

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
Not every server says so. A switch between STAGE and PLAN, another model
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
