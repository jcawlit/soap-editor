/* test_tips.c — the :tips popup, every tip's size, and gcc / gc. */
#include <string.h>

#include "actions.h"
#include "editor.h"
#include "editor_term.h"
#include "keymap.h"
#include "render.h"
#include "term.h"
#include "test.h"
#include "tips.h"

static void test_tips_fit(void)
{
    const char *const *body;
    size_t n, count = tips_count();
    CHECK(count >= 10 && tip_at(count, &body, &n) == NULL);
    for (size_t i = 0; i < count; i++) {
        const char *t = tip_at(i, &body, &n);
        CHECK(t && *t && n > 0);
        if (n > TIPS_LINES)
            fprintf(stderr, "  \"%s\" has %zu lines\n", t, n);
        CHECK(n <= TIPS_LINES);
        for (size_t k = 0; k < n; k++) {
            if (utf8_columns(body[k]) >= TIPS_WIDTH)
                fprintf(stderr, "  too long: %s\n", body[k]);
            CHECK(utf8_columns(body[k]) < TIPS_WIDTH);
        }
    }
}

static int drawn(SoapEditor *ed, const char *text)
{
    ABuf ab = { 0 };
    render_frame(ed, &ab);
    ab_append(&ab, "", 1);
    int found = !ab.oom && strstr(ab.data, text) != NULL;
    ab_free(&ab);
    return found;
}

static void test_tips_popup(void)
{
    write_file(tmp_path("tips.txt"), "one\ntwo\n");
    SoapEditor *ed = editor_in(tmp_path("tips.txt"));
    ed->screen_rows = 30;
    ed->screen_cols = 100;
    size_t count = tips_count();
    command(ed, "tips COMMENT");
    CHECK(ed->mode == MODE_TIPS && drawn(ed, "Comment out a bunch of lines") && drawn(ed, "5gcc"));
    size_t at = ed->tips.at;
    type(ed, "np");
    CHECK(ed->tips.at == at);
    type(ed, "dd:x");                                    /* nothing reaches the file */
    act_paste_text(ed, "zz", 2);
    for (size_t i = 0; i < count; i++)
        type(ed, "n");
    CHECK(ed->tips.at == at && ed->mode == MODE_TIPS);
    ed->screen_rows = 8;                                 /* small screens: no harm */
    ed->screen_cols = 31;
    CHECK(drawn(ed, "│"));
    ed->screen_rows = 30;
    ed->screen_cols = 100;
    type(ed, "q");
    CHECK(ed->mode == MODE_NORMAL && !drawn(ed, "5gcc"));
    CHECK_STR(text_of(editor_buf(ed)), "one\ntwo");
    command(ed, "tips");
    CHECK(ed->tips.at == (at + 1) % count);              /* goes on */
    keymap_handle(ed, KEY_ESC);
    command(ed, "tips nosuchword");
    CHECK(ed->msg_error && ed->mode == MODE_NORMAL);

    keymap_handle(ed, CTRL_KEY('t'));
    keymap_handle(ed, KEY_ALT_BASE + ';');
    type(ed, "tips vibe");
    keymap_handle(ed, KEY_ENTER);
    CHECK(ed->mode == MODE_TIPS);
    type(ed, "q");
    CHECK(ed->mode == MODE_TERM);                        /* typing goes on */
    keymap_handle(ed, KEY_ALT_BASE + ';');
    type(ed, "tips vibe");
    keymap_handle(ed, KEY_ENTER);
    keymap_handle(ed, KEY_ENTER);                        /* keep it open */
    const Buffer *b = editor_buf(ed);
    CHECK(ed->mode == MODE_NORMAL && b && b->kind == BUF_WIKI);
    CHECK(b && strncmp(b->lines[b->cur.row].s, "## Vibe code", 12) == 0);
    editor_scroll(ed);
    CHECK(b && layout_view(&ed->layout)->rowoff == b->cur.row);
    editor_free(ed);
    CHECK(no_children());
}

/* Open `text` as `name`, type `keys`, compare. */
static void commenting(const char *name, const char *text, const char *keys, const char *want)
{
    write_file(tmp_path(name), text);
    SoapEditor *ed = editor_in(tmp_path(name));
    type(ed, keys);
    CHECK_STR(text_of(editor_buf(ed)), want);
    CHECK(ed->mode == MODE_NORMAL);
    editor_free(ed);
}

static void test_comment(void)
{
    const char *rs = "fn a() {\n    b();\n\n        c();\n}\n";
    commenting("c.rs", rs, "gcc", "// fn a() {\n    b();\n\n        c();\n}");
    commenting("c.rs", rs, "jVjjgc", "fn a() {\n    // b();\n\n    //     c();\n}");
    commenting("c.rs", rs, "jVjjgcVjjgc", "fn a() {\n    b();\n\n        c();\n}");
    commenting("c.rs", rs, "jVjjgcu", "fn a() {\n    b();\n\n        c();\n}");
    commenting("c.rs", rs, "99gcc", "// fn a() {\n//     b();\n\n//         c();\n// }");
    commenting("c.py", "#a\nb\n", "2gcc", "# #a\n# b");         /* not all: comment all */
    commenting("c.py", "#a\nb\n", "gcc", "a\nb");
    commenting("c.css", "a {}\n", "gcc", "/* a {} */");
    commenting("c.css", "/* a {} */\n", "gcc", "a {}");
    commenting("c.css", "/*/\n", "gcc", "/* /*/ */");          /* too short to be one */
    commenting("Makefile", "\tcc x\n", "gcc", "\t# cc x");
    commenting("c.unknown", "a\n", "gcc", "a");
    commenting("c.sh", "a\nb\nc\n", "gccj.", "# a\n# b\nc");
}

void run_tips_tests(void)
{
    RUN(test_tips_fit);
    RUN(test_tips_popup);
    RUN(test_comment);
}
