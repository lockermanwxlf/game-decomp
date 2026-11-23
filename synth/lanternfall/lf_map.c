/*
 * lf_map.c - the tile grid: queries, mining, line of sight, regions.
 */
#include "lf.h"

tile_t lf_map[MAP_H][MAP_W];

static const int tile_flags[NUM_TILES] = {
    TF_SOLID,                 /* VOID */
    0,                        /* FLOOR */
    TF_SOLID | TF_MINEABLE,   /* ROCK */
    TF_SOLID | TF_MINEABLE,   /* ORE */
    TF_SOLID | TF_MINEABLE,   /* CRYSTAL */
    TF_LIQUID,                /* WATER */
    0,                        /* MUD */
    0,                        /* ROOTS */
    TF_SOLID | TF_BUILT,      /* WALL */
    TF_BUILT,                 /* DOOR */
    TF_BUILT,                 /* BRIDGE */
    0                         /* RUBBLE */
};

static const int tile_cost[NUM_TILES] = { 0, 10, 0, 0, 0, 40, 25, 15, 0, 12, 10, 18 };
static int region_sizes[MAP_W * MAP_H / 2 + 2];
static int num_regions;

int MAP_TileFlags(int type)
{
    if (type < 0 || type >= NUM_TILES)
        return TF_SOLID;
    return tile_flags[type];
}

int MAP_InBounds(int x, int y)
{
    return x >= 0 && y >= 0 && x < MAP_W && y < MAP_H;
}

int MAP_Index(int x, int y)
{
    return y * MAP_W + x;
}

void MAP_FromIndex(int idx, int *x, int *y)
{
    *x = idx % MAP_W;
    *y = idx / MAP_W;
}

void MAP_Clear(int type)
{
    int x, y;

    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
        {
            lf_map[y][x].type = (byte)type;
            lf_map[y][x].flags = (byte)MAP_TileFlags(type);
            lf_map[y][x].light = 0;
            lf_map[y][x].amount = 0;
            lf_map[y][x].building = -1;
            lf_map[y][x].region = 0;
        }
}

tile_t *MAP_Tile(int x, int y)
{
    static tile_t outside;

    if (!MAP_InBounds(x, y))
    {
        outside.type = TILE_VOID;
        outside.flags = TF_SOLID;
        outside.light = 0;
        outside.amount = 0;
        outside.building = -1;
        outside.region = 0;
        return &outside;
    }
    return &lf_map[y][x];
}

int MAP_Type(int x, int y)
{
    if (!MAP_InBounds(x, y))
        return TILE_VOID;
    return lf_map[y][x].type;
}

void MAP_SetType(int x, int y, int type)
{
    tile_t *t;

    if (!MAP_InBounds(x, y))
        return;
    t = &lf_map[y][x];
    t->type = (byte)type;
    /* keep the per-tile flags that are not implied by the type */
    t->flags = (byte)((t->flags & (TF_EXPLORED | TF_SCORCHED | TF_SPAWN | TF_MARKED)) | MAP_TileFlags(type));
    if (type == TILE_ORE)
        t->amount = 40;
    else if (type == TILE_CRYSTAL)
        t->amount = 20;
    else if (type == TILE_ROCK)
        t->amount = 3;
    else
        t->amount = 0;
}

int MAP_Solid(int x, int y)
{
    if (!MAP_InBounds(x, y))
        return 1;
    return (lf_map[y][x].flags & TF_SOLID) != 0;
}

int MAP_Walkable(int x, int y, int flying)
{
    tile_t *t;

    if (!MAP_InBounds(x, y))
        return 0;
    t = &lf_map[y][x];
    if (flying)
        return t->type != TILE_VOID && !(t->type == TILE_WALL);
    if (t->flags & TF_SOLID)
        return 0;
    if ((t->flags & TF_LIQUID) && t->type != TILE_BRIDGE)
        return 0;
    return 1;
}

