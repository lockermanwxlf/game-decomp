/*
 * lf_ent.c - entity pool, damage, spatial grid queries, path following.
 * Entities refer to each other by index, never by pointer.
 */
#include "lf.h"

entity_t lf_ents[MAX_ENTS];
int lf_num_ents;
int lf_player = -1;

#define CELL_SHIFT 2            /* 4x4 tiles per grid cell */
#define GRID_W ((MAP_W >> CELL_SHIFT) + 1)
#define GRID_H ((MAP_H >> CELL_SHIFT) + 1)
static int grid[GRID_H][GRID_W];

const ekind_info_t lf_ekind_info[NUM_EKINDS] = {
    /* hp  radius          speed            flags                                    dmg sight fear spr */
    { 0,   0,              0,               0,                                       0,  0,  0,  0 },  /* NONE */
    { 100, FRACUNIT * 3/8, FRACUNIT / 9,    EF_SOLID | EF_SHOOTABLE,                 0,  8,  0,  1 },  /* PLAYER */
    { 40,  FRACUNIT / 4,   FRACUNIT / 12,   EF_SOLID | EF_SHOOTABLE,                 0,  6,  0,  2 },  /* DRONE */
    { 30,  FRACUNIT / 4,   FRACUNIT / 10,   EF_SOLID | EF_SHOOTABLE | EF_HOSTILE,    6,  7,  9,  3 },  /* GLOOMLING */
    { 120, FRACUNIT * 7/16, FRACUNIT / 16,   EF_SOLID | EF_SHOOTABLE | EF_HOSTILE,    18, 6,  12, 4 },  /* GLOOMBRUTE */
    { 20,  FRACUNIT / 5,   FRACUNIT / 7,    EF_SHOOTABLE | EF_HOSTILE | EF_FLYING,   4,  9,  6,  5 },  /* WISP */
    { 200, FRACUNIT * 3/8, FRACUNIT / 20,   EF_SOLID | EF_SHOOTABLE,                 0,  4,  0,  6 },  /* CARAVAN */
    { 1,   FRACUNIT / 8,   FRACUNIT / 2,    EF_PROJECTILE,                           12, 0,  0,  7 },  /* BOLT */
    { 1,   FRACUNIT / 8,   FRACUNIT / 5,    EF_PROJECTILE | EF_HOSTILE,              5,  0,  0,  8 },  /* SPORE */
    { 1,   FRACUNIT / 4,   0,               0,                                       0,  0,  0,  9 },  /* PICKUP */
    { 5,   FRACUNIT / 8,   FRACUNIT / 11,   EF_FLYING,                               0,  5,  0,  10 }, /* MOTH */
};

void E_Init(void)
{
    M_Set(lf_ents, 0, sizeof lf_ents);
    lf_num_ents = 0;
    lf_player = -1;
}

static void init_entity(entity_t *e, int kind, fixed x, fixed y)
{
    const ekind_info_t *info = &lf_ekind_info[kind];

    M_Set(e, 0, sizeof *e);
    e->kind = kind;
    e->flags = EF_ACTIVE | info->flags;
    e->x = x;
    e->y = y;
    e->radius = info->radius;
    e->health = info->maxhealth;
    e->maxhealth = info->maxhealth;
    e->state = ES_IDLE;
    e->target = -1;
    e->goal_x = -1;
    e->goal_y = -1;
    e->carry_item = IT_NONE;
    e->next_in_cell = -1;
    e->team = (info->flags & EF_HOSTILE) ? 1 : 0;
}

/* first free slot, so indices are reused deterministically */
int E_Spawn(int kind, fixed x, fixed y)
{
    int i;

    if (kind <= EK_NONE || kind >= NUM_EKINDS)
        return -1;
    for (i = 0; i < MAX_ENTS; i++)
    {
        if (lf_ents[i].flags & EF_ACTIVE)
            continue;
        init_entity(&lf_ents[i], kind, x, y);
        if (i >= lf_num_ents)
            lf_num_ents = i + 1;
        return i;
    }
    return -1;
}

void E_Remove(int id)
{
    if (id < 0 || id >= MAX_ENTS)
        return;
    lf_ents[id].flags = 0;
    lf_ents[id].kind = EK_NONE;
    while (lf_num_ents > 0 && !(lf_ents[lf_num_ents - 1].flags & EF_ACTIVE))
        lf_num_ents--;
}

entity_t *E_Get(int id)
{
    if (id < 0 || id >= MAX_ENTS || !(lf_ents[id].flags & EF_ACTIVE))
        return NULL;
    return &lf_ents[id];
}

int E_Alive(int id)
{
    entity_t *e = E_Get(id);

    return e != NULL && e->state != ES_DEAD && e->health > 0;
}

int E_Count(int kind)
{
    int i, n = 0;

    for (i = 0; i < lf_num_ents; i++)
        if ((lf_ents[i].flags & EF_ACTIVE) && lf_ents[i].kind == kind)
            n++;
    return n;
}

