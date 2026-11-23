/*
 * lf_str.c - string helpers. The game never calls the C library's printf
 * family for game text, so formatting is identical everywhere.
 */
#include <stdarg.h>
#include "lf.h"

int S_Len(const char *s)
{
    int n = 0;

    while (s[n])
        n++;
    return n;
}

void S_Copy(char *dst, const char *src, int max)
{
    int i;

    if (max <= 0)
        return;
    for (i = 0; i < max - 1 && src[i]; i++)
        dst[i] = src[i];
    dst[i] = 0;
}

void S_Cat(char *dst, const char *src, int max)
{
    int n = S_Len(dst);

    if (n < max)
        S_Copy(dst + n, src, max - n);
}

int S_Cmp(const char *a, const char *b)
{
    while (*a && *a == *b)
    {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int lower(int c)
{
    if (c >= 'A' && c <= 'Z')
        return c + ('a' - 'A');
    return c;
}

int S_CaseCmp(const char *a, const char *b)
{
    while (*a && lower(*a) == lower(*b))
    {
        a++;
        b++;
    }
    return lower((unsigned char)*a) - lower((unsigned char)*b);
}

int S_IsSpace(int c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

int S_IsDigit(int c)
{
    return c >= '0' && c <= '9';
}

int S_IsAlpha(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

/* parse a decimal integer with optional sign; returns characters consumed */
int S_ToInt(const char *s, int *out)
{
    int i = 0, neg = 0, v = 0, any = 0;

    if (s[i] == '-' || s[i] == '+')
    {
        neg = s[i] == '-';
        i++;
    }
    while (S_IsDigit(s[i]))
    {
        v = v * 10 + (s[i] - '0');
        i++;
        any = 1;
    }
    if (!any)
        return 0;
    *out = neg ? -v : v;
    return i;
}

int S_FromInt(char *buf, int max, int v)
{
    char tmp[16];
    int n = 0, i = 0;
    unsigned int u;

    if (max <= 0)
        return 0;
    u = v < 0 ? (unsigned int)(-(v + 1)) + 1u : (unsigned int)v;
    do
    {
        tmp[n++] = (char)('0' + u % 10);
        u /= 10;
    } while (u && n < 15);
    if (v < 0 && i < max - 1)
        buf[i++] = '-';
    while (n > 0 && i < max - 1)
        buf[i++] = tmp[--n];
    buf[i] = 0;
    return i;
}

/* fixed point as d.ddd */
int S_FixedToStr(char *buf, int max, fixed v)
{
    int n, frac;

    n = 0;
    if (v < 0)
    {
        if (max > 1)
            buf[n++] = '-';
        v = -v;
    }
    n += S_FromInt(buf + n, max - n, FIX2INT(v));
    frac = ((v & (FRACUNIT - 1)) * 1000) >> FRACBITS;
    if (n < max - 4)
    {
        buf[n++] = '.';
        buf[n++] = (char)('0' + frac / 100);
        buf[n++] = (char)('0' + (frac / 10) % 10);
        buf[n++] = (char)('0' + frac % 10);
        buf[n] = 0;
    }
    return n;
}

/*
 * Minimal formatter: %d %s %c %x %f (fixed) %% and an optional width for %d.
 */
int S_Format(char *buf, int max, const char *fmt, ...)
{
    va_list ap;
    int n = 0, width;
    char num[24];
    const char *s;

    if (max <= 0)
        return 0;
    va_start(ap, fmt);
    while (*fmt && n < max - 1)
    {
        if (*fmt != '%')
        {
            buf[n++] = *fmt++;
            continue;
        }
        fmt++;
        width = 0;
        while (S_IsDigit(*fmt))
            width = width * 10 + (*fmt++ - '0');
        switch (*fmt)
        {
        case 'd':
            S_FromInt(num, sizeof num, va_arg(ap, int));
            n += S_PadLeft(buf + n, max - n, num, width);
            break;
        case 'x':
        {
            unsigned int u = va_arg(ap, unsigned int);
            int k, started = 0;

            for (k = 28; k >= 0 && n < max - 1; k -= 4)
            {
                int d = (u >> k) & 15;

                if (d || started || k == 0)
                {
                    buf[n++] = "0123456789abcdef"[d];
                    started = 1;
                }
            }
            break;
        }
        case 'f':
            S_FixedToStr(num, sizeof num, va_arg(ap, fixed));
            n += S_PadLeft(buf + n, max - n, num, width);
            break;
        case 's':
            s = va_arg(ap, const char *);
            while (*s && n < max - 1)
                buf[n++] = *s++;
            break;
        case 'c':
            buf[n++] = (char)va_arg(ap, int);
            break;
        case '%':
            buf[n++] = '%';
            break;
        default:
            buf[n++] = '?';
            break;
        }
        if (*fmt)
            fmt++;
    }
    buf[n] = 0;
    va_end(ap);
    return n;
}

int S_PadLeft(char *buf, int max, const char *s, int width)
{
    int len = S_Len(s), n = 0;

    while (len + n < width && n < max - 1)
        buf[n++] = ' ';
    while (*s && n < max - 1)
        buf[n++] = *s++;
    buf[n] = 0;
    return n;
}

uint32 S_Hash(const char *s)
{
    uint32 h = 2166136261u;

    while (*s)
    {
        h ^= (unsigned char)*s++;
        h *= 16777619u;
    }
    return h;
}

const char *S_SkipSpace(const char *s)
{
    for (;;)
    {
        while (S_IsSpace(*s))
            s++;
        if (*s == '#')
        {
            while (*s && *s != '\n')
                s++;
            continue;
        }
        return s;
    }
}

/* next identifier, number or single punctuation character; 0 at end */
int S_NextToken(const char **sp, char *tok, int max)
{
    const char *s = S_SkipSpace(*sp);
    int n = 0;

    if (!*s)
    {
        *sp = s;
        tok[0] = 0;
        return 0;
    }
    if (S_IsAlpha(*s))
    {
        while ((S_IsAlpha(*s) || S_IsDigit(*s)) && n < max - 1)
            tok[n++] = *s++;
    }
    else if (S_IsDigit(*s) || (*s == '-' && S_IsDigit(s[1])))
    {
        tok[n++] = *s++;
        while (S_IsDigit(*s) && n < max - 1)
            tok[n++] = *s++;
    }
    else
    {
        tok[n++] = *s++;
    }
    tok[n] = 0;
    *sp = s;
    return n;
}

void S_Upper(char *s)
{
    for (; *s; s++)
        if (*s >= 'a' && *s <= 'z')
            *s = (char)(*s - ('a' - 'A'));
}
