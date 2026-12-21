/* test_mouse.c — pane-confined mouse highlighting, focus and wheel scroll. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "editor.h"
#include "keymap.h"
#include "mouse.h"
#include "test.h"

static char g_clip[1024];
static int g_clip_calls;

static void mock_clip(SoapEditor *ed, const char *text, size_t len)
{
    (void)ed;
    g_clip_calls++;
    size_t n = len < sizeof g_clip - 1 ? len : sizeof g_clip - 1;
    memcpy(g_clip, text, n);
    g_clip[n] = '\0';
}

static void send_mouse(SoapEditor *ed, MouseKind kind, int button, int row, int col)
{
    MouseEvent ev = { .kind = kind, .button = button, .row = row, .col = col };
    mouse_handle(ed, &ev);
}

static void test_mouse_drag_confined_to_pane(void)
{
    write_file(tmp_path("m_left.txt"), "alpha beta\ngamma delta\n");
    write_file(tmp_path("m_right.txt"), "RIGHT ONE\nRIGHT TWO\n");
    SoapEditor *ed = editor_in(tmp_path("m_left.txt"));
    ed->screen_rows = 24;
    ed->screen_cols = 100;
    ed->clip_copy = mock_clip;
    g_clip[0] = '\0';
    g_clip_calls = 0;

    char cmd[1100];
    snprintf(cmd, sizeof cmd, "vs %s", tmp_path("m_right.txt"));
    command(ed, cmd);
    CHECK(layout_ws(&ed->layout)->npanes == 2);

    Geometry g;
    editor_geometry(ed, &g);
    int gw0 = editor_gutter_width(layout_ws(&ed->layout)->panes[0].view.buf);
    int left_row0 = g.pane_y[0] + 1;
    int left_col0 = g.pane_x[0] + gw0;

    /* Start dragging in pane 0, drag far into pane 1 on row 1. */
    send_mouse(ed, MOUSE_PRESS, 0, left_row0, left_col0);
    CHECK(layout_ws(&ed->layout)->active == 0);
    send_mouse(ed, MOUSE_DRAG, 0, left_row0 + 1, g.pane_x[1] + 15);
    CHECK(layout_ws(&ed->layout)->active == 0);
    CHECK(ed->mode == MODE_VISUAL);
    send_mouse(ed, MOUSE_RELEASE, 0, left_row0 + 1, g.pane_x[1] + 15);
    CHECK(ed->mode == MODE_NORMAL);
    CHECK(g_clip_calls == 1);
    CHECK_STR(g_clip, "alpha beta\ngamma delta");
    CHECK(strstr(g_clip, "RIGHT") == NULL);

    /* Now drag from pane 1 back into pane 0 / sidebar: clamped to pane 1. */
    int gw1 = editor_gutter_width(layout_ws(&ed->layout)->panes[1].view.buf);
    int right_row0 = g.pane_y[1] + 1;
    int right_col0 = g.pane_x[1] + gw1;
    send_mouse(ed, MOUSE_PRESS, 0, right_row0, right_col0 + 5);
    CHECK(layout_ws(&ed->layout)->active == 1);
    send_mouse(ed, MOUSE_DRAG, 0, right_row0, 1); /* way left into sidebar */
    CHECK(layout_ws(&ed->layout)->active == 1);
    CHECK(ed->mode == MODE_VISUAL);
    send_mouse(ed, MOUSE_RELEASE, 0, right_row0, 1);
    CHECK(ed->mode == MODE_NORMAL);
    CHECK(g_clip_calls == 2);
    CHECK_STR(g_clip, "RIGHT ");

    editor_free(ed);
}

