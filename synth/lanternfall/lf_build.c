/*
 * lf_build.c - buildings: placement, construction, damage, per-kind think.
 * Every building occupies exactly one tile.
 */
#include "lf.h"

building_t lf_buildings[MAX_BUILDINGS];
int lf_num_buildings;

const bkind_info_t lf_bkind_info[NUM_BKINDS] = {
    /* name         hp   time  cost items              counts    power light */
    { "none",       0,   0,    { IT_NONE, IT_NONE },    { 0, 0 }, 0,   0 },
    { "lamp",       60,  60,   { IT_ORE, IT_CRYSTAL },  { 2, 1 }, -1,  6 },
    { "generator",  150, 160,  { IT_ORE, IT_GEAR },     { 6, 1 }, 6,   2 },
    { "turret",     120, 140,  { IT_ORE, IT_GEAR },     { 5, 1 }, -2,  1 },
    { "storage",    200, 100,  { IT_ORE, IT_PLANK },    { 4, 2 }, 0,   0 },
    { "workshop",   140, 150,  { IT_ORE, IT_PLANK },    { 5, 3 }, -2,  2 },
    { "wall",       250, 30,   { IT_ORE, IT_NONE },     { 1, 0 }, 0,   0 },
    { "beacon",     300, 240,  { IT_CRYSTAL, IT_ORE },  { 4, 4 }, -1,  9 },
    { "farm",       80,  90,   { IT_PLANK, IT_FOOD },   { 2, 1 }, 0,   0 },
    { "pylon",      60,  40,   { IT_ORE, IT_CRYSTAL },  { 2, 1 }, 0,   1 },
};

void B_Init(void)
{
    M_Set(lf_buildings, 0, sizeof lf_buildings);
    lf_num_buildings = 0;
}

int B_At(int tx, int ty)
{
    if (!MAP_InBounds(tx, ty))
        return -1;
    return lf_map[ty][tx].building;
}

int B_CanPlace(int kind, int tx, int ty)
{
    const bkind_info_t *info;
    int k;

    if (kind <= BK_NONE || kind >= NUM_BKINDS)
        return 0;
    if (!MAP_InBounds(tx, ty) || tx < 1 || ty < 1 || tx >= MAP_W - 1 || ty >= MAP_H - 1)
        return 0;
    if (!MAP_Walkable(tx, ty, 0) || lf_map[ty][tx].building >= 0)
        return 0;
    if (MAP_Type(tx, ty) == TILE_BRIDGE && kind != BK_WALL && kind != BK_LAMP)
        return 0;
    if (P_TileCollide(INT2FIX(tx) + FRAC_HALF, INT2FIX(ty) + FRAC_HALF, FRACUNIT / 2, 0))
        return 0;
    info = &lf_bkind_info[kind];
    for (k = 0; k < 2; k++)
        if (info->cost_item[k] != IT_NONE && B_ColonyCount(info->cost_item[k]) < info->cost_count[k])
            return 0;
    /* farms need soil */
    if (kind == BK_FARM && MAP_CountAround(tx, ty, TILE_MUD, 1) + MAP_CountAround(tx, ty, TILE_ROOTS, 1) == 0)
        return 0;
    return 1;
}

static int free_building_slot(void)
{
    int i;

    for (i = 0; i < MAX_BUILDINGS; i++)
        if (!lf_buildings[i].active)
            return i;
    return -1;
}

int B_Place(int kind, int tx, int ty)
{
    const bkind_info_t *info = &lf_bkind_info[kind];
    building_t *b;
    int i, k;

    if (!B_CanPlace(kind, tx, ty))
        return -1;
    i = free_building_slot();
    if (i < 0)
        return -1;
    for (k = 0; k < 2; k++)
        if (info->cost_item[k] != IT_NONE)
            B_ColonyTake(info->cost_item[k], info->cost_count[k]);

    b = &lf_buildings[i];
    M_Set(b, 0, sizeof *b);
    b->kind = kind;
    b->tx = tx;
    b->ty = ty;
    b->maxhp = info->maxhp;
    b->hp = info->maxhp / 4;
    b->level = 1;
    b->network = -1;
    b->active = 1;
    lf_map[ty][tx].building = (short)i;
    if (i >= lf_num_buildings)
        lf_num_buildings = i + 1;
    if (kind == BK_WALL)
        B_Progress(i, 100);
    PW_Rebuild();
    return i;
}

