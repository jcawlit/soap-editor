# Coding — syntax colours, K, gd, :funcs, = reindent

    K          man page for the word under the cursor (e.g. on printf)
    gd         go to the C definition of the word under the cursor
    gr         list every use of it in the project (:wiki find)
    :funcs     list the C functions in this file; Enter jumps to one
    =          (VISUAL) reindent the selected lines
    ==         reindent this line; 10== reindents 10 lines
    q          close a read-only window (man, funcs, output, wiki)

Syntax colours: C and headers (.c .h), Python (.py), JavaScript (.js
.jsx .mjs), TypeScript (.ts .tsx), JSON, shell scripts, Makefiles, diffs
and Markdown (:wiki markdown). Strings over several lines (""" in Python,
` in JavaScript) are followed. Set NO_COLOR=1 for no colour. To add a
language: :wiki hacking, "Recipe: highlight a new language".

## Reindent

= and == indent by braces and brackets, 4 spaces a level, in C-style
files (C, C++, Java, JS/TS, Go, Rust, C#, Swift, Kotlin, CSS, JSON, PHP):

- `if` / `for` / `while` / `else` without braces indent the next line
- `#include` / `#define` lines go to column 0
- lines inside /* comments */ line up under the comment
- the first non-blank line above is the reference and is not changed

Other files (Python, Markdown, ...) are left alone with a message.
The whole reindent is one undo step.
