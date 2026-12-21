# Changes — what changed in soap, newest first

Each entry says what changed and where to read more. Add one whenever
you change something you can see or use (:wiki wiki shows how).

## 2026-12-21 — director-cut: leaner core, themes, Vim ergonomics, 2-pane :vibe

- Removed: the 13k-line custom API-calling :ai subsystem, keeping soap
  fast, lean, and focused on modal editing + CLI-agent workspaces.
- New: 5 built-in 24-bit themes (:theme tokyo/warm/forest/rose/paper)
  and :set options (nu/nonu, rnu/nornu hybrid relative line numbers,
  wrap/nowrap, ts=N, et/noet), persisted in ~/.config/soap/settings.conf.
  See :wiki windows
- New: daily-driver Vim motions and edits: * / # word search, ? backward
  search, W/B/E WORDs, {/} paragraphs, zz/zt/zb scroll align, VISUAL o,
  ip/ap and i</a< text objects, m/' local marks, q/@ macros, s/S, ~,
  Ctrl+a/Ctrl+x, >>/<< indent (window resize moved to Alt+</>/+/-),
  :w <path> Save As, :x / :sp / :vsplit aliases, and auto-detected
  Makefile/Go literal tabs and 2-space indentation. See :wiki start
- New: syntax highlighting for Rust, Go, C++, YAML, TOML, SQL, HTML, CSS.
- Improved: :vibe is now a calm 2-pane Agent Cockpit (agent + live
  code/doc spotlight) with gs / gS to send @file:line or snippets
  straight to the agent and Alt+g to toggle focus. See :wiki vibe
- New: clickable workspace bar and sidebar, plus pane-confined SGR mouse
  highlighting that yanks on release (Shift+drag for native selection)
  and SSH-safe OSC 52 clipboard. See :wiki start

## 2026-12-20 — :vibe in a folder

- New: :vibe DIR works in that folder, :vibe DIR PROGRAM with that agent.
  Tab completes the folder, and the workspace is named after it. See
  :wiki vibe

## 2026-12-19 — :needs: which workspace waits for you

- New: Alt+w (or :needs) is a popup with every workspace: waiting for
  you, finished or at work, files to review, and the last thing it said.
  A number goes there. See :wiki windows
- For your own popups: the box of :tips is now separate from the tips.
  See src/popup.h

## 2026-12-19 — going to a window ends in NORMAL

- Changed: whichever window you go to (Alt+h/j/k/l, Alt+o, Alt+u, Alt+1
  ...), you arrive in NORMAL, in a terminal too. i types. Before, a window
  you had left while typing was typed into again. See :wiki windows
- A terminal in NORMAL keeps showing new output until you move the
  cursor. See :wiki terminal

## 2026-12-19 — :tips, and commenting lines out

- New: :tips is a popup with one tip at a time on how to get things done
  in soap, from any window; :tips WORD goes to one about that. Add your
  own in docs/wiki/tips.md. See :wiki tips
- New: gcc comments the line out or back in, gc the selected lines. See
  :wiki coding
- soap builds with GCC 11 again

## 2026-12-19 — :vibe, and no more Ctrl+\

- New: :vibe opens a workspace for working through an agent: the agent,
  the docs it writes (shown as soon as it writes them) and a shell to
  try the result. Alt+m picks a doc, newest first. See :wiki vibe
- From inside a terminal, and in every other mode: Alt+u / Alt+i go to
  the previous / next workspace, Alt+e stops typing (again: type on),
  Alt+; opens the : prompt. See :wiki windows
- The window you are in stands out: a bright title bar with a ▶, and the
  other windows are paler. See :wiki windows

## 2026-12-19 — review what your agent changed; nothing gets lost

- New: when an agent in a terminal stops, the top bar says how many files
  it changed, and Alt+r goes through them: a accepts, x rejects, u
  undoes. See :wiki review
- p pastes your last yank, also after a dd or x. What you deleted last is
  pasted with gp (gP before the cursor). See :wiki start
- p also pastes what you copied in another program, where soap can read
  the clipboard (wl-paste, xclip, xsel). See :wiki start
- Yanked text lights up for a moment. A long line that a terminal had
  wrapped is yanked as one line. See :wiki terminal
