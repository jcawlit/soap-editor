# Markdown — colours, lists, code blocks and word wrap in .md files

soap colours Markdown (.md, .markdown and this wiki) as you type. The
text itself is never changed: you still see the ** and the #.

    # Title           headings (# to ######, then a space)
    **bold** *italic* bold and italic (also __x__ and _x_)
    ~~old~~           struck out: dimmed
    `code`            code
    [text](url)       links, and plain https://... addresses
    > quote           quotes
    - item  1. item   lists, to any depth
    - [ ]  - [x]      checkboxes: open, done
    | a | b |         tables; the first row stands out
    ---               a line across the page

## Code blocks

Name the language after the fence and the block gets its real colours:

    ```python
    def hello(): return "hi"
    ```

Known: c, sh (bash, shell), make, python (py), javascript (js),
typescript (ts, tsx), json and diff. Other blocks are one colour.

## Word wrap

Long lines in Markdown files and the wiki wrap at words, and continue
under the text of their list item. Only the first row has a line number.
It is still one line: j and k move by line, w and f x move inside it,
and Ctrl+d / Ctrl+u scroll by rows. The file is not changed by it.
Other files do not wrap; they scroll sideways.

## Change it yourself

- Colours: the syn_heading, syn_bold, syn_italic, syn_quote, syn_link
  and syn_code fields in src/theme.h.
- Rules: src/syntax_md.c. syntax_md_line() looks at the whole line,
  inline_marks() at bold, links and code inside it. Tests:
  test_markdown in tests/test_features.c.
- Which files wrap: editor_wraps() in src/editor.c. For example, to
  wrap files without a language as well: return b->kind == BUF_FILE &&
  (!b->syntax || syntax_is_prose(b->syntax));
- Where lines break: wrap_next() in src/wrap.c.
- Another name for a language after ```: fence_names[] in
  src/syntax_langs.c.