int E_CountHostile(void)
{
    int i, n = 0;

    for (i = 0; i < lf_num_ents; i++)
        if ((lf_ents[i].flags & (EF_ACTIVE | EF_HOSTILE)) == (EF_ACTIVE | EF_HOSTILE)
            && !(lf_ents[i].flags & EF_PROJECTILE) && lf_ents[i].state != ES_DEAD)
            n++;
    return n;
}

void E_Kill(int id, int source)
{
    entity_t *e = E_Get(id);

    if (e == NULL || e->state == ES_DEAD)
        return;
    e->health = 0;
    e->state = ES_DEAD;
    e->timer = 20;
    e->flags &= ~(EF_SOLID | EF_SHOOTABLE);
    PT_Burst(e->x, e->y, e->team ? 40 : 200, 10, FRACUNIT / 8);
    AU_Play(SND_DIE, e->x, e->y);
    if (e->team == 1)
    {
        ST_Event(STAT_KILLS, 1);
        lf_score += e->kind == EK_GLOOMBRUTE ? 50 : 10;
        if (R_Chance(e->kind == EK_GLOOMBRUTE ? 80 : 25))
            IT_DropAt(R_Chance(50) ? IT_CRYSTAL : IT_OIL, 1, e->x, e->y);
    }
    if (e->kind == EK_PLAYER)
        PL_Die();
    if (e->carry_item != IT_NONE && e->carry_count > 0)
        IT_DropAt(e->carry_item, e->carry_count, e->x, e->y);
    (void)source;
}

void E_Damage(int id, int amount, int source)
{
    entity_t *e = E_Get(id);

    if (e == NULL || !(e->flags & EF_SHOOTABLE) || amount <= 0)
        return;
    if (e->kind == EK_PLAYER)
    {
        amount -= INV_Count(IT_PLANK) > 5 ? 1 : 0;
        ST_Event(STAT_DAMAGE_TAKEN, amount);
        FX_Flash(0xb6, 6);
        FX_Shake(1 + amount / 8, 6);
    }
    e->health -= amount;
    AU_Play(SND_HIT, e->x, e->y);
    PT_Spawn(e->x, e->y, 1, 3);
    if (e->health <= 0)
    {
        E_Kill(id, source);
        return;
    }
    if (e->team == 1 && source >= 0)
    {
        e->target = source;
        if (e->state != ES_FLEE)
            AI_SetState(id, ES_ATTACK, 30);
    }
}

void E_Heal(int id, int amount)
{
    entity_t *e = E_Get(id);

    if (e == NULL || e->state == ES_DEAD)
        return;
    e->health += amount;
    if (e->health > e->maxhealth)
        e->health = e->maxhealth;
}

int E_TileX(const entity_t *e)
{
    return FIX2INT(e->x);
}

int E_TileY(const entity_t *e)
{
    return FIX2INT(e->y);
}

fixed E_DistTo(const entity_t *a, const entity_t *b)
{
    return F_Dist(b->x - a->x, b->y - a->y);
}

void E_FaceTowards(entity_t *e, fixed x, fixed y, int step)
{
    int want = F_Atan2(y - e->y, x - e->x);

    e->angle = F_TurnTowards(e->angle, want, step);
}

void E_GridRebuild(void)
{
    int i, gx, gy;

    for (gy = 0; gy < GRID_H; gy++)
        for (gx = 0; gx < GRID_W; gx++)
            grid[gy][gx] = -1;
    /* insert in reverse so each chain is in ascending index order */
    for (i = lf_num_ents - 1; i >= 0; i--)
    {
        entity_t *e = &lf_ents[i];

        if (!(e->flags & EF_ACTIVE))
            continue;
        gx = E_TileX(e) >> CELL_SHIFT;
        gy = E_TileY(e) >> CELL_SHIFT;
        if (gx < 0 || gy < 0 || gx >= GRID_W || gy >= GRID_H)
        {
            e->next_in_cell = -1;
            continue;
        }
        e->next_in_cell = grid[gy][gx];
        grid[gy][gx] = i;
    }
}

/* entities within r of (x, y) that have all `flags`; ascending index order */
int E_QueryRadius(fixed x, fixed y, fixed r, int *out, int max, int flags)
{
    int gx0, gy0, gx1, gy1, gx, gy, i, n = 0, k;
    fixed d;

    gx0 = LF_MAX(0, FIX2INT(x - r) >> CELL_SHIFT);
    gy0 = LF_MAX(0, FIX2INT(y - r) >> CELL_SHIFT);
    gx1 = LF_MIN(GRID_W - 1, FIX2INT(x + r) >> CELL_SHIFT);
    gy1 = LF_MIN(GRID_H - 1, FIX2INT(y + r) >> CELL_SHIFT);
    for (gy = gy0; gy <= gy1; gy++)
        for (gx = gx0; gx <= gx1; gx++)
            for (i = grid[gy][gx]; i >= 0; i = lf_ents[i].next_in_cell)
            {
                entity_t *e = &lf_ents[i];

                if ((e->flags & flags) != flags || !(e->flags & EF_ACTIVE))
                    continue;
                d = F_Dist(e->x - x, e->y - y);
                if (d > r + e->radius || n >= max)
                    continue;
                /* insertion sort keeps the result independent of cell order */
                for (k = n; k > 0 && out[k - 1] > i; k--)
                    out[k] = out[k - 1];
                out[k] = i;
                n++;
            }
    return n;
}

