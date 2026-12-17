/* term_color.c — xterm palette to RGB, and a minimum contrast for terminal
 * text (see term_color.h). */
#include "term_color.h"
#include "vterm.h"

/* The 16 base colours, in the warm theme's hues so `ls` and `git` look at
 * home; 0 and 8 are lifted by term_readable() like any dark colour. */
static const unsigned int base16[16] = {
    0x282828, 0xcc665c, 0x96b978, 0xe0ac64, 0x7a9cb8, 0xb48ead, 0x8fb3a3, 0xc8beb2,
    0x6e665e, 0xe07a6b, 0xb0c88c, 0xe6c07b, 0x8cb4d2, 0xc8a0be, 0xa0c8b9, 0xf0e8dc,
};

unsigned int term_rgb(unsigned int c)
{
    if (c & VT_RGB)
        return c & 0xffffffu;
    c &= 255;
    if (c < 16)
        return base16[c];
    if (c >= 232) { /* 24 greys */
        unsigned int g = 8 + (c - 232) * 10;
        return g << 16 | g << 8 | g;
    }
    c -= 16; /* the 6x6x6 cube */
    static const unsigned int step[6] = { 0, 95, 135, 175, 215, 255 };
    return step[c / 36] << 16 | step[c / 6 % 6] << 8 | step[c % 6];
}

/* Relative luminance, with gamma 2.0 standing in for sRGB's curve (no libm). */
static double luminance(unsigned int rgb)
{
    double r = (rgb >> 16 & 255) / 255.0, g = (rgb >> 8 & 255) / 255.0,
           b = (rgb & 255) / 255.0;
    return 0.2126 * r * r + 0.7152 * g * g + 0.0722 * b * b;
}

double term_contrast(unsigned int a, unsigned int b)
{
    double la = luminance(a), lb = luminance(b);
    return la > lb ? (la + 0.05) / (lb + 0.05) : (lb + 0.05) / (la + 0.05);
}

/* a moved `t` tenths of the way to `to`, channel by channel. */
static unsigned int mix(unsigned int a, unsigned int to, int t)
{
    unsigned int out = 0;
    for (int sh = 16; sh >= 0; sh -= 8) {
        int x = (int)(a >> sh & 255), y = (int)(to >> sh & 255);
        out |= (unsigned int)(x + (y - x) * t / 10) << sh;
    }
    return out;
}

unsigned int term_readable(unsigned int fg, unsigned int bg)
{
    if (term_contrast(fg, bg) >= TERM_MIN_CONTRAST)
        return fg;
    unsigned int to = luminance(bg) < 0.18 ? 0xffffffu : 0x000000u;
    for (int t = 1; t < 10; t++) {
        unsigned int c = mix(fg, to, t);
        if (term_contrast(c, bg) >= TERM_MIN_CONTRAST)
            return c;
    }
    return to;
}
