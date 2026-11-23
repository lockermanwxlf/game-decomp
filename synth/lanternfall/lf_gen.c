/*
 * lf_gen.c - procedural level generation. Three styles (caves, rooms,
 * marsh) followed by shared passes: ore veins, river, smoothing, making sure
 * every open area is connected, spawn points and decoration.
 */
#include "lf.h"

static int start_x, start_y;

void GEN_Border(void)
{
    int x, y;

    for (x = 0; x < MAP_W; x++)
    {
        MAP_SetType(x, 0, TILE_VOID);
        MAP_SetType(x, MAP_H - 1, TILE_VOID);
    }
    for (y = 0; y < MAP_H; y++)
    {
        MAP_SetType(0, y, TILE_VOID);
        MAP_SetType(MAP_W - 1, y, TILE_VOID);
    }
}

/* cellular automaton: random fill, then the classic 4-5 rule */
void GEN_Caves(int fill, int steps)
{
    static byte next[MAP_H][MAP_W];
    int x, y, s, n;

    for (y = 1; y < MAP_H - 1; y++)
        for (x = 1; x < MAP_W - 1; x++)
            MAP_SetType(x, y, R_Chance(fill) ? TILE_ROCK : TILE_FLOOR);

    for (s = 0; s < steps; s++)
    {
        for (y = 1; y < MAP_H - 1; y++)
            for (x = 1; x < MAP_W - 1; x++)
            {
                n = MAP_CountAround(x, y, TILE_ROCK, 1) + MAP_CountAround(x, y, TILE_VOID, 1);
                if (MAP_Type(x, y) == TILE_ROCK)
                    next[y][x] = n >= 4;
                else
                    next[y][x] = n >= 5;
            }
        for (y = 1; y < MAP_H - 1; y++)
            for (x = 1; x < MAP_W - 1; x++)
                MAP_SetType(x, y, next[y][x] ? TILE_ROCK : TILE_FLOOR);
    }
}

void GEN_Carve(int x0, int y0, int x1, int y1, int width)
{
    int x = x0, y = y0, w, i;

    /* L-shaped corridor: horizontal first, then vertical */
    while (x != x1)
    {
        for (w = 0; w < width; w++)
            for (i = 0; i < width; i++)
                if (MAP_Type(x + i, y + w) != TILE_VOID)
                    MAP_SetType(x + i, y + w, TILE_FLOOR);
        x += x < x1 ? 1 : -1;
    }
    while (y != y1)
    {
        for (w = 0; w < width; w++)
            if (MAP_Type(x + w, y) != TILE_VOID)
                MAP_SetType(x + w, y, TILE_FLOOR);
        y += y < y1 ? 1 : -1;
    }
}

void GEN_Rooms(int count)
{
    int cx[24], cy[24];
    int i, n = 0, x, y, w, h, tries;

    for (y = 1; y < MAP_H - 1; y++)
        for (x = 1; x < MAP_W - 1; x++)
            MAP_SetType(x, y, TILE_ROCK);
    if (count > 24)
        count = 24;

    for (tries = 0; tries < count * 8 && n < count; tries++)
    {
        int ok = 1;

        w = R_Range(5, 12);
        h = R_Range(4, 9);
        x = R_Range(2, MAP_W - w - 3);
        y = R_Range(2, MAP_H - h - 3);
        for (i = 0; i < n && ok; i++)
            if (LF_ABS(cx[i] - (x + w / 2)) < (w / 2 + 4) && LF_ABS(cy[i] - (y + h / 2)) < (h / 2 + 3))
                ok = 0;
        if (!ok)
            continue;
        {
            int rx, ry;

            for (ry = y; ry < y + h; ry++)
                for (rx = x; rx < x + w; rx++)
                    MAP_SetType(rx, ry, TILE_FLOOR);
        }
        cx[n] = x + w / 2;
        cy[n] = y + h / 2;
        if (n > 0)
            GEN_Carve(cx[n - 1], cy[n - 1], cx[n], cy[n], R_Range(1, 2));
        n++;
    }
    /* a few loops so the layout is not a pure chain */
    for (i = 0; i + 2 < n; i += 3)
        GEN_Carve(cx[i], cy[i], cx[i + 2], cy[i + 2], 1);
}

void GEN_Blob(int cx, int cy, int r, int type)
{
    int x, y, d;

    for (y = cy - r; y <= cy + r; y++)
        for (x = cx - r; x <= cx + r; x++)
        {
            d = (x - cx) * (x - cx) + (y - cy) * (y - cy);
            if (d > r * r)
                continue;
            if (d > (r - 1) * (r - 1) && R_Chance(50))
                continue;
            if (MAP_Type(x, y) != TILE_VOID)
                MAP_SetType(x, y, type);
        }
}

