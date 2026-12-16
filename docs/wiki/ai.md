# AI — talk to a language model in its own workspace

`:ai` opens a chat with a model from any server that speaks the OpenAI
"chat completions" format: OpenRouter, or a local llama.cpp, Ollama or
vLLM. The answer streams in while you go on editing. The model sees only
what you send it. It cannot read files, change them or run commands.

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
    :ai clear      forget the conversation (the Prompt stays)

The Prompt's title bar shows these keys. In INSERT, Enter never sends.

The Transcript (top left) is read-only: search it with /, copy with v
and y. Each turn starts with a line: "── you ──" or "── ai · model ──".
Its title bar says "streaming" while an answer comes in. While its cursor is at the bottom it follows the
answer; move or scroll up and it stays where you are, G follows again.

The right side shows the file you were in when you typed :ai. It is the
same file, not a copy: edits and u work in both windows. Without a file
the conversation has the whole width until you open one. Files opened
from the conversation appear on the right; :wiki, :make, K, :grep and
:ai inspect share one window there, below the file. q closes it.

To ask about code, select it (v or V) and type `:ai`. It is added to
the Prompt with its file name and line numbers.

After an error, Enter in the empty Prompt tries the same message again.
u in the Prompt brings back the text you sent.

You can close the windows or work in another workspace meanwhile. The
status bar shows [AI model · ~12k tok] with a moving sign while text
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
  (Ctrl+c in NORMAL and INSERT). The title bar shows what you choose
  (:wiki keybindings).
- What the model is told first: ai_chat_system() in src/ai_chat.c.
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
- The line before each turn: put_rule() in src/ai_chat.c; its colour:
  is_turn() in src/syntax_md.c.
- The status bar and the title bars: src/ai_bars.c. Line numbers in the
  conversation: editor_gutter_width() in src/editor.c.
- How it works: curl's three pipes are in the poll() of src/main.c.
  ai_pump() reads them, ai_sse.c finds the events, take_text() in
  src/ai.c adds them to the conversation (src/ai_chat.c).
- Try it without a server: tests/test_ai_ui.c writes a fake curl.
