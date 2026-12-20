/* theme.h — every colour soap draws, in one place.
 *
 * Each token is a complete SGR escape sequence that starts with a reset
 * ("\x1b[0;...m"), so the renderer can emit tokens in any order without
 * leaking attributes. To add a theme: copy theme_warm(), change the values,
 * and return it from theme_select(). See docs/HACKING.md.
 */
#ifndef SOAP_THEME_H
#define SOAP_THEME_H

#include <stdlib.h>

typedef struct {
    const char *name;
    int color;                 /* 0 = NO_COLOR: terminal panes drop colours too */
    unsigned int term_fg;      /* .text's colours as 0xRRGGBB, which terminal */
    unsigned int term_bg;      /* panes keep their programs' colours readable on */
    int fade;                  /* windows without focus: percent towards term_bg; 0 = off */
    const char *text;          /* buffer text */
    const char *visual;        /* visual-mode selection */
    const char *search;        /* text matching the search */
    const char *line_nr;       /* gutter numbers */
    const char *line_nr_cur;   /* gutter number of the cursor line */
    const char *eof_tilde;     /* "~" rows past end of file */
    const char *hint;          /* placeholder text in empty panes */
    const char *border;        /* │ separators */
    const char *border_active; /* │ beside the focused window or sidebar */
    const char *header;        /* top workspace bar */
    const char *header_brand;  /* "soap" label in the header */
    const char *ws_active;     /* active workspace label */
    const char *ws_alert;      /* a workspace whose terminal wants attention */
    const char *tab;           /* inactive file tab */
    const char *tab_active;    /* title bar of the focused window or sidebar */
    const char *tab_idle;      /* title of the other windows */
    const char *sidebar;       /* sidebar background */
    const char *sidebar_title; /* sidebar root-directory row */
    const char *tree_dir;
    const char *tree_file;
    const char *tree_active;   /* the file shown in the focused tab */
    const char *tree_sel;      /* selection while the sidebar is focused */
    const char *find_match;    /* matched letters in the file finder */
    const char *find_match_sel; /* ...on the selected row */
    const char *git_staged;    /* git letters in the sidebar */
    const char *git_modified;
    const char *git_untracked;
    const char *git_conflict;
    const char *git_ignored;   /* files git ignores */
    const char *status;        /* bottom status bar */
    const char *mode_normal;
    const char *mode_insert;
    const char *mode_visual;
    const char *mode_tree;
    const char *mode_command;
    const char *mode_term;
    const char *msg;           /* message line */
    const char *msg_error;
    /* syntax highlighting (plain text uses .text) */
    const char *syn_keyword;
    const char *syn_type;
    const char *syn_string;
    const char *syn_number;
    const char *syn_comment;
    const char *syn_preproc;
    const char *syn_heading;   /* Markdown / wiki headings */
    const char *syn_link;      /* links: :wiki page, [text](url) */
    const char *syn_add;       /* diffs: added / removed lines */
    const char *syn_del;
    const char *syn_changed;   /* the mark beside a changed line */
    const char *syn_bold;      /* **bold**, table headings */
    const char *syn_italic;
    const char *syn_quote;     /* > quoted text */
    const char *syn_code;      /* `code`, fenced blocks, key columns */
} Theme;

/* 24-bit colour helpers: SGR(FG(..) ";" BG(..)) */
#define SGR(attrs) "\x1b[0;" attrs "m"
#define FG(r, g, b) "38;2;" #r ";" #g ";" #b
#define BG(r, g, b) "48;2;" #r ";" #g ";" #b