int MAP_MoveCost(int x, int y)
{
    int c;

    if (!MAP_InBounds(x, y))
        return 0;
    c = tile_cost[lf_map[y][x].type];
    if (lf_map[y][x].building >= 0 && lf_map[y][x].type != TILE_DOOR)
        c += 30;
    return c;
}

int MAP_CountAround(int x, int y, int type, int radius)
{
    int dx, dy, n = 0;

    for (dy = -radius; dy <= radius; dy++)
        for (dx = -radius; dx <= radius; dx++)
        {
            if (dx == 0 && dy == 0)
                continue;
            if (MAP_Type(x + dx, y + dy) == type)
                n++;
        }
    return n;
}

/* Bresenham; true if no solid tile strictly between the endpoints */
int MAP_LineOfSight(int x0, int y0, int x1, int y1)
{
    int dx = LF_ABS(x1 - x0), dy = -LF_ABS(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;

    for (;;)
    {
        if (x0 == x1 && y0 == y1)
            return 1;
        e2 = 2 * err;
        if (e2 >= dy)
        {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx)
        {
            err += dx;
            y0 += sy;
        }
        if ((x0 != x1 || y0 != y1) && MAP_Solid(x0, y0))
            return 0;
    }
}

/*
 * March along a ray in quarter-tile steps. Returns the type of the solid tile
 * hit (or TILE_VOID if maxdist was reached) and the hit position.
 */
int MAP_Raycast(fixed x, fixed y, int ang, fixed maxdist, fixed *hitx, fixed *hity)
{
    fixed step = FRACUNIT / 4, d = 0;
    fixed dx = F_Mul(F_Cos(ang), step), dy = F_Mul(F_Sin(ang), step);
    int tx, ty;

    while (d < maxdist)
    {
        x += dx;
        y += dy;
        d += step;
        tx = FIX2INT(x);
        ty = FIX2INT(y);
        if (MAP_Solid(tx, ty))
        {
            *hitx = x;
            *hity = y;
            return MAP_Type(tx, ty);
        }
    }
    *hitx = x;
    *hity = y;
    return TILE_VOID;
}

/* label 4-connected walkable regions with a scanline-free explicit stack */
int MAP_FloodRegions(void)
{
    static short stack[MAP_W * MAP_H];
    int x, y, sp, cx, cy, idx, k;
    static const int ddx[4] = { 1, -1, 0, 0 }, ddy[4] = { 0, 0, 1, -1 };

    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
            lf_map[y][x].region = 0;
    num_regions = 0;

    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
        {
            if (lf_map[y][x].region || !MAP_Walkable(x, y, 0))
                continue;
            if (num_regions + 1 >= (int)(sizeof region_sizes / sizeof region_sizes[0]))
                return num_regions;
            num_regions++;
            region_sizes[num_regions] = 0;
            sp = 0;
            stack[sp++] = (short)MAP_Index(x, y);
            lf_map[y][x].region = (unsigned short)num_regions;
            while (sp > 0)
            {
                idx = stack[--sp];
                MAP_FromIndex(idx, &cx, &cy);
                region_sizes[num_regions]++;
                for (k = 0; k < 4; k++)
                {
                    int nx = cx + ddx[k], ny = cy + ddy[k];

                    if (!MAP_Walkable(nx, ny, 0) || lf_map[ny][nx].region)
                        continue;
                    lf_map[ny][nx].region = (unsigned short)num_regions;
                    stack[sp++] = (short)MAP_Index(nx, ny);
                }
            }
        }
    return num_regions;
}

int MAP_RegionSize(int region)
{
    if (region <= 0 || region > num_regions)
        return 0;
    return region_sizes[region];
}

/* nearest tile of `type` by expanding square rings */
int MAP_NearestOfType(int x, int y, int type, int maxr, int *ox, int *oy)
{
    int r, i, cx, cy;

    if (MAP_Type(x, y) == type)
    {
        *ox = x;
        *oy = y;
        return 1;
    }
    for (r = 1; r <= maxr; r++)
    {
        for (i = -r; i <= r; i++)
        {
            int cand[4][2];
            int k;

            cand[0][0] = x + i; cand[0][1] = y - r;
            cand[1][0] = x + i; cand[1][1] = y + r;
            cand[2][0] = x - r; cand[2][1] = y + i;
            cand[3][0] = x + r; cand[3][1] = y + i;
            for (k = 0; k < 4; k++)
            {
                cx = cand[k][0];
                cy = cand[k][1];
                if (MAP_Type(cx, cy) == type)
                {
                    *ox = cx;
                    *oy = cy;
                    return 1;
                }
            }
        }
    }
    return 0;
}

/*
 * Dig at a mineable tile. Returns the item produced (IT_NONE if nothing yet).
 * Tiles have hit points in `amount`; ore and crystal yield several items
 * before they collapse to floor.
 */
int MAP_Mine(int x, int y, int power)
{
    tile_t *t;
    int yield = IT_NONE;

    if (!MAP_InBounds(x, y))
        return IT_NONE;
    t = &lf_map[y][x];
    if (!(t->flags & TF_MINEABLE))
        return IT_NONE;

    switch (t->type)
    {
    case TILE_ROCK:
        if (t->amount > power)
            t->amount = (byte)(t->amount - power);
        else
            MAP_SetType(x, y, R_Chance(30) ? TILE_RUBBLE : TILE_FLOOR);
        break;
    case TILE_ORE:
        if (t->amount > power)
        {
            t->amount = (byte)(t->amount - power);
            if (t->amount % 4 < (unsigned)power)
                yield = IT_ORE;
        }
        else
        {
            MAP_SetType(x, y, TILE_FLOOR);
            yield = IT_ORE;
        }
        break;
    case TILE_CRYSTAL:
        if (t->amount > power)
        {
            t->amount = (byte)(t->amount - power);
            if (t->amount % 5 == 0)
                yield = IT_CRYSTAL;
        }
        else
        {
            MAP_SetType(x, y, TILE_FLOOR);
            yield = IT_CRYSTAL;
        }
        break;
    default:
        break;
    }
    return yield;
}

void MAP_Explore(int cx, int cy, int radius)
{
    int x, y;

    for (y = cy - radius; y <= cy + radius; y++)
        for (x = cx - radius; x <= cx + radius; x++)
        {
            if (!MAP_InBounds(x, y))
                continue;
            if ((x - cx) * (x - cx) + (y - cy) * (y - cy) > radius * radius)
                continue;
            if (MAP_LineOfSight(cx, cy, x, y) || MAP_Solid(x, y))
                lf_map[y][x].flags |= TF_EXPLORED;
        }
}

int MAP_ExploredPercent(void)
{
    int x, y, n = 0, open = 0;

    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
        {
            if (lf_map[y][x].type == TILE_VOID)
                continue;
            open++;
            if (lf_map[y][x].flags & TF_EXPLORED)
                n++;
        }
    return open ? n * 100 / open : 0;
}

void MAP_Scorch(int cx, int cy, int radius)
{
    int x, y;

    for (y = cy - radius; y <= cy + radius; y++)
        for (x = cx - radius; x <= cx + radius; x++)
        {
            if (!MAP_InBounds(x, y))
                continue;
            if (LF_ABS(x - cx) + LF_ABS(y - cy) > radius)
                continue;
            lf_map[y][x].flags |= TF_SCORCHED;
            if (lf_map[y][x].type == TILE_ROOTS)
                MAP_SetType(x, y, TILE_FLOOR);
        }
}

int MAP_Checksum(void)
{
    int x, y;
    uint32 h = 0;

    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
            h = h * 31 + lf_map[y][x].type * 7 + lf_map[y][x].amount;
    return (int)(h & 0x7fffffff);
}

int MAP_RandomFloor(int *ox, int *oy, int tries)
{
    int x, y;

    while (tries-- > 0)
    {
        x = R_Range(1, MAP_W - 2);
        y = R_Range(1, MAP_H - 2);
        if (MAP_Walkable(x, y, 0) && lf_map[y][x].building < 0)
        {
            *ox = x;
            *oy = y;
            return 1;
        }
    }
    return 0;
}