static void test_mouse_click_focus_and_cursor(void)
{
    write_file(tmp_path("mc_left.txt"), "one two\nthree four\n");
    write_file(tmp_path("mc_right.txt"), "hello world\nsecond line\n");
    SoapEditor *ed = editor_in(tmp_path("mc_left.txt"));
    ed->screen_rows = 24;
    ed->screen_cols = 100;
    ed->clip_copy = mock_clip;
    g_clip_calls = 0;

    char cmd[1100];
    snprintf(cmd, sizeof cmd, "vs %s", tmp_path("mc_right.txt"));
    command(ed, cmd);

    Geometry g;
    editor_geometry(ed, &g);
    int gw0 = editor_gutter_width(layout_ws(&ed->layout)->panes[0].view.buf);

    /* Plain click (no drag) in pane 0 row 1, col 4 -> focuses pane 0, no yank. */
    send_mouse(ed, MOUSE_PRESS, 0, g.pane_y[0] + 2, g.pane_x[0] + gw0 + 4);
    send_mouse(ed, MOUSE_RELEASE, 0, g.pane_y[0] + 2, g.pane_x[0] + gw0 + 4);
    CHECK(layout_ws(&ed->layout)->active == 0);
    CHECK(ed->mode == MODE_NORMAL);
    CHECK(editor_buf(ed)->cur.row == 1 && editor_buf(ed)->cur.col == 4);
    CHECK(g_clip_calls == 0);

    /* Click tab bar of pane 1 -> focuses pane 1 without starting a drag. */
    send_mouse(ed, MOUSE_PRESS, 0, g.pane_y[1], g.pane_x[1] + 2);
    send_mouse(ed, MOUSE_RELEASE, 0, g.pane_y[1], g.pane_x[1] + 2);
    CHECK(layout_ws(&ed->layout)->active == 1);
    CHECK(!ed->mouse.active);

    editor_free(ed);
}

static void test_mouse_wheel_scroll(void)
{
    char text[2048] = "";
    size_t off = 0;
    for (int i = 0; i < 40; i++)
        off += (size_t)snprintf(text + off, sizeof text - off, "line %02d\n", i);
    write_file(tmp_path("m_scroll.txt"), text);

    SoapEditor *ed = editor_in(tmp_path("m_scroll.txt"));
    ed->screen_rows = 15;
    ed->screen_cols = 80;
    Geometry g;
    editor_geometry(ed, &g);

    send_mouse(ed, MOUSE_WHEEL_DOWN, 0, g.pane_y[0] + 2, g.pane_x[0] + 5);
    CHECK(layout_view(&ed->layout)->rowoff == 3);
    CHECK(editor_buf(ed)->cur.row >= 3);

    send_mouse(ed, MOUSE_WHEEL_UP, 0, g.pane_y[0] + 2, g.pane_x[0] + 5);
    CHECK(layout_view(&ed->layout)->rowoff == 0);

    editor_free(ed);
}

static void test_mouse_wrapped_prose(void)
{
    write_file(tmp_path("m_prose.md"),
               "The quick brown fox jumps over the lazy dog and keeps running across the meadow.\n");
    SoapEditor *ed = editor_in(tmp_path("m_prose.md"));
    ed->screen_rows = 20;
    ed->screen_cols = 45; /* narrow enough that the line wraps */
    ed->sidebar_visible = 0;
    ed->clip_copy = mock_clip;
    g_clip[0] = '\0';
    g_clip_calls = 0;

    Geometry g;
    editor_geometry(ed, &g);
    int gw = editor_gutter_width(editor_buf(ed));
    int row0 = g.pane_y[0] + 1;
    int col0 = g.pane_x[0] + gw;

    /* Drag from first screen row into second wrapped row. */
    send_mouse(ed, MOUSE_PRESS, 0, row0, col0);
    send_mouse(ed, MOUSE_DRAG, 0, row0 + 1, col0 + 3);
    send_mouse(ed, MOUSE_RELEASE, 0, row0 + 1, col0 + 3);
    CHECK(g_clip_calls == 1);
    CHECK(strncmp(g_clip, "The quick brown fox", 19) == 0);
    CHECK(strlen(g_clip) > 25);

    editor_free(ed);
}

void run_mouse_tests(void)
{
    RUN(test_mouse_drag_confined_to_pane);
    RUN(test_mouse_click_focus_and_cursor);
    RUN(test_mouse_wheel_scroll);
    RUN(test_mouse_wrapped_prose);
}