/* Calm warm-dark charcoal: muted sage, amber and clay accents. */
static inline const Theme *theme_warm(void)
{
    static const Theme t = {
        .name          = "warm-charcoal",
        .color         = 1,
        .term_fg       = 0xd8cfc4,  /* = .text */
        .term_bg       = 0x1f1d1b,
        .fade          = 40,
        .text          = SGR(FG(216, 207, 196) ";" BG(31, 29, 27)),
        .visual        = SGR(FG(236, 228, 218) ";" BG(78, 66, 56)),
        .search        = SGR(FG(31, 29, 27) ";" BG(190, 160, 100)),
        .line_nr       = SGR(FG(92, 85, 79) ";" BG(31, 29, 27)),
        .line_nr_cur   = SGR(FG(201, 166, 107) ";" BG(31, 29, 27)),
        .eof_tilde     = SGR(FG(64, 59, 55) ";" BG(31, 29, 27)),
        .hint          = SGR(FG(110, 102, 94) ";" BG(31, 29, 27)),
        .border        = SGR(FG(58, 54, 51) ";" BG(31, 29, 27)),
        .border_active = SGR(FG(230, 180, 100) ";" BG(31, 29, 27)),
        .header        = SGR(FG(138, 129, 120) ";" BG(23, 21, 20)),
        .header_brand  = SGR("1;" FG(201, 166, 107) ";" BG(23, 21, 20)),
        .ws_active     = SGR(FG(230, 192, 123) ";" BG(44, 41, 38)),
        .ws_alert      = SGR("1;" FG(31, 29, 27) ";" BG(201, 166, 107)),
        .tab           = SGR(FG(128, 120, 112) ";" BG(26, 24, 23)),
        .tab_active    = SGR("1;" FG(31, 29, 27) ";" BG(230, 180, 100)),
        .tab_idle      = SGR(FG(150, 141, 131) ";" BG(26, 24, 23)),
        .sidebar       = SGR(FG(200, 190, 178) ";" BG(26, 24, 23)),
        .sidebar_title = SGR("1;" FG(160, 150, 140) ";" BG(26, 24, 23)),
        .tree_dir      = SGR(FG(143, 179, 163) ";" BG(26, 24, 23)),
        .tree_file     = SGR(FG(200, 190, 178) ";" BG(26, 24, 23)),
        .tree_active   = SGR("1;" FG(230, 192, 123) ";" BG(26, 24, 23)),
        .tree_sel      = SGR(FG(240, 232, 220) ";" BG(62, 54, 46)),
        .find_match    = SGR("1;" FG(230, 192, 123) ";" BG(26, 24, 23)),
        .find_match_sel = SGR("1;" FG(230, 192, 123) ";" BG(62, 54, 46)),
        .git_staged    = SGR(FG(150, 185, 120) ";" BG(26, 24, 23)),
        .git_modified  = SGR(FG(224, 172, 100) ";" BG(26, 24, 23)),
        .git_untracked = SGR(FG(122, 170, 200) ";" BG(26, 24, 23)),
        .git_conflict  = SGR("1;" FG(224, 122, 107) ";" BG(26, 24, 23)),
        .git_ignored   = SGR(FG(98, 91, 84) ";" BG(26, 24, 23)),
        .status        = SGR(FG(184, 173, 161) ";" BG(42, 39, 36)),
        .mode_normal   = SGR("1;" FG(31, 29, 27) ";" BG(143, 179, 163)),
        .mode_insert   = SGR("1;" FG(31, 29, 27) ";" BG(212, 163, 115)),
        .mode_visual   = SGR("1;" FG(31, 29, 27) ";" BG(180, 142, 173)),
        .mode_tree     = SGR("1;" FG(31, 29, 27) ";" BG(122, 156, 184)),
        .mode_command  = SGR("1;" FG(31, 29, 27) ";" BG(201, 166, 107)),
        .mode_term     = SGR("1;" FG(31, 29, 27) ";" BG(170, 180, 120)),
        .msg           = SGR(FG(184, 173, 161) ";" BG(31, 29, 27)),
        .msg_error     = SGR("1;" FG(224, 122, 107) ";" BG(31, 29, 27)),
        .syn_keyword   = SGR(FG(204, 140, 110) ";" BG(31, 29, 27)),
        .syn_type      = SGR(FG(143, 179, 163) ";" BG(31, 29, 27)),
        .syn_string    = SGR(FG(176, 184, 124) ";" BG(31, 29, 27)),
        .syn_number    = SGR(FG(190, 150, 180) ";" BG(31, 29, 27)),
        .syn_comment   = SGR("3;" FG(112, 104, 96) ";" BG(31, 29, 27)),
        .syn_preproc   = SGR(FG(122, 156, 184) ";" BG(31, 29, 27)),
        .syn_heading   = SGR("1;" FG(230, 192, 123) ";" BG(31, 29, 27)),
        .syn_link      = SGR("4;" FG(122, 170, 200) ";" BG(31, 29, 27)),
        .syn_add       = SGR(FG(150, 185, 120) ";" BG(31, 29, 27)),
        .syn_changed   = SGR(FG(224, 172, 100) ";" BG(31, 29, 27)),
        .syn_del       = SGR(FG(224, 122, 107) ";" BG(31, 29, 27)),
        .syn_bold      = SGR("1;" FG(240, 230, 214) ";" BG(31, 29, 27)),
        .syn_italic    = SGR("3;" FG(216, 207, 196) ";" BG(31, 29, 27)),
        .syn_quote     = SGR("3;" FG(160, 172, 160) ";" BG(31, 29, 27)),
        .syn_code      = SGR(FG(176, 184, 124) ";" BG(31, 29, 27)),
    };
    return &t;
}

/* NO_COLOR (https://no-color.org): plain text, structure via bold/reverse. */
static inline const Theme *theme_plain(void)
{
    static const Theme t = {
        .name = "plain",
        .text = SGR(""), .visual = SGR("7"), .search = SGR("4;7"), .line_nr = SGR(""),
        .line_nr_cur = SGR("1"), .eof_tilde = SGR(""), .hint = SGR(""),
        .border = SGR(""), .border_active = SGR("1"), .header = SGR(""), .header_brand = SGR("1"),
        .ws_active = SGR("7"), .ws_alert = SGR("1;4"), .tab = SGR(""), .tab_active = SGR("7"),
        .tab_idle = SGR(""), .sidebar = SGR(""), .sidebar_title = SGR("1"),
        .tree_dir = SGR("1"), .tree_file = SGR(""), .tree_active = SGR("1;4"),
        .tree_sel = SGR("7"), .status = SGR("7"), .mode_normal = SGR("1"),
        .mode_insert = SGR("1"), .mode_visual = SGR("1"), .mode_tree = SGR("1"),
        .mode_command = SGR("1"), .mode_term = SGR("1"), .msg = SGR(""),
        .msg_error = SGR("1"), .syn_keyword = SGR("1"), .syn_type = SGR(""),
        .syn_string = SGR(""), .syn_number = SGR(""), .syn_comment = SGR(""),
        .syn_preproc = SGR(""), .syn_heading = SGR("1"), .syn_link = SGR("4"),
        .syn_code = SGR(""), .syn_bold = SGR("1"), .syn_italic = SGR("3"),
        .syn_quote = SGR("3"), .syn_add = SGR("1"), .syn_del = SGR(""), .syn_changed = SGR(""),
        .find_match = SGR("1;4"), .find_match_sel = SGR("1;4;7"),
        .git_staged = SGR(""), .git_modified = SGR("1"), .git_untracked = SGR(""),
        .git_conflict = SGR("1;7"), .git_ignored = SGR("2"),
    };
    return &t;
}

static inline const Theme *theme_select(void)
{
    const char *nc = getenv("NO_COLOR");
    return (nc && *nc) ? theme_plain() : theme_warm();
}

#endif
