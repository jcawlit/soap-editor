/* theme.h — every colour soap draws, in one place.
 *
 * Each token is a complete SGR escape sequence that starts with a reset
 * ("\x1b[0;...m"), so the renderer can emit tokens in any order without
 * leaking attributes. Switch live with `:theme <name>`.
 */
#ifndef SOAP_THEME_H
#define SOAP_THEME_H

#include <stdlib.h>
#include <string.h>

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

/* Deep midnight indigo with crisp frost, electric sky, mint and amber. */
static inline const Theme *theme_tokyo(void)
{
    static const Theme t = {
        .name          = "tokyo",
        .color         = 1,
        .term_fg       = 0xd5dce8,
        .term_bg       = 0x161822,
        .fade          = 35,
        .text          = SGR(FG(213, 220, 232) ";" BG(22, 24, 34)),
        .visual        = SGR(FG(238, 242, 250) ";" BG(54, 65, 98)),
        .search        = SGR("1;" FG(22, 24, 34) ";" BG(224, 175, 104)),
        .line_nr       = SGR(FG(78, 86, 114) ";" BG(22, 24, 34)),
        .line_nr_cur   = SGR("1;" FG(122, 162, 247) ";" BG(22, 24, 34)),
        .eof_tilde     = SGR(FG(52, 58, 82) ";" BG(22, 24, 34)),
        .hint          = SGR(FG(104, 114, 146) ";" BG(22, 24, 34)),
        .border        = SGR(FG(46, 52, 74) ";" BG(22, 24, 34)),
        .border_active = SGR(FG(122, 162, 247) ";" BG(22, 24, 34)),
        .header        = SGR(FG(134, 144, 174) ";" BG(15, 17, 25)),
        .header_brand  = SGR("1;" FG(115, 218, 202) ";" BG(15, 17, 25)),
        .ws_active     = SGR("1;" FG(122, 162, 247) ";" BG(34, 39, 58)),
        .ws_alert      = SGR("1;" FG(22, 24, 34) ";" BG(224, 175, 104)),
        .tab           = SGR(FG(116, 126, 156) ";" BG(18, 20, 29)),
        .tab_active    = SGR("1;" FG(22, 24, 34) ";" BG(112, 150, 236)),
        .tab_idle      = SGR(FG(148, 158, 188) ";" BG(18, 20, 29)),
        .sidebar       = SGR(FG(186, 196, 218) ";" BG(18, 20, 29)),
        .sidebar_title = SGR("1;" FG(156, 168, 200) ";" BG(18, 20, 29)),
        .tree_dir      = SGR(FG(122, 162, 247) ";" BG(18, 20, 29)),
        .tree_file     = SGR(FG(186, 196, 218) ";" BG(18, 20, 29)),
        .tree_active   = SGR("1;" FG(115, 218, 202) ";" BG(18, 20, 29)),
        .tree_sel      = SGR(FG(240, 244, 252) ";" BG(48, 56, 84)),
        .find_match    = SGR("1;" FG(224, 175, 104) ";" BG(18, 20, 29)),
        .find_match_sel = SGR("1;" FG(224, 175, 104) ";" BG(48, 56, 84)),
        .git_staged    = SGR(FG(158, 206, 106) ";" BG(18, 20, 29)),
        .git_modified  = SGR(FG(224, 175, 104) ";" BG(18, 20, 29)),
        .git_untracked = SGR(FG(125, 207, 255) ";" BG(18, 20, 29)),
        .git_conflict  = SGR("1;" FG(247, 118, 142) ";" BG(18, 20, 29)),
        .git_ignored   = SGR(FG(82, 90, 118) ";" BG(18, 20, 29)),
        .status        = SGR(FG(180, 190, 216) ";" BG(31, 35, 51)),
        .mode_normal   = SGR("1;" FG(22, 24, 34) ";" BG(122, 162, 247)),
        .mode_insert   = SGR("1;" FG(22, 24, 34) ";" BG(158, 206, 106)),
        .mode_visual   = SGR("1;" FG(22, 24, 34) ";" BG(187, 154, 247)),
        .mode_tree     = SGR("1;" FG(22, 24, 34) ";" BG(125, 207, 255)),
        .mode_command  = SGR("1;" FG(22, 24, 34) ";" BG(224, 175, 104)),
        .mode_term     = SGR("1;" FG(22, 24, 34) ";" BG(115, 218, 202)),
        .msg           = SGR(FG(176, 186, 212) ";" BG(22, 24, 34)),
        .msg_error     = SGR("1;" FG(247, 118, 142) ";" BG(22, 24, 34)),
        .syn_keyword   = SGR(FG(187, 154, 247) ";" BG(22, 24, 34)),
        .syn_type      = SGR(FG(115, 218, 202) ";" BG(22, 24, 34)),
        .syn_string    = SGR(FG(158, 206, 106) ";" BG(22, 24, 34)),
        .syn_number    = SGR(FG(255, 158, 100) ";" BG(22, 24, 34)),
        .syn_comment   = SGR("3;" FG(92, 102, 134) ";" BG(22, 24, 34)),
        .syn_preproc   = SGR(FG(125, 207, 255) ";" BG(22, 24, 34)),
        .syn_heading   = SGR("1;" FG(122, 162, 247) ";" BG(22, 24, 34)),
        .syn_link      = SGR("4;" FG(125, 207, 255) ";" BG(22, 24, 34)),
        .syn_add       = SGR(FG(158, 206, 106) ";" BG(22, 24, 34)),
        .syn_changed   = SGR(FG(224, 175, 104) ";" BG(22, 24, 34)),
        .syn_del       = SGR(FG(247, 118, 142) ";" BG(22, 24, 34)),
        .syn_bold      = SGR("1;" FG(240, 244, 252) ";" BG(22, 24, 34)),
        .syn_italic    = SGR("3;" FG(213, 220, 232) ";" BG(22, 24, 34)),
        .syn_quote     = SGR("3;" FG(148, 168, 186) ";" BG(22, 24, 34)),
        .syn_code      = SGR(FG(115, 218, 202) ";" BG(22, 24, 34)),
    };
    return &t;
}

