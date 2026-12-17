# AI run — which commands the model may run, and when it asks you

In short: the model can run command lines (make test, pytest ...) in its
copy of the project, so it can build and test before you look. What the
Brief's `run` or ai.conf's [exec] allows runs at once; anything else,
and anything risky, shows RUN? and waits for y, s or n. Overview:
:wiki ai

## The question

     RUN?  pytest -x tests/
    [y] run once  [s] add to mission scope  [n] deny  ·  it is not in the mission's run scope

    y              run it this time
    s              run it and add it to the Brief's run (pytest; for
                   programs with subcommands, cargo test), so it does
                   not ask again. :ai clear forgets it
    n, Esc         no; the model goes on without it
    Ctrl+c         no, and stop the whole turn
    v              show a long line in full (j k move); y and s work
                   once you have seen the end

Only these keys work, and only while the AI workspace is on screen in
NORMAL. Until then the status bar says "asks!" and the top bar shows
[2: ai !]. Keys pressed just as it appears do not count.

## What runs without asking

    [exec]                                   # in ai.conf
    allow = git status, git diff, git log    # run at once
    ask   = make install                     # ask each time
    deny  = git push                         # never
    plan  = git status                       # also in SCOPE mode

And whatever starts like a `run` entry of the Brief. An entry matches a
line that starts with its words; deny beats ask beats allow. After a |,
read-only filters need neither: head, tail, grep, rg, wc, sort, uniq,
cut, tr, cat, nl, tee, sed -n, awk (not with -i, -o, -f, system()).
Without any entries the model has no command tool. In SCOPE mode only
what is in both plan and allow runs, in your own files, and nothing
that writes.

## What always asks

- the network: curl, wget, ssh, scp, rsync, nc, gh, docker, git push,
  npm publish ... (also behind env, xargs, timeout)
- more privileges: sudo, su, doas
- a path outside the project: /etc/x, ~/x, ../x, or a link out
- a file that may hold secrets (.env, *.pem, id_* ...), also by pattern
- what soap does not follow: $VAR, $( ), backquotes, ( ), a lone &,
  here-documents, # comments

Lines with control characters or invisible marks are refused.

## How it runs

/bin/sh runs it in the model's copy (pipes, && and ; work), in the
background, one at a time, with no input. What it writes is an edit like
the others. The result starts with [exit 0 · 0.6s]; the model gets the
start and end of long output (12 KiB), :ai log has all. After 10
minutes it is stopped; Ctrl+c stops it with all it started. Without git
it runs in your folder, on the files on disk.

This is a check, not a sandbox: an allowed program can do all you can,
and make or a test runs code the model wrote. Allow few, exact commands
(git status), not whole programs (git).
