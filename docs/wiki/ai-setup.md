# AI setup — ai.conf, servers and models, what it costs, where your text goes

In short: ~/.config/soap/ai.conf says which server and model to ask.
It is read again for every message, so :w is enough. The key stays in
the environment, never in the file. Overview: :wiki ai

## The simplest setup

    [provider]
    base_url    = https://openrouter.ai/api/v1
    model       = a model name your server knows
    api_key_env = OPENROUTER_API_KEY

Then `export OPENROUTER_API_KEY=...` and start soap from that shell.
For a local server that needs no key:

    [provider]
    base_url    = http://localhost:8080/v1
    model       = my-model
    api_key_env =

## Every setting

    [provider]
    base_url       the address up to, not including, /chat/completions
    model          required; soap does not choose one
    api_key_env    the NAME of the variable with the key; empty: no key
    max_tokens     the longest answer (it says so when cut off)
    tools          true; false for a model that cannot use tools
    api            openai (most servers) or anthropic
    thinking       0, adaptive, or a number of tokens (anthropic only:
                   newer Claude models take adaptive, older a number
                   below max_tokens)

    [worktree]
    link           ignored folders that commands need, e.g. node_modules

    [privacy]
    proxy_url      send everything through http://, https:// or
                   socks5h:// (which also hides the server's name)

    [exec]
    allow, ask, deny, plan   which commands may run (:wiki ai-run)

## Several servers and models

    [provider.claude]
    api         = anthropic
    [provider.local]
    base_url    = http://localhost:8080/v1

    [model.code]
    provider    = claude
    model       = claude-sonnet-4-6
    max_tokens  = 16384
    [model.fast]
    provider    = local
    model       = my-model

    [roles]
    default     = code
    builder     = code

With api = anthropic, base_url and api_key_env default to
https://api.anthropic.com/v1 and ANTHROPIC_API_KEY. The plain
[provider] is the model "default". Without [roles] it answers, else the
first [model.NAME]. builder answers in RUN mode unless the Brief names a
model; reviewer and scout answer for those agents (:wiki ai-squad).
/model NAME switches for this session. Names: letters, digits, - and _.

A project may have .soap-ai.conf in the folder soap started in. It can
only make [exec] stricter (ask, deny); anything else is an error, so a
project you download cannot redirect your messages.

## What it costs

Servers charge much less for the part of a request they saw last time,
so soap only ever adds at the end: changed files come again with your
next message, earlier text stays as it was. The status bar shows how
much was still cached: ~8.4k tok (87% cached). Switching SCOPE / RUN,
the model, or dropping a pin starts anew.

Old tool results are sent as one line ("[Earlier read_file src/a.c:1-80
omitted — re-read if needed]"). The newest four stay whole, and older
ones go eight at a time, since each change makes the server reread the
rest. /compact does it to all of them. The Transcript and :ai log keep
everything.

## What the model cannot see

- Anything outside the project, also not through a link.
- .git, and what .gitignore ignores.
- Files that usually hold secrets: .env*, *.pem, *.key, id_*, .netrc
- What .aiignore lists (written like .gitignore; `!` there allows a
  file again, and the Transcript says when a secret-looking file went).

This is for tools and @mentions; it does not look inside files. A
password in src/main.c goes with it, and so does what you pin from a
terminal or what a command prints.

## Your key

- It goes to curl through a pipe: never in a file, the process list,
  soap's windows or :ai inspect. Commands the model runs do not get it.
- With a key, http:// is refused unless the server is this computer.
- Redirects are not followed; ~/.curlrc is ignored.
- Control characters in answers are replaced, so a model cannot send
  commands to your terminal.