/* Calm warm-dark charcoal: muted sage, amber and clay accents. */
static inline const Theme *theme_warm(void)
{
    static const Theme t = {
        .name          = "warm",
        .color         = 1,
        .term_fg       = 0xd8cfc4,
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

/* Deep pine-slate: moss green, warm gold and misty teal. */
static inline const Theme *theme_forest(void)
{
    static const Theme t = {
        .name          = "forest",
        .color         = 1,
        .term_fg       = 0xd3dfd6,
        .term_bg       = 0x141d19,
        .fade          = 38,
        .text          = SGR(FG(211, 223, 214) ";" BG(20, 29, 25)),
        .visual        = SGR(FG(236, 245, 238) ";" BG(46, 74, 62)),
        .search        = SGR("1;" FG(20, 29, 25) ";" BG(229, 192, 123)),
        .line_nr       = SGR(FG(76, 98, 88) ";" BG(20, 29, 25)),
        .line_nr_cur   = SGR("1;" FG(167, 206, 134) ";" BG(20, 29, 25)),
        .eof_tilde     = SGR(FG(52, 68, 60) ";" BG(20, 29, 25)),
        .hint          = SGR(FG(98, 122, 110) ";" BG(20, 29, 25)),
        .border        = SGR(FG(44, 60, 52) ";" BG(20, 29, 25)),
        .border_active = SGR(FG(167, 206, 134) ";" BG(20, 29, 25)),
        .header        = SGR(FG(132, 154, 142) ";" BG(14, 21, 18)),
        .header_brand  = SGR("1;" FG(167, 206, 134) ";" BG(14, 21, 18)),
        .ws_active     = SGR("1;" FG(229, 192, 123) ";" BG(32, 46, 40)),
        .ws_alert      = SGR("1;" FG(20, 29, 25) ";" BG(229, 192, 123)),
        .tab           = SGR(FG(116, 138, 126) ";" BG(17, 24, 21)),
        .tab_active    = SGR("1;" FG(20, 29, 25) ";" BG(167, 206, 134)),
        .tab_idle      = SGR(FG(144, 166, 154) ";" BG(17, 24, 21)),
        .sidebar       = SGR(FG(188, 204, 194) ";" BG(17, 24, 21)),
        .sidebar_title = SGR("1;" FG(152, 174, 162) ";" BG(17, 24, 21)),
        .tree_dir      = SGR(FG(126, 196, 184) ";" BG(17, 24, 21)),
        .tree_file     = SGR(FG(188, 204, 194) ";" BG(17, 24, 21)),
        .tree_active   = SGR("1;" FG(229, 192, 123) ";" BG(17, 24, 21)),
        .tree_sel      = SGR(FG(240, 248, 242) ";" BG(42, 62, 52)),
        .find_match    = SGR("1;" FG(229, 192, 123) ";" BG(17, 24, 21)),
        .find_match_sel = SGR("1;" FG(229, 192, 123) ";" BG(42, 62, 52)),
        .git_staged    = SGR(FG(167, 206, 134) ";" BG(17, 24, 21)),
        .git_modified  = SGR(FG(229, 192, 123) ";" BG(17, 24, 21)),
        .git_untracked = SGR(FG(126, 196, 184) ";" BG(17, 24, 21)),
        .git_conflict  = SGR("1;" FG(230, 126, 128) ";" BG(17, 24, 21)),
        .git_ignored   = SGR(FG(82, 102, 92) ";" BG(17, 24, 21)),
        .status        = SGR(FG(182, 198, 188) ";" BG(28, 40, 34)),
        .mode_normal   = SGR("1;" FG(20, 29, 25) ";" BG(167, 206, 134)),
        .mode_insert   = SGR("1;" FG(20, 29, 25) ";" BG(229, 192, 123)),
        .mode_visual   = SGR("1;" FG(20, 29, 25) ";" BG(214, 153, 182)),
        .mode_tree     = SGR("1;" FG(20, 29, 25) ";" BG(126, 196, 184)),
        .mode_command  = SGR("1;" FG(20, 29, 25) ";" BG(230, 152, 117)),
        .mode_term     = SGR("1;" FG(20, 29, 25) ";" BG(131, 192, 146)),
        .msg           = SGR(FG(180, 196, 186) ";" BG(20, 29, 25)),
        .msg_error     = SGR("1;" FG(230, 126, 128) ";" BG(20, 29, 25)),
        .syn_keyword   = SGR(FG(230, 152, 117) ";" BG(20, 29, 25)),
        .syn_type      = SGR(FG(126, 196, 184) ";" BG(20, 29, 25)),
        .syn_string    = SGR(FG(167, 206, 134) ";" BG(20, 29, 25)),
        .syn_number    = SGR(FG(214, 153, 182) ";" BG(20, 29, 25)),
        .syn_comment   = SGR("3;" FG(104, 126, 114) ";" BG(20, 29, 25)),
        .syn_preproc   = SGR(FG(131, 192, 146) ";" BG(20, 29, 25)),
        .syn_heading   = SGR("1;" FG(229, 192, 123) ";" BG(20, 29, 25)),
        .syn_link      = SGR("4;" FG(126, 196, 184) ";" BG(20, 29, 25)),
        .syn_add       = SGR(FG(167, 206, 134) ";" BG(20, 29, 25)),
        .syn_changed   = SGR(FG(229, 192, 123) ";" BG(20, 29, 25)),
        .syn_del       = SGR(FG(230, 126, 128) ";" BG(20, 29, 25)),
        .syn_bold      = SGR("1;" FG(238, 246, 240) ";" BG(20, 29, 25)),
        .syn_italic    = SGR("3;" FG(211, 223, 214) ";" BG(20, 29, 25)),
        .syn_quote     = SGR("3;" FG(148, 178, 160) ";" BG(20, 29, 25)),
        .syn_code      = SGR(FG(167, 206, 134) ";" BG(20, 29, 25)),
    };
    return &t;
}

/* Velvet dusk: rose, foam, iris and gold on deep plum-charcoal. */
static inline const Theme *theme_rose(void)
{
    static const Theme t = {
        .name          = "rose",
        .color         = 1,
        .term_fg       = 0xe0def4,
        .term_bg       = 0x191724,
        .fade          = 35,
        .text          = SGR(FG(224, 222, 244) ";" BG(25, 23, 36)),
        .visual        = SGR(FG(244, 242, 255) ";" BG(64, 61, 82)),
        .search        = SGR("1;" FG(25, 23, 36) ";" BG(246, 193, 119)),
        .line_nr       = SGR(FG(110, 106, 134) ";" BG(25, 23, 36)),
        .line_nr_cur   = SGR("1;" FG(235, 188, 186) ";" BG(25, 23, 36)),
        .eof_tilde     = SGR(FG(64, 61, 82) ";" BG(25, 23, 36)),
        .hint          = SGR(FG(126, 122, 152) ";" BG(25, 23, 36)),
        .border        = SGR(FG(56, 53, 74) ";" BG(25, 23, 36)),
        .border_active = SGR(FG(235, 188, 186) ";" BG(25, 23, 36)),
        .header        = SGR(FG(144, 140, 170) ";" BG(19, 17, 28)),
        .header_brand  = SGR("1;" FG(235, 188, 186) ";" BG(19, 17, 28)),
        .ws_active     = SGR("1;" FG(235, 188, 186) ";" BG(38, 35, 58)),
        .ws_alert      = SGR("1;" FG(25, 23, 36) ";" BG(246, 193, 119)),
        .tab           = SGR(FG(132, 128, 158) ";" BG(22, 20, 32)),
        .tab_active    = SGR("1;" FG(25, 23, 36) ";" BG(235, 188, 186)),
        .tab_idle      = SGR(FG(160, 156, 186) ";" BG(22, 20, 32)),
        .sidebar       = SGR(FG(204, 200, 226) ";" BG(22, 20, 32)),
        .sidebar_title = SGR("1;" FG(164, 160, 190) ";" BG(22, 20, 32)),
        .tree_dir      = SGR(FG(156, 207, 216) ";" BG(22, 20, 32)),
        .tree_file     = SGR(FG(204, 200, 226) ";" BG(22, 20, 32)),
        .tree_active   = SGR("1;" FG(235, 188, 186) ";" BG(22, 20, 32)),
        .tree_sel      = SGR(FG(244, 242, 255) ";" BG(54, 50, 74)),
        .find_match    = SGR("1;" FG(246, 193, 119) ";" BG(22, 20, 32)),
        .find_match_sel = SGR("1;" FG(246, 193, 119) ";" BG(54, 50, 74)),
        .git_staged    = SGR(FG(156, 207, 216) ";" BG(22, 20, 32)),
        .git_modified  = SGR(FG(246, 193, 119) ";" BG(22, 20, 32)),
        .git_untracked = SGR(FG(196, 167, 231) ";" BG(22, 20, 32)),
        .git_conflict  = SGR("1;" FG(235, 111, 146) ";" BG(22, 20, 32)),
        .git_ignored   = SGR(FG(96, 92, 120) ";" BG(22, 20, 32)),
        .status        = SGR(FG(196, 192, 220) ";" BG(34, 31, 50)),
        .mode_normal   = SGR("1;" FG(25, 23, 36) ";" BG(235, 188, 186)),
        .mode_insert   = SGR("1;" FG(25, 23, 36) ";" BG(156, 207, 216)),
        .mode_visual   = SGR("1;" FG(25, 23, 36) ";" BG(196, 167, 231)),
        .mode_tree     = SGR("1;" FG(25, 23, 36) ";" BG(49, 116, 143)),
        .mode_command  = SGR("1;" FG(25, 23, 36) ";" BG(246, 193, 119)),
        .mode_term     = SGR("1;" FG(25, 23, 36) ";" BG(235, 111, 146)),
        .msg           = SGR(FG(196, 192, 220) ";" BG(25, 23, 36)),
        .msg_error     = SGR("1;" FG(235, 111, 146) ";" BG(25, 23, 36)),
        .syn_keyword   = SGR(FG(196, 167, 231) ";" BG(25, 23, 36)),
        .syn_type      = SGR(FG(156, 207, 216) ";" BG(25, 23, 36)),
        .syn_string    = SGR(FG(246, 193, 119) ";" BG(25, 23, 36)),
        .syn_number    = SGR(FG(235, 111, 146) ";" BG(25, 23, 36)),
        .syn_comment   = SGR("3;" FG(110, 106, 134) ";" BG(25, 23, 36)),
        .syn_preproc   = SGR(FG(235, 188, 186) ";" BG(25, 23, 36)),
        .syn_heading   = SGR("1;" FG(235, 188, 186) ";" BG(25, 23, 36)),
        .syn_link      = SGR("4;" FG(156, 207, 216) ";" BG(25, 23, 36)),
        .syn_add       = SGR(FG(156, 207, 216) ";" BG(25, 23, 36)),
        .syn_changed   = SGR(FG(246, 193, 119) ";" BG(25, 23, 36)),
        .syn_del       = SGR(FG(235, 111, 146) ";" BG(25, 23, 36)),
        .syn_bold      = SGR("1;" FG(246, 244, 255) ";" BG(25, 23, 36)),
        .syn_italic    = SGR("3;" FG(224, 222, 244) ";" BG(25, 23, 36)),
        .syn_quote     = SGR("3;" FG(156, 207, 216) ";" BG(25, 23, 36)),
        .syn_code      = SGR(FG(235, 188, 186) ";" BG(25, 23, 36)),
    };
    return &t;
}

/* Crisp warm daylight paper: ink, slate, pine and terracotta. */
static inline const Theme *theme_paper(void)
{
    static const Theme t = {
        .name          = "paper",
        .color         = 1,
        .term_fg       = 0x2e2a25,
        .term_bg       = 0xf5f1e8,
        .fade          = 25,
        .text          = SGR(FG(46, 42, 37) ";" BG(245, 241, 232)),
        .visual        = SGR(FG(32, 28, 24) ";" BG(218, 210, 194)),
        .search        = SGR("1;" FG(32, 28, 24) ";" BG(238, 196, 112)),
        .line_nr       = SGR(FG(166, 158, 145) ";" BG(245, 241, 232)),
        .line_nr_cur   = SGR("1;" FG(40, 98, 142) ";" BG(245, 241, 232)),
        .eof_tilde     = SGR(FG(192, 184, 170) ";" BG(245, 241, 232)),
        .hint          = SGR(FG(142, 134, 122) ";" BG(245, 241, 232)),
        .border        = SGR(FG(212, 204, 190) ";" BG(245, 241, 232)),
        .border_active = SGR(FG(40, 98, 142) ";" BG(245, 241, 232)),
        .header        = SGR(FG(98, 92, 84) ";" BG(232, 226, 214)),
        .header_brand  = SGR("1;" FG(40, 98, 142) ";" BG(232, 226, 214)),
        .ws_active     = SGR("1;" FG(40, 98, 142) ";" BG(245, 241, 232)),
        .ws_alert      = SGR("1;" FG(245, 241, 232) ";" BG(180, 92, 48)),
        .tab           = SGR(FG(116, 108, 98) ";" BG(236, 231, 220)),
        .tab_active    = SGR("1;" FG(245, 241, 232) ";" BG(40, 98, 142)),
        .tab_idle      = SGR(FG(92, 86, 78) ";" BG(236, 231, 220)),
        .sidebar       = SGR(FG(62, 56, 50) ";" BG(238, 233, 222)),
        .sidebar_title = SGR("1;" FG(88, 82, 74) ";" BG(238, 233, 222)),
        .tree_dir      = SGR(FG(40, 98, 142) ";" BG(238, 233, 222)),
        .tree_file     = SGR(FG(62, 56, 50) ";" BG(238, 233, 222)),
        .tree_active   = SGR("1;" FG(154, 72, 42) ";" BG(238, 233, 222)),
        .tree_sel      = SGR(FG(32, 28, 24) ";" BG(216, 208, 192)),
        .find_match    = SGR("1;" FG(154, 72, 42) ";" BG(238, 233, 222)),
        .find_match_sel = SGR("1;" FG(154, 72, 42) ";" BG(216, 208, 192)),
        .git_staged    = SGR(FG(52, 122, 68) ";" BG(238, 233, 222)),
        .git_modified  = SGR(FG(168, 102, 28) ";" BG(238, 233, 222)),
        .git_untracked = SGR(FG(40, 98, 142) ";" BG(238, 233, 222)),
        .git_conflict  = SGR("1;" FG(178, 48, 48) ";" BG(238, 233, 222)),
        .git_ignored   = SGR(FG(156, 148, 136) ";" BG(238, 233, 222)),
        .status        = SGR(FG(72, 66, 58) ";" BG(228, 222, 209)),
        .mode_normal   = SGR("1;" FG(245, 241, 232) ";" BG(40, 98, 142)),
        .mode_insert   = SGR("1;" FG(245, 241, 232) ";" BG(52, 122, 68)),
        .mode_visual   = SGR("1;" FG(245, 241, 232) ";" BG(122, 74, 146)),
        .mode_tree     = SGR("1;" FG(245, 241, 232) ";" BG(68, 118, 132)),
        .mode_command  = SGR("1;" FG(245, 241, 232) ";" BG(168, 102, 28)),
        .mode_term     = SGR("1;" FG(245, 241, 232) ";" BG(154, 72, 42)),
        .msg           = SGR(FG(72, 66, 58) ";" BG(245, 241, 232)),
        .msg_error     = SGR("1;" FG(178, 48, 48) ";" BG(245, 241, 232)),
        .syn_keyword   = SGR(FG(122, 74, 146) ";" BG(245, 241, 232)),
        .syn_type      = SGR(FG(40, 98, 142) ";" BG(245, 241, 232)),
        .syn_string    = SGR(FG(52, 122, 68) ";" BG(245, 241, 232)),
        .syn_number    = SGR(FG(168, 92, 34) ";" BG(245, 241, 232)),
        .syn_comment   = SGR("3;" FG(146, 138, 126) ";" BG(245, 241, 232)),
        .syn_preproc   = SGR(FG(154, 72, 42) ";" BG(245, 241, 232)),
        .syn_heading   = SGR("1;" FG(40, 98, 142) ";" BG(245, 241, 232)),
        .syn_link      = SGR("4;" FG(40, 98, 142) ";" BG(245, 241, 232)),
        .syn_add       = SGR(FG(52, 122, 68) ";" BG(245, 241, 232)),
        .syn_changed   = SGR(FG(168, 102, 28) ";" BG(245, 241, 232)),
        .syn_del       = SGR(FG(178, 48, 48) ";" BG(245, 241, 232)),
        .syn_bold      = SGR("1;" FG(28, 24, 20) ";" BG(245, 241, 232)),
        .syn_italic    = SGR("3;" FG(46, 42, 37) ";" BG(245, 241, 232)),
        .syn_quote     = SGR("3;" FG(88, 108, 92) ";" BG(245, 241, 232)),
        .syn_code      = SGR(FG(154, 72, 42) ";" BG(245, 241, 232)),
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

static inline const Theme *theme_at(size_t i)
{
    switch (i) {
    case 0: return theme_tokyo();
    case 1: return theme_warm();
    case 2: return theme_forest();
    case 3: return theme_rose();
    case 4: return theme_paper();
    case 5: return theme_plain();
    default: return NULL;
    }
}

static inline const Theme *theme_by_name(const char *name)
{
    if (!name || !*name)
        return NULL;
    if (strcmp(name, "warm-charcoal") == 0)
        return theme_warm();
    for (size_t i = 0;; i++) {
        const Theme *t = theme_at(i);
        if (!t)
            return NULL;
        if (strcmp(t->name, name) == 0)
            return t;
    }
}

static inline const Theme *theme_select(void)
{
    const char *nc = getenv("NO_COLOR");
    return (nc && *nc) ? theme_plain() : theme_tokyo();
}

#endif
