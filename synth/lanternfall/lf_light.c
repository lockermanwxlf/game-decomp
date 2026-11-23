/*
 * lf_light.c - tile lighting. Sources (lit lamps, the beacon, the player's
 * lantern, thrown oil) flood outward losing one level per tile; solid tiles
 * receive light but do not pass it on. Ambient light follows the day cycle.
 */
#include "lf.h"

#define MAX_TEMP_LIGHTS 16

typedef struct {
    int tx, ty, level, ticks;
} templight_t;

static templight_t temp_lights[MAX_TEMP_LIGHTS];
static int flicker_phase;

void L_Clear(void)
{
    int x, y, i;

    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
            lf_map[y][x].light = 0;
    for (i = 0; i < MAX_TEMP_LIGHTS; i++)
        temp_lights[i].ticks = 0;
}

int L_IsNight(void)
{
    return lf_daytime >= NIGHT_START;
}

/* 0..12: full day 12, dusk and dawn ramps, night 1 (2 under a full moon) */
int L_Ambient(void)
{
    int t = lf_daytime, a;

    if (t < 80)
        a = 2 + t * 10 / 80;                 /* dawn */
    else if (t < NIGHT_START - 120)
        a = 12;
    else if (t < NIGHT_START)
        a = 12 - FIX2INT(F_SmoothStep(F_FromRatio(t - (NIGHT_START - 120), 120)) * 10);   /* dusk */
    else
        a = (lf_day % 4 == 2) ? 2 : 1;
    if (W_Kind() == WX_FOG)
        a -= 2;
    if (W_Kind() == WX_STORM)
        a -= 3;
    if (a < 0)
        a = 0;
    return a;
}

int L_At(int tx, int ty)
{
    if (!MAP_InBounds(tx, ty))
        return 0;
    return lf_map[ty][tx].light;
}

static void flood(int sx, int sy, int level)
{
    static short qx[MAP_W * MAP_H], qy[MAP_W * MAP_H];
    int head = 0, tail = 0, k;
    static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };

    if (!MAP_InBounds(sx, sy) || level <= 0)
        return;
    if (level > 15)
        level = 15;
    if (lf_map[sy][sx].light >= level)
        return;
    lf_map[sy][sx].light = (byte)level;
    qx[tail] = (short)sx;
    qy[tail] = (short)sy;
    tail++;
    while (head < tail)
    {
        int x = qx[head], y = qy[head], l;

        head++;
        l = lf_map[y][x].light - 1;
        if (l <= 0 || MAP_Solid(x, y))
            continue;
        for (k = 0; k < 4; k++)
        {
            int nx = x + dx[k], ny = y + dy[k];

            if (!MAP_InBounds(nx, ny) || lf_map[ny][nx].light >= l)
                continue;
            lf_map[ny][nx].light = (byte)l;
            qx[tail] = (short)nx;
            qy[tail] = (short)ny;
            tail++;
        }
    }
}

void L_AddSource(int tx, int ty, int level)
{
    int i, best = 0;

    for (i = 0; i < MAX_TEMP_LIGHTS; i++)
        if (temp_lights[i].ticks < temp_lights[best].ticks)
            best = i;
    temp_lights[best].tx = tx;
    temp_lights[best].ty = ty;
    temp_lights[best].level = level;
    temp_lights[best].ticks = 150;
    flood(tx, ty, level);
}

/* low-fuel lamps flicker: drop a level on some ticks */
void L_Flicker(void)
{
    flicker_phase = (flicker_phase + 1) & 31;
}

void L_Recompute(void)
{
    int x, y, i;
    entity_t *p;

    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
            lf_map[y][x].light = 0;

    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *b = &lf_buildings[i];
        int level = lf_bkind_info[b->kind].light_radius;

        if (!b->active || b->progress < 100 || level == 0)
            continue;
        if (b->kind == BK_LAMP)
        {
            if (!b->powered && b->fuel <= 0)
                continue;
            level += b->level + RS_Bonus(BONUS_LAMP);
            if (!b->powered && b->fuel < 60 && ((flicker_phase + i * 7) & 8))
                level -= 2;
        }
        flood(b->tx, b->ty, level + 1);
    }
    for (i = 0; i < MAX_TEMP_LIGHTS; i++)
    {
        templight_t *t = &temp_lights[i];

        if (t->ticks <= 0)
            continue;
        t->ticks -= 10;
        flood(t->tx, t->ty, t->level * t->ticks / 150 + 1);
    }
    p = E_Get(lf_player);
    if (p != NULL && p->state != ES_DEAD)
        flood(E_TileX(p), E_TileY(p), 5 + (INV_Count(IT_WICK) > 0));
    for (i = 0; i < lf_num_ents; i++)
        if ((lf_ents[i].flags & EF_ACTIVE) && lf_ents[i].kind == EK_BOLT)
            flood(E_TileX(&lf_ents[i]), E_TileY(&lf_ents[i]), 3);
}

/* colour index darkened for a light level 0..15 (palette rows of 16) */
int L_Shade(int color, int level)
{
    int base = color & 0xf0, shade = color & 0x0f;

    if (level >= 15)
        return color;
    shade = shade * (level + 1) / 16;
    return base | shade;
}

int L_LitPercent(void)
{
    int x, y, lit = 0, open = 0;

    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
        {
            if (MAP_Solid(x, y))
                continue;
            open++;
            if (lf_map[y][x].light >= 6)
                lit++;
        }
    return open ? lit * 100 / open : 0;
}
