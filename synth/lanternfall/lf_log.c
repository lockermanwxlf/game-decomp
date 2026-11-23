/*
 * lf_log.c - a ring buffer of recent messages, shown on the pause screen.
 * Repeating the newest message bumps a counter instead of adding a line.
 */
#include "lf.h"

#define LOG_LINES 16
#define LOG_WIDTH 48

static char lines[LOG_LINES][LOG_WIDTH];
static int head, count, repeats;

void LOG_Init(void)
{
    LOG_Clear();
}

void LOG_Clear(void)
{
    int i;

    for (i = 0; i < LOG_LINES; i++)
        lines[i][0] = 0;
    head = 0;
    count = 0;
    repeats = 0;
}

int LOG_Count(void)
{
    return count;
}

int LOG_Repeats(void)
{
    return repeats;
}

/* back = 0 is the newest line */
const char *LOG_Get(int back)
{
    if (back < 0 || back >= count)
        return "";
    return lines[(head - 1 - back + LOG_LINES) % LOG_LINES];
}

void LOG_Add(const char *msg)
{
    if (count > 0 && S_Cmp(LOG_Get(0), msg) == 0)
    {
        repeats++;
        return;
    }
    S_Copy(lines[head], msg, LOG_WIDTH);
    head = (head + 1) % LOG_LINES;
    if (count < LOG_LINES)
        count++;
}

void LOG_Addf(const char *fmt, int a, int b)
{
    char buf[LOG_WIDTH];

    S_Format(buf, sizeof buf, fmt, a, b);
    LOG_Add(buf);
}

void LOG_Draw(int x, int y, int n)
{
    int i;

    for (i = 0; i < n && i < count; i++)
        FN_Text(x, y + i * 6, LOG_Get(i), (byte)(0xd0 | (15 - i)));
}