- Going back to a file brings back its undo history and cursor, also
  after it was in no window. See :wiki windows
- :q, :qa and :ws close refuse while a program still runs in a terminal;
  :q!, :qa! and :ws! close stop it. See :wiki windows
- If soap is cut off (connection lost, window closed, kill), unsaved text
  is put in safety and :recover brings it back. See :wiki start
- The AI mode (:ai) is paused: it stays as it is for now. See :wiki ai

## 2026-12-19 — windows with Alt, and keys.conf works again

- Fixed: a keys.conf with `newline = Enter C-j` was rejected as a whole,
  so that for example jj stopped working. Keys in your file now win over
  every key added later. See :wiki keybindings
- At startup a line of keys.conf that cannot be used is skipped, and the
  others apply. See :wiki keybindings
- Alt+h/j/k/l goes to the window on that side from every mode, also while
  typing. Moving the window itself is now Alt+Shift+h/j/k/l.
  See :wiki windows
- Alt+o goes back to the window you were in before, Alt+1..9 to a
  workspace, Alt+z shows one window on the whole screen. See :wiki windows
- A window you left while typing is typed into again when you return: no
  more i after going to a terminal. See :wiki windows

## 2026-12-17 — readable terminals, a sidebar per workspace

- Black or dark text in a terminal is lightened until you can read it
  on the background. See :wiki terminal
- Each workspace works in a folder of its own: :cd DIR, :cd (where the
  terminal is), :tabterm DIR, or C / - in the sidebar. The sidebar,
  Ctrl+f, :grep, git and new terminals follow it. See :wiki windows
- soap started in a soap terminal opens with its sidebar hidden
  (Ctrl+b shows it). See :wiki terminal
- The AI help is split into short pages: :wiki ai is the overview and
  cheat sheet; ai-setup, ai-deck, ai-brief, ai-review, ai-run, ai-squad
  and ai-hacking each explain one part. See :wiki ai

## 2026-12-17 — AI mode: the Flight Deck

- In the Prompt, Enter sends also while you type; \ Enter, Ctrl+j and
  Alt+Enter make a new line. /land, /drop, /compact, /model and /term
  join /go and /run. See :wiki ai
- In the AI's diff, L lands all that is left and X drops it all (it
  asks first). See :wiki ai-review
- The AI workspace is a Flight Deck: Mission & Map on the left, a viewer
  over the Transcript and the Prompt on the right. Below 120 columns the
  left side is hidden; gm shows or hides it. See :wiki ai-deck
- The Spotlight shows the file the AI reads or edits, at that line, with
  its reason and what differs from your file; move in it to stop it
  following, f to follow again. See :wiki ai-deck
- The Mission Brief can split the work between agents in [agent.NAME]
  sections; Go refuses builders that would write the same files.
  See :wiki ai-brief
- Go starts the Brief's [agent.NAME] sections as agents; a reviewer with
  after = starts when its builders are done, with their diffs.
  See :wiki ai-squad
- Several agents can work at once: /spawn starts one on a goal, with its
  own conversation, worktree and commands; one that waits for an answer
  does not stop the others. See :wiki ai-squad
- /land #N, /drop #N and /term #N act on one agent; /land all lands
  each agent's edits in turn and stops at the first conflict; @all NOTE
  steers every agent at work. See :wiki ai-squad
- With several agents the left side lists the Squad: what each does,
  its tokens, whether it waits or asks; 1-6 puts one in focus, with its
  Transcript, Spotlight and diff. See :wiki ai-squad
- Mission & Map shows the Brief at a glance and the files and commands
  the AI has been at; Enter shows one in the Spotlight, e edits the
  Brief. See :wiki ai

## 2026-12-17 — AI mode: missions and a scoped shell

- run_cmd runs a line with /bin/sh in the model's copy: pipes, && and ;
  work. Read-only filters after a | (head, grep, wc, sed -n ...) need no
  listing. See :wiki ai
- The network, sudo, paths outside the project, secrets and $VAR or $( )
  always ask first, whatever ai.conf allows. See :wiki ai
- The question has `s`: add the program to the mission's run scope, so
  that it does not ask again. It replaces `a` (allow session). See
  :wiki ai