void GEN_Marsh(void)
{
    int x, y, v;

    for (y = 1; y < MAP_H - 1; y++)
        for (x = 1; x < MAP_W - 1; x++)
        {
            v = R_SmoothNoise(x, y, 8, lf_scenario.seed) + R_SmoothNoise(x, y, 3, lf_scenario.seed + 1) / 3;
            if (v > 230)
                MAP_SetType(x, y, TILE_ROCK);
            else if (v > 175)
                MAP_SetType(x, y, TILE_FLOOR);
            else if (v > 120)
                MAP_SetType(x, y, TILE_MUD);
            else if (v > 95)
                MAP_SetType(x, y, TILE_ROOTS);
            else
                MAP_SetType(x, y, TILE_WATER);
        }
    for (x = 0; x < 6; x++)
    {
        int bx = R_Range(8, MAP_W - 8), by = R_Range(8, MAP_H - 8), br = R_Range(2, 4);

        GEN_Blob(bx, by, br, TILE_ROCK);
    }
}

void GEN_River(int horizontal)
{
    int i, pos, w, k, len;

    len = horizontal ? MAP_W : MAP_H;
    pos = horizontal ? R_Range(MAP_H / 4, 3 * MAP_H / 4) : R_Range(MAP_W / 4, 3 * MAP_W / 4);
    w = R_Range(2, 3);
    for (i = 1; i < len - 1; i++)
    {
        for (k = 0; k < w; k++)
        {
            if (horizontal)
                MAP_SetType(i, pos + k, TILE_WATER);
            else
                MAP_SetType(pos + k, i, TILE_WATER);
        }
        if (R_Chance(30))
            pos += R_Range(-1, 1);
        if (horizontal)
            pos = LF_MAX(3, LF_MIN(MAP_H - 6, pos));
        else
            pos = LF_MAX(3, LF_MIN(MAP_W - 6, pos));
        /* every so often a natural ford */
        if (i % 23 == 11)
            for (k = 0; k < w; k++)
            {
                if (horizontal)
                    MAP_SetType(i, pos + k, TILE_MUD);
                else
                    MAP_SetType(pos + k, i, TILE_MUD);
            }
    }
}

/* random walks through rock that turn it into ore or crystal */
void GEN_PlaceOre(int veins, int type)
{
    int v, x, y, len, placed = 0;

    for (v = 0; v < veins; v++)
    {
        x = R_Range(2, MAP_W - 3);
        y = R_Range(2, MAP_H - 3);
        for (len = R_Range(4, 12); len > 0; len--)
        {
            if (MAP_Type(x, y) == TILE_ROCK && MAP_CountAround(x, y, TILE_FLOOR, 1) > 0)
            {
                MAP_SetType(x, y, type);
                placed++;
            }
            x += R_Range(-1, 1);
            y += R_Range(-1, 1);
            x = LF_MAX(1, LF_MIN(MAP_W - 2, x));
            y = LF_MAX(1, LF_MIN(MAP_H - 2, y));
        }
    }
    (void)placed;
}

void GEN_Smooth(int passes)
{
    int p, x, y;

    for (p = 0; p < passes; p++)
        for (y = 1; y < MAP_H - 1; y++)
            for (x = 1; x < MAP_W - 1; x++)
            {
                int t = MAP_Type(x, y);

                /* isolated rock pillars crumble, isolated floor pockets fill */
                if (t == TILE_ROCK && MAP_CountAround(x, y, TILE_ROCK, 1) <= 1)
                    MAP_SetType(x, y, TILE_RUBBLE);
                else if (t == TILE_FLOOR && MAP_CountAround(x, y, TILE_FLOOR, 1) == 0
                         && MAP_CountAround(x, y, TILE_MUD, 1) == 0)
                    MAP_SetType(x, y, TILE_ROCK);
                else if (t == TILE_WATER && MAP_CountAround(x, y, TILE_WATER, 1) <= 1)
                    MAP_SetType(x, y, TILE_MUD);
            }
}

/*
 * Make every walkable region reachable from the largest one by carving
 * corridors from each smaller region's first tile towards the main region.
 */