void B_Remove(int index)
{
    building_t *b;

    if (index < 0 || index >= MAX_BUILDINGS || !lf_buildings[index].active)
        return;
    b = &lf_buildings[index];
    lf_map[b->ty][b->tx].building = -1;
    if (b->kind == BK_WALL && MAP_Type(b->tx, b->ty) == TILE_WALL)
        MAP_SetType(b->tx, b->ty, TILE_RUBBLE);
    PT_Burst(INT2FIX(b->tx) + FRAC_HALF, INT2FIX(b->ty) + FRAC_HALF, 90, 12, FRACUNIT / 6);
    b->active = 0;
    while (lf_num_buildings > 0 && !lf_buildings[lf_num_buildings - 1].active)
        lf_num_buildings--;
    PW_Rebuild();
}

void B_Damage(int index, int amount)
{
    building_t *b;

    if (index < 0 || index >= MAX_BUILDINGS || !lf_buildings[index].active)
        return;
    b = &lf_buildings[index];
    b->hp -= amount;
    if (b->kind == BK_BEACON && amount > 0)
        UI_Message("the beacon is under attack", 45);
    if (b->hp <= 0)
    {
        AU_Play(SND_DIE, INT2FIX(b->tx), INT2FIX(b->ty));
        B_Remove(index);
    }
}

int B_Repair(int index, int amount)
{
    building_t *b = &lf_buildings[index];

    if (!b->active)
        return 0;
    b->hp += amount;
    if (b->hp > b->maxhp)
        b->hp = b->maxhp;
    return b->hp;
}

/* add construction progress; finishing a building returns 100 */
int B_Progress(int index, int amount)
{
    building_t *b = &lf_buildings[index];
    int time;

    if (!b->active)
        return 100;
    if (b->progress >= 100)
        return 100;
    time = lf_bkind_info[b->kind].build_time;
    b->timer += amount * 100;
    while (b->timer >= time && b->progress < 100)
    {
        b->timer -= time;
        b->progress++;
        b->hp += b->maxhp * 3 / 400;
    }
    if (b->progress >= 100)
    {
        b->progress = 100;
        b->hp = b->maxhp;
        b->timer = 0;
        if (b->kind == BK_WALL)
            MAP_SetType(b->tx, b->ty, TILE_WALL);
        if (b->kind == BK_LAMP)
            b->fuel = 600;
        if (b->kind == BK_GENERATOR)
            b->fuel = 400;
        UI_Message(lf_bkind_info[b->kind].name, 30);
        PW_Rebuild();
    }
    return b->progress;
}

int B_Upgrade(int index)
{
    building_t *b = &lf_buildings[index];

    if (!b->active || b->progress < 100 || b->level >= 3)
        return 0;
    if (!INV_Remove(IT_GEAR, b->level))
        return 0;
    b->level++;
    b->maxhp += b->maxhp / 2;
    b->hp = b->maxhp;
    return b->level;
}

/* storage keeps ore, crystal, oil and food in stock[0..3] */
static int stock_slot(int item)
{
    switch (item)
    {
    case IT_ORE: return 0;
    case IT_CRYSTAL: return 1;
    case IT_OIL: return 2;
    case IT_FOOD: return 3;
    default: return -1;
    }
}

/* what the colony owns: the player's inventory plus every finished storage */
int B_ColonyCount(int item)
{
    int i, s = stock_slot(item), n = INV_Count(item);

    if (s < 0)
        return n;
    for (i = 0; i < lf_num_buildings; i++)
        if (lf_buildings[i].active && lf_buildings[i].kind == BK_STORAGE && lf_buildings[i].progress >= 100)
            n += lf_buildings[i].stock[s];
    return n;
}