int E_Nearest(fixed x, fixed y, fixed maxr, int kindmask, int excl)
{
    int ids[64], n, i, best = -1;
    fixed bd = 0x7fffffff, d;

    n = E_QueryRadius(x, y, maxr, ids, 64, EF_ACTIVE);
    for (i = 0; i < n; i++)
    {
        entity_t *e = &lf_ents[ids[i]];

        if (ids[i] == excl || !(kindmask & (1 << e->kind)) || e->state == ES_DEAD)
            continue;
        d = F_ApproxDist(e->x - x, e->y - y);
        if (d < bd)
        {
            bd = d;
            best = ids[i];
        }
    }
    return best;
}

int E_NearestHostile(fixed x, fixed y, fixed maxr)
{
    return E_Nearest(x, y, maxr, (1 << EK_GLOOMLING) | (1 << EK_GLOOMBRUTE) | (1 << EK_WISP), -1);
}

void E_SetPath(int id, const short *path, int len)
{
    entity_t *e = E_Get(id);
    int i;

    if (e == NULL)
        return;
    if (len > MAX_PATH)
        len = MAX_PATH;
    for (i = 0; i < len; i++)
        e->path[i] = path[i];
    e->path_len = len;
    e->path_pos = 0;
    if (len > 0)
        e->flags |= EF_HASPATH;
    else
        e->flags &= ~EF_HASPATH;
}

/* centre of the current waypoint; advances when close. 0 when finished */
int E_NextWaypoint(int id, fixed *wx, fixed *wy)
{
    entity_t *e = E_Get(id);
    int tx, ty;

    if (e == NULL || !(e->flags & EF_HASPATH))
        return 0;
    while (e->path_pos < e->path_len)
    {
        MAP_FromIndex(e->path[e->path_pos], &tx, &ty);
        *wx = INT2FIX(tx) + FRAC_HALF;
        *wy = INT2FIX(ty) + FRAC_HALF;
        if (F_ApproxDist(*wx - e->x, *wy - e->y) > FRACUNIT / 3)
            return 1;
        e->path_pos++;
    }
    e->flags &= ~EF_HASPATH;
    return 0;
}

void E_ThinkAll(void)
{
    int i, n = lf_num_ents;

    for (i = 0; i < n; i++)
    {
        entity_t *e = &lf_ents[i];

        if (!(e->flags & EF_ACTIVE))
            continue;
        if (e->state == ES_DEAD)
        {
            if (e->kind == EK_PLAYER)
                PL_Think(i);            /* counts down to the respawn */
            else if (--e->timer <= 0)
                E_Remove(i);
            continue;
        }
        if (e->cooldown > 0)
            e->cooldown--;
        switch (e->kind)
        {
        case EK_PLAYER:
            PL_Think(i);
            break;
        case EK_BOLT:
            P_BoltThink(i);
            break;
        case EK_SPORE:
            P_SporeThink(i);
            break;
        default:
            AI_Think(i);
            break;
        }
        if (lf_ents[i].flags & EF_ACTIVE)
        {
            if (lf_ents[i].kind != EK_BOLT && lf_ents[i].kind != EK_SPORE)
                P_Move(&lf_ents[i]);
            lf_ents[i].anim++;
        }
    }
}

/* move entities down to fill holes; returns how many moved. Fixes references. */
int E_Compact(void)
{
    int remap[MAX_ENTS];
    int i, j = 0, moved = 0;

    for (i = 0; i < lf_num_ents; i++)
    {
        if (lf_ents[i].flags & EF_ACTIVE)
        {
            remap[i] = j;
            if (i != j)
            {
                M_Copy(&lf_ents[j], &lf_ents[i], (int)sizeof lf_ents[i]);
                moved++;
            }
            j++;
        }
        else
        {
            remap[i] = -1;
        }
    }
    for (i = j; i < lf_num_ents; i++)
        M_Set(&lf_ents[i], 0, sizeof lf_ents[i]);
    for (i = 0; i < j; i++)
        if (lf_ents[i].target >= 0)
            lf_ents[i].target = lf_ents[i].target < lf_num_ents ? remap[lf_ents[i].target] : -1;
    if (lf_player >= 0)
        lf_player = remap[lf_player];
    lf_num_ents = j;
    E_GridRebuild();
    return moved;
}
