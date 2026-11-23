/*
 * lf_fixed.c - 16.16 fixed point math. Integer only: the sine table is built
 * at start-up from a Taylor series evaluated in 64-bit integers, so results
 * are identical on every compiler and optimisation level.
 */
#include "lf.h"

static fixed sine_table[ANG_COUNT + ANG_QUARTER];  /* extra quarter for cosine */
static fixed tan_table[ANG_COUNT / 8 + 1];          /* first octant */
static int fixed_ready;

/* 2*pi scaled by 2^30 */
#define TWO_PI_Q30 6746518852LL
#define Q30 (1LL << 30)

static long long taylor_sin_q30(long long x)
{
    long long term, sum;
    int k;

    term = x;
    sum = x;
    for (k = 1; k < 8; k++)
    {
        term = -term * x / Q30;
        term = term * x / Q30;
        term /= (2 * k) * (2 * k + 1);
        sum += term;
    }
    return sum;
}

void F_Init(void)
{
    int i;
    long long x, s;

    if (fixed_ready)
        return;

    for (i = 0; i <= ANG_QUARTER; i++)
    {
        x = TWO_PI_Q30 * i / ANG_COUNT;
        s = taylor_sin_q30(x);
        if (s > Q30)
            s = Q30;
        sine_table[i] = (fixed)((s + (1 << 13)) >> 14);
    }
    /* mirror the first quarter into the rest of the circle */
    for (i = ANG_QUARTER + 1; i < ANG_HALF; i++)
        sine_table[i] = sine_table[ANG_HALF - i];
    for (i = ANG_HALF; i < ANG_COUNT; i++)
        sine_table[i] = -sine_table[i - ANG_HALF];
    for (i = 0; i < ANG_QUARTER; i++)
        sine_table[ANG_COUNT + i] = sine_table[i];

    for (i = 0; i <= ANG_COUNT / 8; i++)
    {
        if (sine_table[i + ANG_QUARTER] == 0)
            tan_table[i] = 0x7fffffff;
        else
            tan_table[i] = F_Div(sine_table[i], sine_table[i + ANG_QUARTER]);
    }
    fixed_ready = 1;
}

fixed F_Mul(fixed a, fixed b)
{
    return (fixed)(((long long)a * b) >> FRACBITS);
}

fixed F_Div(fixed a, fixed b)
{
    long long q;

    if (b == 0)
        return a < 0 ? -0x7fffffff : 0x7fffffff;
    if ((LF_ABS(a) >> 14) >= LF_ABS(b))
        return ((a ^ b) < 0) ? -0x7fffffff : 0x7fffffff;
    q = ((long long)a * FRACUNIT) / b;
    return (fixed)q;
}

fixed F_Sin(int ang)
{
    return sine_table[ang & ANG_MASK];
}

fixed F_Cos(int ang)
{
    return sine_table[(ang & ANG_MASK) + ANG_QUARTER];
}

static unsigned long long isqrt64(unsigned long long v)
{
    unsigned long long res = 0;
    unsigned long long bit = 1ULL << 62;

    while (bit > v)
        bit >>= 2;
    while (bit != 0)
    {
        if (v >= res + bit)
        {
            v -= res + bit;
            res = (res >> 1) + bit;
        }
        else
        {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

int F_ISqrt(uint32 v)
{
    return (int)isqrt64(v);
}

fixed F_Sqrt(fixed v)
{
    if (v <= 0)
        return 0;
    return (fixed)isqrt64((unsigned long long)v << FRACBITS);
}

/*
 * Angle of the vector (dx, dy) in ANG_COUNT units. Reduce to the first octant,
 * find the octant angle by binary search in the tangent table, then unfold.
 */
int F_Atan2(fixed dy, fixed dx)
{
    fixed ax, ay, ratio;
    int lo, hi, mid, a;

    if (dx == 0 && dy == 0)
        return 0;
    ax = LF_ABS(dx);
    ay = LF_ABS(dy);
    if (ay <= ax)
        ratio = F_Div(ay, ax);
    else
        ratio = F_Div(ax, ay);

    lo = 0;
    hi = ANG_COUNT / 8;
    while (lo < hi)
    {
        mid = (lo + hi + 1) / 2;
        if (tan_table[mid] <= ratio)
            lo = mid;
        else
            hi = mid - 1;
    }
    a = lo;
    if (ay > ax)
        a = ANG_QUARTER - a;
    if (dx < 0)
        a = ANG_HALF - a;
    if (dy < 0)
        a = ANG_COUNT - a;
    return a & ANG_MASK;
}

fixed F_Dist(fixed dx, fixed dy)
{
    unsigned long long sq;

    sq = (unsigned long long)((long long)dx * dx) + (unsigned long long)((long long)dy * dy);
    return (fixed)isqrt64(sq);
}

fixed F_ApproxDist(fixed dx, fixed dy)
{
    dx = LF_ABS(dx);
    dy = LF_ABS(dy);
    if (dx < dy)
        return dx + dy - (dx >> 1);
    return dx + dy - (dy >> 1);
}

fixed F_Lerp(fixed a, fixed b, fixed t)
{
    return a + F_Mul(b - a, t);
}

fixed F_Clamp(fixed v, fixed lo, fixed hi)
{
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

/* signed shortest difference b - a, in -ANG_HALF..ANG_HALF-1 */
int F_AngleDiff(int a, int b)
{
    int d = (b - a) & ANG_MASK;

    if (d >= ANG_HALF)
        d -= ANG_COUNT;
    return d;
}

int F_TurnTowards(int cur, int want, int step)
{
    int d = F_AngleDiff(cur, want);

    if (d > step)
        d = step;
    else if (d < -step)
        d = -step;
    return (cur + d) & ANG_MASK;
}

/* 3t^2 - 2t^3 for t in 0..1 */
fixed F_SmoothStep(fixed t)
{
    fixed t2;

    t = F_Clamp(t, 0, FRACUNIT);
    t2 = F_Mul(t, t);
    return 3 * t2 - 2 * F_Mul(t2, t);
}

int F_Log2(uint32 v)
{
    int n = -1;

    while (v)
    {
        v >>= 1;
        n++;
    }
    return n;
}

fixed F_FromRatio(int num, int den)
{
    if (den == 0)
        return 0;
    return (fixed)(((long long)num * FRACUNIT) / den);
}