/* take from the inventory first, then from storages in index order */
int B_ColonyTake(int item, int count)
{
    int i, s = stock_slot(item), have = INV_Count(item), take;

    if (B_ColonyCount(item) < count)
        return 0;
    take = LF_MIN(have, count);
    INV_Remove(item, take);
    count -= take;
    for (i = 0; i < lf_num_buildings && count > 0 && s >= 0; i++)
    {
        building_t *b = &lf_buildings[i];

        if (!b->active || b->kind != BK_STORAGE || b->progress < 100)
            continue;
        take = LF_MIN(b->stock[s], count);
        b->stock[s] -= take;
        count -= take;
    }
    return 1;
}

int B_Store(int index, int item, int count)
{
    building_t *b;
    int s = stock_slot(item);

    if (index < 0 || index >= MAX_BUILDINGS || s < 0)
        return 0;
    b = &lf_buildings[index];
    if (!b->active || b->kind != BK_STORAGE || b->progress < 100)
        return 0;
    if (b->stock[s] + count > 200 * b->level * RS_Bonus(BONUS_STORAGE))
        return 0;
    b->stock[s] += count;
    return 1;
}

int B_Take(int index, int item, int count)
{
    building_t *b;
    int s = stock_slot(item);

    if (index < 0 || index >= MAX_BUILDINGS || s < 0)
        return 0;
    b = &lf_buildings[index];
    if (!b->active || b->stock[s] < count)
        return 0;
    b->stock[s] -= count;
    return 1;
}

int B_Count(int kind)
{
    int i, n = 0;

    for (i = 0; i < lf_num_buildings; i++)
        if (lf_buildings[i].active && lf_buildings[i].kind == kind && lf_buildings[i].progress >= 100)
            n++;
    return n;
}

/* nearest finished building of `kind` (BK_NONE = any) by Manhattan distance */
int B_Nearest(int tx, int ty, int kind, int maxr)
{
    int i, best = -1, bd = maxr + 1, d;

    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *b = &lf_buildings[i];

        if (!b->active || b->progress < 100)
            continue;
        if (kind != BK_NONE && b->kind != kind)
            continue;
        d = LF_ABS(b->tx - tx) + LF_ABS(b->ty - ty);
        if (d < bd)
        {
            bd = d;
            best = i;
        }
    }
    return best;
}

int B_Unfinished(int tx, int ty, int maxr)
{
    int i, best = -1, bd = maxr + 1, d;

    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *b = &lf_buildings[i];

        if (!b->active || b->progress >= 100)
            continue;
        d = LF_ABS(b->tx - tx) + LF_ABS(b->ty - ty);
        if (d < bd)
        {
            bd = d;
            best = i;
        }
    }
    return best;
}

/* lamps burn fuel at night unless powered; rain makes them burn faster */
void B_LampThink(building_t *b)
{
    if (!L_IsNight())
        return;
    if (b->powered)
        return;
    if (b->fuel > 0)
    {
        b->fuel--;
        if (W_Kind() == WX_RAIN && (lf_tick & 3) == 0)
            b->fuel--;
        if (W_Kind() == WX_STORM && (lf_tick & 1) == 0)
            b->fuel--;
        if (b->fuel < 0)
            b->fuel = 0;
        if (b->fuel == 0)
            UI_Message("a lamp went out", 40);
    }
}

