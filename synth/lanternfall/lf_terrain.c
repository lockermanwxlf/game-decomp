/*
 * lf_terrain.c - slow changes to the ground. Each tick one band of rows is
 * processed so the cost is spread out: rain floods mud next to water, the sun
 * dries mud, roots creep through the dark at night, rubble settles, and
 * embers start fires that run along roots.
 */
#include "lf.h"

#define BAND 8
#define MAX_FIRES 32

typedef struct {
    int tx, ty, ticks;
} fire_t;

static fire_t fires[MAX_FIRES];
static int band;
static int changes;
static int wetness;          /* 0..100, rises in rain */

void T_Init(void)
{
    int i;

    for (i = 0; i < MAX_FIRES; i++)
        fires[i].ticks = 0;
    band = 0;
    changes = 0;
    wetness = 20;
}

int T_Changes(void)
{
    return changes;
}

int T_Wetness(void)
{
    return wetness;
}

int T_CountType(int type)
{
    int x, y, n = 0;

    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
            n += lf_map[y][x].type == type;
    return n;
}

void T_RainFlood(int y0, int y1)
{
    int x, y;

    for (y = y0; y < y1; y++)
        for (x = 1; x < MAP_W - 1; x++)
        {
            if (MAP_Type(x, y) != TILE_MUD || lf_map[y][x].building >= 0)
                continue;
            if (MAP_CountAround(x, y, TILE_WATER, 1) >= 3 && R_Noise2(x, y, lf_tick) < wetness)
            {
                MAP_SetType(x, y, TILE_WATER);
                changes++;
            }
        }
}

void T_DryMud(int y0, int y1)
{
    int x, y;

    for (y = y0; y < y1; y++)
        for (x = 1; x < MAP_W - 1; x++)
        {
            if (MAP_Type(x, y) == TILE_MUD && MAP_CountAround(x, y, TILE_WATER, 1) == 0
                && R_Noise2(x, y, lf_tick + 3) < 100 - wetness)
            {
                MAP_SetType(x, y, TILE_FLOOR);
                changes++;
            }
            else if (MAP_Type(x, y) == TILE_WATER && MAP_CountAround(x, y, TILE_WATER, 1) <= 1
                     && wetness < 10)
            {
                MAP_SetType(x, y, TILE_MUD);
                changes++;
            }
        }
}

void T_GrowRoots(int y0, int y1)
{
    int x, y;

    for (y = y0; y < y1; y++)
        for (x = 1; x < MAP_W - 1; x++)
        {
            if (MAP_Type(x, y) != TILE_FLOOR || L_At(x, y) > 2 || lf_map[y][x].building >= 0)
                continue;
            if (MAP_CountAround(x, y, TILE_ROOTS, 1) >= 3 && R_Noise2(x, y, lf_tick + 11) < 12)
            {
                MAP_SetType(x, y, TILE_ROOTS);
                changes++;
            }
        }
}

void T_SettleRubble(int y0, int y1)
{
    int x, y;

    for (y = y0; y < y1; y++)
        for (x = 1; x < MAP_W - 1; x++)
            if (MAP_Type(x, y) == TILE_RUBBLE && R_Noise2(x, y, lf_tick + 23) < 4)
            {
                MAP_SetType(x, y, TILE_FLOOR);
                changes++;
            }
}

int T_Burning(int tx, int ty)
{
    int i;

    for (i = 0; i < MAX_FIRES; i++)
        if (fires[i].ticks > 0 && fires[i].tx == tx && fires[i].ty == ty)
            return 1;
    return 0;
}

void T_Ignite(int tx, int ty)
{
    int i;

    if (!MAP_InBounds(tx, ty) || T_Burning(tx, ty))
        return;
    if (MAP_Type(tx, ty) != TILE_ROOTS && B_At(tx, ty) < 0)
        return;
    for (i = 0; i < MAX_FIRES; i++)
        if (fires[i].ticks <= 0)
        {
            fires[i].tx = tx;
            fires[i].ty = ty;
            fires[i].ticks = 90;
            L_AddSource(tx, ty, 9);
            return;
        }
}

int T_FireCount(void)
{
    int i, n = 0;

    for (i = 0; i < MAX_FIRES; i++)
        n += fires[i].ticks > 0;
    return n;
}

/* every fire burns down; while burning it can jump to neighbouring roots */
void T_SpreadFire(void)
{
    static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
    int i, k;

    for (i = 0; i < MAX_FIRES; i++)
    {
        fire_t *f = &fires[i];

        if (f->ticks <= 0)
            continue;
        f->ticks -= W_Kind() == WX_RAIN || W_Kind() == WX_STORM ? 3 : 1;
        if ((f->ticks & 15) == 0)
        {
            int b = B_At(f->tx, f->ty);

            if (b >= 0)
                B_Damage(b, 6);
            P_Explode(INT2FIX(f->tx) + FRAC_HALF, INT2FIX(f->ty) + FRAC_HALF, FRACUNIT, 4, -1);
            for (k = 0; k < 4; k++)
                if (MAP_Type(f->tx + dx[k], f->ty + dy[k]) == TILE_ROOTS && R_Chance(35))
                    T_Ignite(f->tx + dx[k], f->ty + dy[k]);
        }
        if (f->ticks <= 0)
        {
            if (MAP_Type(f->tx, f->ty) == TILE_ROOTS)
                MAP_SetType(f->tx, f->ty, TILE_FLOOR);
            MAP_Scorch(f->tx, f->ty, 0);
            changes++;
        }
    }
}

void T_Tick(void)
{
    int y0, y1;

    if (W_Kind() == WX_RAIN || W_Kind() == WX_STORM)
        wetness = LF_MIN(100, wetness + ((lf_tick & 7) == 0));
    else if (!L_IsNight() && (lf_tick & 15) == 0)
        wetness = LF_MAX(0, wetness - 1);
    if (W_Kind() == WX_EMBERS && (lf_tick % 50) == 0)
    {
        int x, y, rx, ry;

        rx = R_Range(1, MAP_W - 2);
        ry = R_Range(1, MAP_H - 2);
        if (MAP_NearestOfType(rx, ry, TILE_ROOTS, 6, &x, &y))
            T_Ignite(x, y);
    }
    T_SpreadFire();

    if ((lf_tick & 7) != 0)
        return;
    y0 = band * BAND;
    y1 = LF_MIN(MAP_H - 1, y0 + BAND);
    band = (band + 1) % ((MAP_H + BAND - 1) / BAND);
    if (y0 < 1)
        y0 = 1;
    if (wetness > 60)
        T_RainFlood(y0, y1);
    else
        T_DryMud(y0, y1);
    if (L_IsNight())
        T_GrowRoots(y0, y1);
    T_SettleRubble(y0, y1);
}
