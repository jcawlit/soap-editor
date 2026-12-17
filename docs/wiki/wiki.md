# Wiki — search it, follow links, add or edit pages

## Use it

    :wiki              the list of pages
    :wiki keybindings  open a page by name
    :wiki split pane   search: pages and lines containing every word
    Enter              open the page / result under the cursor, or a
                       `:wiki name` mention inside a page
    /word  n  N        search inside the open page
    q                  back to the previous wiki page; at the first one,
                       close the wiki

Links are underlined in blue; headings are bold; `code` and key names
are green. Any .md file you open gets the same colours.

The wiki is compiled into soap, so it works offline.

## Add or edit a page

Pages are the Markdown files in docs/wiki/; the file name is the page name.

1. Create docs/wiki/NAME.md (lower-case letters, digits, - and _).
2. First line: `# Title — one-line summary`. It is shown in the page list
   and searched.
3. Then "In short:" and three to five lines: what it is and the one
   thing to do. Someone should get the idea without reading further.
4. Then sections of keys or commands, one line each. One page per
   feature, ideally under ~120 lines: split a bigger one (ai, ai-brief,
   ai-squad ...) and link the parts from the first.
5. Write plain text; it is shown as is. Keep lines under ~78 columns.
   Mention other pages as `:wiki other-page` so Enter can open them.
6. `make`. The page is in the binary and in `:wiki`.

## Log a change

`:wiki changes` is the changelog, newest first. When you change
something a user can see or use, add a line to the top entry in
docs/wiki/changes.md (or start a new `## YYYY-MM-DD — summary`
entry): what changed, and which `:wiki page` explains it.

## Live tables

A line that is exactly `{{keys}}` shows the live key table, and
`{{commands}}` the : command list, so those never go out of date.

How it works: tools/wikigen.c turns the .md files into C strings
(build/wiki_pages.c) during `make`; src/wiki.c builds the page list,
pages and search results.