void B_TurretThink(building_t *b, int index)
{
    fixed x = INT2FIX(b->tx) + FRAC_HALF, y = INT2FIX(b->ty) + FRAC_HALF;
    int target, id, ang, range = 5 + b->level;
    entity_t *t, *bolt;

    (void)index;
    if (!b->powered || b->timer > 0)
    {
        if (b->timer > 0)
            b->timer--;
        return;
    }
    target = E_NearestHostile(x, y, INT2FIX(range));
    if (target < 0)
        return;
    t = &lf_ents[target];
    {
        /* a ray toward the target must not hit rock first */
        fixed hx, hy, dist = F_Dist(t->x - x, t->y - y);

        if (MAP_Raycast(x, y, F_Atan2(t->y - y, t->x - x), dist, &hx, &hy) != TILE_VOID)
            return;
    }
    /* lead the target by its current velocity */
    ang = F_Atan2(t->y + t->vy * 4 - y, t->x + t->vx * 4 - x);
    id = E_Spawn(EK_BOLT, x + F_Mul(F_Cos(ang), FRACUNIT * 3 / 4), y + F_Mul(F_Sin(ang), FRACUNIT * 3 / 4));
    if (id < 0)
        return;
    bolt = &lf_ents[id];
    bolt->angle = ang;
    bolt->vx = F_Mul(F_Cos(ang), FRACUNIT * 2 / 5);
    bolt->vy = F_Mul(F_Sin(ang), FRACUNIT * 2 / 5);
    bolt->target = -1;
    bolt->param[0] = 8 + 4 * b->level + RS_Bonus(BONUS_BOLT);
    bolt->timer = 30;
    bolt->team = 0;
    b->timer = 24 - 4 * b->level;
    AU_Play(SND_SHOOT, x, y);
}

void B_GeneratorThink(building_t *b)
{
    int s;

    if (b->fuel > 0)
    {
        if ((lf_tick & 3) == 0)
            b->fuel--;
        return;
    }
    /* pull ore from the nearest storage to keep running */
    s = B_Nearest(b->tx, b->ty, BK_STORAGE, 12);
    if (s >= 0 && B_Take(s, IT_ORE, 1))
        b->fuel += 120;
    else if (INV_Remove(IT_OIL, 1))
        b->fuel += 200;
}

void B_FarmThink(building_t *b)
{
    int s;

    if (L_IsNight())
        return;
    b->timer += W_Kind() == WX_RAIN ? 2 : 1;
    if (b->timer < 400 / b->level)
        return;
    b->timer = 0;
    s = B_Nearest(b->tx, b->ty, BK_STORAGE, 20);
    if (s < 0 || !B_Store(s, IT_FOOD, 1 + b->level / 2))
        INV_Add(IT_FOOD, 1);
}

void B_WorkshopThink(building_t *b)
{
    if (!b->powered)
        return;
    if (++b->timer < 300)
        return;
    b->timer = 0;
    if (CRAFT_Can(3))               /* bolts */
        CRAFT_Do(3);
    else if (INV_Count(IT_GLASS) == 0 && CRAFT_Can(0))
        CRAFT_Do(0);
}

void B_BeaconThink(building_t *b)
{
    /* the beacon slowly heals nearby buildings and the player */
    int i;
    entity_t *p;

    if ((lf_tick % 90) != 0)
        return;
    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *o = &lf_buildings[i];

        if (o->active && o != b && o->progress >= 100
            && LF_ABS(o->tx - b->tx) + LF_ABS(o->ty - b->ty) <= 6)
            B_Repair(i, 2);
    }
    p = E_Get(lf_player);
    if (p != NULL && LF_ABS(E_TileX(p) - b->tx) + LF_ABS(E_TileY(p) - b->ty) <= 3)
        E_Heal(lf_player, 1);
}

void B_ThinkAll(void)
{
    int i;

    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *b = &lf_buildings[i];

        if (!b->active || b->progress < 100)
            continue;
        switch (b->kind)
        {
        case BK_LAMP:
            B_LampThink(b);
            break;
        case BK_TURRET:
            B_TurretThink(b, i);
            break;
        case BK_GENERATOR:
            B_GeneratorThink(b);
            break;
        case BK_FARM:
            B_FarmThink(b);
            break;
        case BK_WORKSHOP:
            B_WorkshopThink(b);
            break;
        case BK_BEACON:
            B_BeaconThink(b);
            break;
        default:
            break;
        }
    }
    if ((lf_tick & 31) == 0)
        PW_Distribute();
}