- PLAN and STAGE are now SCOPE and RUN. In SCOPE the model writes a
  Mission Brief (:ai brief): title, write and run scope, budget, steps
  and a map of the code. You edit it as any text; it replaces the Plan,
  and answers no longer go into it. See :wiki ai
- In RUN the Brief is the scope: edits outside `write` are refused, and
  the model checks off its steps. :ai plan and :ai stage are now
  :ai scope and :ai run. See :wiki ai
- soap starts in SCOPE mode. Enter on an empty Prompt (or /go, :ai go)
  launches the Brief: the model starts anew with only the Brief. /run
  TASK launches a task at once. See :wiki ai
- The Brief's budget (steps and tokens) stops a mission that runs too
  long; its model line picks the model for RUN. See :wiki ai
- Steer it while it works: a message sent meanwhile is queued, shown in
  the Transcript, and goes with its next request. See :wiki ai

## 2026-12-16 — AI mode: several models and servers

- ai.conf can name several servers and models: [provider.NAME],
  [model.NAME] and [roles]. The plain [provider] works as before. See
  :wiki ai
- `api = anthropic` talks to Anthropic's own API, with its cache and with
  `thinking`. See :wiki ai
- What a model thinks is a line in the Transcript; za opens it. See
  :wiki ai
- Long conversations cost less: what was sent stays the same, so the
  server can keep it, and old tool results are sent as one line. The
  status bar shows what was kept: (87% cached). See :wiki ai
- The model gets an outline of a file (file_outline), searches with
  regular expressions, with lines around a match or only for file names,
  and sees line numbers. The Transcript says why it looks. See :wiki ai
- The model works in a copy of your project, a git worktree: it can build
  and test its edits, and your files change when you accept them, on
  disk and not staged. gal accepts all, gax drops all. See :wiki ai
- It can also make and delete files, and make several edits at once. See
  :wiki ai
- Edits that wait are kept when soap closes: :ai resume, :ai cleanup. See
  :wiki ai
- Without git the model changes your files directly; :ai diff and gax
  take that back. See :wiki ai
- A pinned item is sent once, and again when it has changed, instead of
  with every request. See :wiki ai

## 2026-12-16 — a better :grep, gr, and keys to go through results

- `:grep text` lists results by file. Small letters now match any case;
  `:grep text -- *.c src/` searches only those files. See :wiki find
- It skips what .gitignore names, finds edits that are not saved yet,
  and searches big projects in the background (Ctrl+c stops it). See
  :wiki find
- gr lists every use of the word under the cursor. See :wiki find
- n and p in the list show the next / previous result beside it; Alt+n
  and Alt+p do it from any window, for :make errors too. See :wiki find

## 2026-12-16 — AI mode: chat with a model

- `:ai` opens a workspace to talk to a language model (OpenRouter or any
  OpenAI-style server, also a local one). The answer streams in while
  you edit; Enter in NORMAL sends, Ctrl+c stops it. See :wiki ai
- The AI workspace shows the file you came from on the right; :wiki,
  :make and other tools open there too. See :wiki ai
