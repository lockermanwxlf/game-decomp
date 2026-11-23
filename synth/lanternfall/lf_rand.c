/*
 * lf_rand.c - the one random number generator. xorshift32, seeded from the
 * scenario. All gameplay randomness goes through R_Next so a replay with the
 * same seed and the same inputs is bit-identical.
 */
#include "lf.h"

static uint32 rng_state = 0x9e3779b9u;

void R_Seed(uint32 seed)
{
    rng_state = seed ? seed : 0x9e3779b9u;
    /* discard a few outputs: small seeds start in a poorly mixed state */
    R_Next();
    R_Next();
    R_Next();
}

uint32 R_Next(void)
{
    uint32 x = rng_state;

    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_state = x;
    return x;
}

/* uniform in lo..hi inclusive */
int R_Range(int lo, int hi)
{
    uint32 span;

    if (hi <= lo)
        return lo;
    span = (uint32)(hi - lo) + 1;
    return lo + (int)(R_Next() % span);
}

int R_Chance(int percent)
{
    return (int)(R_Next() % 100) < percent;
}

fixed R_Fixed(void)
{
    return (fixed)(R_Next() & (FRACUNIT - 1));
}

int R_Angle(void)
{
    return (int)(R_Next() & ANG_MASK);
}

int R_Weighted(const int *weights, int n)
{
    int total = 0, i, pick;

    for (i = 0; i < n; i++)
        total += weights[i];
    if (total <= 0)
        return 0;
    pick = R_Range(0, total - 1);
    for (i = 0; i < n; i++)
    {
        if (pick < weights[i])
            return i;
        pick -= weights[i];
    }
    return n - 1;
}

void R_Shuffle(int *a, int n)
{
    int i, j, t;

    for (i = n - 1; i > 0; i--)
    {
        j = R_Range(0, i);
        t = a[i];
        a[i] = a[j];
        a[j] = t;
    }
}

uint32 R_State(void)
{
    return rng_state;
}

void R_SetState(uint32 s)
{
    rng_state = s ? s : 0x9e3779b9u;
}

/* stateless hash noise, does not touch the RNG stream */
int R_Noise2(int x, int y, int salt)
{
    uint32 h = (uint32)x * 374761393u + (uint32)y * 668265263u + (uint32)salt * 2246822519u;

    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (int)(h & 0xff);
}

/* value noise, bilinear between lattice points every `scale` cells, 0..255 */
int R_SmoothNoise(int x, int y, int scale, int salt)
{
    int gx, gy, fx, fy, a, b, c, d, top, bottom;

    if (scale < 1)
        scale = 1;
    gx = x / scale;
    gy = y / scale;
    fx = (x % scale) * 256 / scale;
    fy = (y % scale) * 256 / scale;
    a = R_Noise2(gx, gy, salt);
    b = R_Noise2(gx + 1, gy, salt);
    c = R_Noise2(gx, gy + 1, salt);
    d = R_Noise2(gx + 1, gy + 1, salt);
    top = a + ((b - a) * fx) / 256;
    bottom = c + ((d - c) * fx) / 256;
    return top + ((bottom - top) * fy) / 256;
}

int R_Dice(int count, int sides)
{
    int total = 0;

    while (count-- > 0)
        total += R_Range(1, sides);
    return total;
}