void GEN_Connect(void)
{
    int regions, r, best = 1, bestsize = 0, x, y, i;
    int rx[64], ry[64];

    regions = MAP_FloodRegions();
    if (regions <= 1)
        return;
    for (r = 1; r <= regions; r++)
        if (MAP_RegionSize(r) > bestsize)
        {
            bestsize = MAP_RegionSize(r);
            best = r;
        }
    for (i = 0; i < 64; i++)
        rx[i] = -1;
    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
        {
            r = lf_map[y][x].region;
            if (r > 0 && r < 64 && rx[r] < 0)
            {
                rx[r] = x;
                ry[r] = y;
            }
        }
    for (r = 1; r <= regions && r < 64; r++)
    {
        int tx, ty, d, bd = 1 << 30;

        if (r == best || rx[r] < 0)
            continue;
        if (MAP_RegionSize(r) < 4)
        {
            /* tiny pockets are filled in instead of connected */
            for (y = 0; y < MAP_H; y++)
                for (x = 0; x < MAP_W; x++)
                    if (lf_map[y][x].region == r)
                        MAP_SetType(x, y, TILE_RUBBLE);
            continue;
        }
        tx = rx[best];
        ty = ry[best];
        for (y = 0; y < MAP_H; y += 2)
            for (x = 0; x < MAP_W; x += 2)
                if (lf_map[y][x].region == best)
                {
                    d = LF_ABS(x - rx[r]) + LF_ABS(y - ry[r]);
                    if (d < bd)
                    {
                        bd = d;
                        tx = x;
                        ty = y;
                    }
                }
        GEN_Carve(rx[r], ry[r], tx, ty, 1);
    }
    /* water carved through becomes bridges */
    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
            if (MAP_Type(x, y) == TILE_WATER && MAP_CountAround(x, y, TILE_FLOOR, 1) >= 5)
                MAP_SetType(x, y, TILE_BRIDGE);
    MAP_FloodRegions();
}

int GEN_FindStart(int *ox, int *oy)
{
    int x, y, best = -1, score;

    *ox = MAP_W / 2;
    *oy = MAP_H / 2;
    for (y = 4; y < MAP_H - 4; y++)
        for (x = 4; x < MAP_W - 4; x++)
        {
            if (!MAP_Walkable(x, y, 0))
                continue;
            score = MAP_CountAround(x, y, TILE_FLOOR, 2) * 4
                    - LF_ABS(x - MAP_W / 2) - LF_ABS(y - MAP_H / 2);
            if (score > best)
            {
                best = score;
                *ox = x;
                *oy = y;
            }
        }
    return best >= 0;
}

void GEN_PlaceSpawns(int count, int sx, int sy)
{
    int placed = 0, tries = 0, x, y;

    while (placed < count && tries < 2000)
    {
        tries++;
        if (!MAP_RandomFloor(&x, &y, 10))
            continue;
        if (LF_ABS(x - sx) + LF_ABS(y - sy) < 28)
            continue;
        if (lf_map[y][x].flags & TF_SPAWN)
            continue;
        lf_map[y][x].flags |= TF_SPAWN;
        placed++;
    }
}

void GEN_Decorate(void)
{
    int x, y;

    for (y = 1; y < MAP_H - 1; y++)
        for (x = 1; x < MAP_W - 1; x++)
        {
            if (MAP_Type(x, y) != TILE_FLOOR)
                continue;
            if (MAP_CountAround(x, y, TILE_WATER, 1) >= 2 && R_Chance(40))
                MAP_SetType(x, y, TILE_MUD);
            else if (R_Noise2(x, y, lf_scenario.seed) < 6)
                MAP_SetType(x, y, TILE_ROOTS);
            else if (R_Noise2(x, y, lf_scenario.seed + 7) < 3)
                MAP_SetType(x, y, TILE_RUBBLE);
        }
}

void GEN_Level(const scenario_t *sc)
{
    MAP_Clear(TILE_ROCK);
    switch (sc->map_style)
    {
    case 1:
        GEN_Rooms(14 + sc->difficulty * 2);
        break;
    case 2:
        GEN_Marsh();
        break;
    default:
        GEN_Caves(46 + sc->difficulty, 5);
        break;
    }
    GEN_Border();
    if (sc->map_style != 2)
        GEN_River(R_Chance(50));
    GEN_PlaceOre(18, TILE_ORE);
    GEN_PlaceOre(6 + sc->difficulty, TILE_CRYSTAL);
    GEN_Smooth(2);
    GEN_Decorate();
    GEN_Border();
    GEN_Connect();
    GEN_FindStart(&start_x, &start_y);
    GEN_PlaceSpawns(4 + sc->difficulty * 2, start_x, start_y);
}