- The model proposes edits (STAGE mode, the default) and you review
  them: `:ai diff`, then a accepts a hunk, x rejects it, r also says why,
  A takes the file, ]c [c move; `:ai apply` accepts all. Nothing is
  written until you :w, and u undoes it. See :wiki ai
- An edit that no longer fits, because the file changed meanwhile, is
  refused. See :wiki ai
- Edits accepted into a file that is not open are kept: :e shows them,
  :wa saves them, and soap does not quit over them. See :wiki ai
- The model can run the commands you allow in ai.conf ([exec] allow,
  ask, deny, plan), without a shell. What is under ask shows the exact
  command at the bottom: y runs it once, a allows it for the session, n
  says no. See :wiki ai
- Ctrl+c also stops a running command and all it started; the model keeps
  what was printed, so you can tell it how to go on. See :wiki ai
- The top bar shows [2: ai !] when the AI asks in another workspace. See
  :wiki ai
- An ai.conf made before this already has an [exec] part: it counts from
  now on, so look at it. See :wiki ai
- gam switches between STAGE and PLAN (the model only reads). gf opens
  the file of a line in a diff, also in git's. See :wiki ai
- The model can read and search your project. za opens a tool call in
  the Transcript, :ai log has the full output. See :wiki ai
- In PLAN mode the last answer goes into a Plan you can edit. See
  :wiki ai
- @file, @output, @term in the Prompt, or :ai on a selection, pin things
  to every message; gac lists them, dd drops one. See :wiki ai
- Files ignored by .gitignore or .aiignore, and ones like .env, stay
  hidden from the model. See :wiki ai
- :ai from VISUAL pins the selected code as #selection; :ai inspect
  shows exactly what would be sent; :ai clear starts over. See :wiki ai
- Settings are in ~/.config/soap/ai.conf; the key stays in an
  environment variable. See :wiki ai
- The top bar marks the AI workspace: ✓ answered, ! failed. See :wiki ai
- A command may start with '<,'> as in Vim; it means the selection.
  See :wiki commands

## 2026-12-15 — finder, live search, ".", change marks, Markdown, agents

- The cursor no longer flickers while a program (such as a CLI agent)
  redraws in a terminal window. soap waits for the end of an update and
  sends only the rows that changed; terminals in other workspaces cause
  no drawing at all. See :wiki terminal
- The top bar marks a workspace whose terminal needs you: ! it wants
  something, ✓ its command finished. See :wiki terminal
- Paths are relative to the window you type in (its file's folder, or
  the terminal's current folder), then to where soap started: :e :vs
  :hs :tabnew :create :rename :delete, Tab, :run, new terminals. See
  :wiki commands
- Ctrl+f or :find opens a file by a few letters. See :wiki find
- / jumps while you type, highlights all matches and ignores case
  unless you type a capital; Esc stops the highlighting. See :wiki find
- . repeats the last change. :42 goes to line 42. See :wiki start
- VISUAL: : then s/old/new/g replaces only in the selection. See
  :wiki start
- VISUAL: J and K move the selected lines down / up, H and L shift them
  left / right. See :wiki start
- Lines changed since the last commit have a mark beside them; ]c and
  [c jump between them. See :wiki git
- Markdown: bold, italic, quotes, numbered and nested lists, checkboxes,
  tables, real colours in code blocks, word wrap. See :wiki markdown
- Colours for Python, JavaScript, TypeScript and JSON. See :wiki coding
- A new default key never breaks an older keys.conf: your key wins. See
  :wiki keybindings

## 2026-12-14 — git in the sidebar; files that change on disk

- The sidebar shows the git branch, commits to push / pull, the number
  of changed files, and a letter per file: M modified, S staged, ? new,
  U conflict. Ignored files are dim. See :wiki git
- Sidebar: c lists only the changes, s stages / unstages, v shows the
  diff (Enter in it opens the file at that line). See :wiki git
- A file changed by another program (git checkout, a formatter) is
  reloaded if you have no unsaved edits; u brings the old text back
- :w refuses to overwrite a file that changed on disk since it was
  opened; :w! does it anyway. :wa and :wq check too. See :wiki git
- :e! rereads the current file, dropping unsaved edits (before, it did
  nothing on a file that was already open)
- The sidebar notices files created or deleted in a terminal window
- .diff and .patch files are coloured
- The focused window is easier to see: a lit title bar and borders, and
  only it highlights the current line number. The sidebar lights up the
  same way. See :wiki windows

## 2026-12-13 — operators, text objects, clipboard, :grep, file ops

- d c y take a motion or a text object: dw cw d$ dj dG dfx, diw ciw
  di" da( di{ ...; dd cc yy repeat the operator. See :wiki start
- New moves: e (end of word), ^ (first non-blank), % (matching
  bracket), f t F T + a character, ; and , to repeat. See :wiki start
- r replaces a character (3rx, r Enter), R is REPLACE mode, D C cc,
  J joins lines, P pastes before. See :wiki start
- VISUAL: c changes the selection, p pastes over it, viw vi( va"
  select a text object. See :wiki start
- Ctrl+o / Ctrl+p jump back / forward after gg G / n N % gd and
  :grep / :make jumps. See :wiki start
- Up / Down in the : and / prompts recall earlier commands and
  searches, filtered by what is typed. See :wiki commands
- :grep text searches the whole project; Enter jumps. :wa saves every
  changed file, :wqa also quits. See :wiki commands
- Sidebar: a new file or folder, r rename, d delete, R reread; also
  :create :rename :delete. See :wiki windows
- Yanks also go to the system clipboard, and pasting with the
  terminal (Ctrl+Shift+V) inserts the text as-is. See :wiki start
- Moving onto a terminal now stays in NORMAL (i types into it), so you
  can pass over it to another window. See :wiki terminal
- The hacking guide has new recipes: a key that waits for a
  character, a motion for operators, a text object. See :wiki hacking

## 2026-12-13 — Tab completion; copy and paste with terminals

- :wiki hacking is now a full developer guide: debugging, how a key
  press flows, the core types, an API cheat sheet, recipes (keys,
  commands, tool windows, programs, languages, colours, drawing,
  windows, terminals, wiki pages, tests) and gotchas

- Tab in the : prompt completes command names, file names (:e :vs :hs
  :tabnew :run) and wiki pages; several matches are listed in the status
  bar and Tab steps through them. See :wiki commands
- In NORMAL a terminal's output works like a read-only file: move, /
  search, v / V / yy to yank, and the view scrolls back with the cursor.
  p types the yanked text into the program, and yanks paste into file
  windows, so copying works across windows. See :wiki terminal
- Enter on a "file:line:" error in a terminal opens that spot

## 2026-12-13 — jj leaves a terminal

- [term] keys can be sequences: `term_leave = C-\ jj` leaves a terminal
  with jj, erasing the first j with Backspace. See :wiki keybindings
- The keybindings wiki page is back in the repository (it was left out
  by mistake)

## 2026-12-13 — renamed to soap; Tab switches workspaces

- trim is now soap: the command is `soap`, the repository is
  github.com/jcawlit/soap-editor, and keys are read from
  ~/.config/soap/keys.conf (copy your old ~/.config/trim one there)
- Tab / S-Tab go to the next / previous workspace, like gt / gT.
  window_next / window_prev (and the old tab_next / tab_prev names)
  still exist, with no key by default. See :wiki windows

## 2026-12-13 — one thing per window, :vs / :hs, :qa

- Windows no longer have tabs: each window shows one file, terminal
  or tool. :e replaces it, but never over unsaved changes (:e! to
  discard) and never over a running terminal. See :wiki windows
- Tab / S-Tab cycle windows (changed again in the entry above)
- :vs [path] (vertical split, a window to the right) and :hs [path]
  (horizontal split, below). No path: a terminal. :sp is gone
- :tabterm always opens a new workspace with a terminal; Ctrl+t and
  :term open a new window, or a new workspace when 6 are open
- :qa quits soap (refuses with unsaved changes); :qa! discards them
- Tools (wiki, K, :funcs, :run / :make output) get a window of their
  own, reused per kind; q closes it
- This page

## 2026-12-13 — tiling windows, workspaces, Alt keys, wiki colours

- Up to 6 windows per workspace in up to 3 columns; Ctrl+t adds one
  beside, then below. See :wiki windows
- Resize: > < (wider / narrower), + - (taller / shorter), g= (equal)
- Alt+h/j/k/l moves the focused window; Ctrl+h/j/k/l moves focus,
  the sidebar included, from terminals too
- :ws rename NAME (:ws rn) names a workspace in the top bar; :ws new,
  :ws N, :ws close
- Markdown colours in .md files and the wiki: headings, `code`, and
  underlined blue links. In the wiki, q goes back a page
- soap inside a soap terminal keeps its 24-bit colours
- keys.conf: M-x names Alt keys; :keys adds missing sections (such as
  [insert], which jj needs) to an older file

## 2026-12-13 — the wiki

- :wiki: offline pages compiled into soap, search (:wiki WORDS), and
  how-tos for changing keys and adding pages. See :wiki wiki

## 2026-12-13 — counts, INSERT keys, reindent, Ctrl+t

- Counts: 10dd, 3x, 5j, 12G
- keys.conf [insert] section: escape = Esc jj
- = in VISUAL and == in NORMAL reindent C-style code
- Ctrl+t opens a terminal

## 2026-12-10 — first release

- Modal editing (NORMAL, INSERT, VISUAL), sidebar file tree, undo
- :keys remappable keybindings, syntax highlighting
- K man pages, gd go to definition, :funcs
- :make / :run with jump-to-error, :term terminal
