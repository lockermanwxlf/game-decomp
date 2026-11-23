/*
 * lf_font.c - a 3x5 pixel font for ASCII 32..95 (lower case is drawn as
 * upper case). Each glyph is one integer: five rows of three bits, top row
 * in the high bits, the left pixel of a row in that row's high bit.
 */
#include "lf.h"

#define G(a, b, c, d, e) (((a) << 12) | ((b) << 9) | ((c) << 6) | ((d) << 3) | (e))
#define CHAR_W 4
#define CHAR_H 6

static const int glyphs[64] = {
    G(0,0,0,0,0), G(2,2,2,0,2), G(5,5,0,0,0), G(5,7,5,7,5),   /*   ! " # */
    G(3,6,2,3,6), G(5,1,2,4,5), G(2,5,2,5,3), G(2,2,0,0,0),   /* $ % & ' */
    G(1,2,2,2,1), G(4,2,2,2,4), G(0,5,2,5,0), G(0,2,7,2,0),   /* ( ) * + */
    G(0,0,0,2,4), G(0,0,7,0,0), G(0,0,0,0,2), G(1,1,2,4,4),   /* , - . / */
    G(7,5,5,5,7), G(2,6,2,2,7), G(7,1,7,4,7), G(7,1,3,1,7),   /* 0 1 2 3 */
    G(5,5,7,1,1), G(7,4,7,1,7), G(7,4,7,5,7), G(7,1,1,2,2),   /* 4 5 6 7 */
    G(7,5,7,5,7), G(7,5,7,1,7), G(0,2,0,2,0), G(0,2,0,2,4),   /* 8 9 : ; */
    G(1,2,4,2,1), G(0,7,0,7,0), G(4,2,1,2,4), G(7,1,3,0,2),   /* < = > ? */
    G(7,5,7,4,7), G(2,5,7,5,5), G(6,5,6,5,6), G(3,4,4,4,3),   /* @ A B C */
    G(6,5,5,5,6), G(7,4,6,4,7), G(7,4,6,4,4), G(3,4,5,5,3),   /* D E F G */
    G(5,5,7,5,5), G(7,2,2,2,7), G(1,1,1,5,2), G(5,5,6,5,5),   /* H I J K */
    G(4,4,4,4,7), G(5,7,7,5,5), G(6,5,5,5,5), G(2,5,5,5,2),   /* L M N O */
    G(6,5,6,4,4), G(2,5,5,6,3), G(6,5,6,5,5), G(3,4,2,1,6),   /* P Q R S */
    G(7,2,2,2,2), G(5,5,5,5,7), G(5,5,5,5,2), G(5,5,7,7,5),   /* T U V W */
    G(5,5,2,5,5), G(5,5,2,2,2), G(7,1,2,4,7), G(6,4,4,4,6),   /* X Y Z [ */
    G(4,4,2,1,1), G(3,1,1,1,3), G(2,5,0,0,0), G(0,0,0,0,7),   /* \ ] ^ _ */
};

int FN_Char(int x, int y, int ch, byte color)
{
    int g, row, col;

    if (ch >= 'a' && ch <= 'z')
        ch -= 'a' - 'A';
    if (ch < 32 || ch > 95)
        ch = '?';
    g = glyphs[ch - 32];
    for (row = 0; row < 5; row++)
        for (col = 0; col < 3; col++)
            if (g & (1 << ((4 - row) * 3 + (2 - col))))
                RD_Pixel(x + col, y + row, color);
    return CHAR_W;
}

int FN_TextWidth(const char *s)
{
    return S_Len(s) * CHAR_W;
}

int FN_Text(int x, int y, const char *s, byte color)
{
    int x0 = x;

    for (; *s; s++)
    {
        if (*s == '\n')
        {
            x = x0;
            y += CHAR_H;
            continue;
        }
        x += FN_Char(x, y, *s, color);
    }
    return x - x0;
}

int FN_Centered(int y, const char *s, byte color)
{
    return FN_Text((SCREEN_W - FN_TextWidth(s)) / 2, y, s, color);
}

int FN_Number(int x, int y, int v, byte color)
{
    char buf[16];

    S_FromInt(buf, sizeof buf, v);
    return FN_Text(x, y, buf, color);
}

/* greedy word wrap into a box `w` pixels wide; returns the lines used */
int FN_Wrapped(int x, int y, int w, const char *s, byte color)
{
    char line[96];
    int lines = 0, n = 0, max_chars = w / CHAR_W;
    const char *word;

    if (max_chars > 95)
        max_chars = 95;
    while (*s)
    {
        int wl = 0;

        while (*s == ' ')
            s++;
        word = s;
        while (word[wl] && word[wl] != ' ')
            wl++;
        if (wl == 0)
            break;
        if (n > 0 && n + 1 + wl > max_chars)
        {
            line[n] = 0;
            FN_Text(x, y + lines * CHAR_H, line, color);
            lines++;
            n = 0;
        }
        if (n > 0)
            line[n++] = ' ';
        while (wl-- > 0 && n < max_chars)
            line[n++] = *s++;
        while (*s && *s != ' ')
            s++;          /* a word longer than the box is cut */
    }
    if (n > 0)
    {
        line[n] = 0;
        FN_Text(x, y + lines * CHAR_H, line, color);
        lines++;
    }
    return lines;
}
