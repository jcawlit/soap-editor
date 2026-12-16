# AI — talk to a language model in its own workspace

`:ai` opens a chat with a model from any server that speaks the OpenAI
"chat completions" format: OpenRouter, or a local llama.cpp, Ollama or
vLLM. The answer streams in while you go on editing. The model can look
things up in your project and write you a plan (PLAN mode). It cannot
change files or run commands.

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
    Ctrl+c         stop the answer; then say how to go on
    gas, :ai send  send it too, from any window of the AI workspace
    :ai inspect    show exactly what would be sent now, and its size
    :ai clear      forget the conversation (the Prompt and pins stay)
    gam, :ai plan  show the Plan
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
the AI's own windows (Plan, log, :ai inspect) share one window there,
below the file. q closes it.

After an error, Enter in the empty Prompt goes on from there. u in the
Prompt brings back the text you sent.

## What the model looks up

It has three tools: read_file, search_grep and list_files. It sees your
unsaved edits. Each use is one line in the Transcript:

    ▸ read_file src/main.c:1-80 (80 lines)

`za` on it shows what the model got, `za` again hides it. Results over
16 KiB are cut in the middle; `:ai log` has all of them. After 50 steps
it pauses; Enter in the empty Prompt lets it go on.

## Show it something yourself

Write these in the Prompt. What they name is pinned: it goes with every
message until you drop it.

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

## The Plan

The last answer of each turn also goes into the Plan window (gam). Edit
it like any text: the model gets your version with the next message.
Its next answer replaces it; u brings yours back. The Plan is not a
file; to keep it, copy it into one.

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
from a terminal. Global git ignore files and .git/info/exclude are not
read.

You can close the windows or work in another workspace meanwhile. The
status bar shows [AI:PLAN model · 3ctx · ~12k tok] with a moving sign while text
arrives; the number is about how long the conversation is. The top bar
marks the workspace: ✓ the answer is complete, ! it failed. Nothing is
saved: the conversation is gone when soap closes.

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

    [privacy]
    proxy_url      send everything through this proxy: http://,
                   https:// or socks5h:// (which also hides the server's
                   name from your network)
    scrub_secrets  not available yet; true is refused

    [exec]         allow, ask, deny, plan: for running commands, which
                   the AI cannot do yet. The file is checked already.

A project can have its own .soap-ai.conf in the folder soap started in.
It can only make [exec] stricter (ask and deny); anything else in it is
an error, so a project you downloaded cannot redirect your messages.

## Where your key and text go

- The key goes to curl through a pipe. It is never in a file, in the
  process list, in soap's windows or in `:ai inspect`.
- With a key set, http:// is refused unless the server is this computer.
- Redirects are not followed, and ~/.curlrc is ignored.
- Control characters in an answer are replaced, so a model cannot send
  commands to your terminal.

## Change it yourself

- Keys: `:keys`, follow (Enter), ai_send (gas), quit_hint and ai_stop
  (Ctrl+c in NORMAL and INSERT), ai_mode (gam), ai_context (gac),
  ai_fold (za). The title bar shows what you choose
  (:wiki keybindings).
- What the model is told first: ai_chat_system() in src/ai_request.c.
- A new tool: a function and a row in tools[] in src/ai_tools.c. Reach
  files only through src/ai_fs.h, which enforces the rules above, and
  add a test to tests/test_ai_tools.c.
- The built-in list of secret files: secrets[] in src/ai_policy.c.
- Limits: the top of src/ai_tools.c, AI_STEPS_MAX in src/ai.h,
  AI_PIN_BYTES in src/ai_context.h.
- A new @mention: pin_mention() in src/ai_mention.c.
- A new :ai subcommand: write sub_xxx() in src/ai_cmd.c and add a row to
  subs[]; Tab completes it.
- A new setting: the settings table in src/ai_config.c, the template
  above it, and a test in tests/test_ai.c.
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
- How it works: curl's three pipes are in the poll() of src/main.c.
  ai_pump() reads them, ai_sse.c finds the events, src/ai_agent.c adds
  them to the conversation (src/ai_chat.c), runs the tools one by one
  and asks again.
- Try it without a server: tests/test_ai_help.c writes a fake curl.
