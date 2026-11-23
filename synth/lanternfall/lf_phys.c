/*
 * lf_phys.c - movement with tile and entity collision, knockback,
 * projectiles and explosions. Movement is resolved one axis at a time so
 * entities slide along walls.
 */
#include "lf.h"

/* true if a circle of radius r at (x, y) overlaps a blocked tile */
int P_TileCollide(fixed x, fixed y, fixed r, int flying)
{
    int tx0 = FIX2INT(x - r), tx1 = FIX2INT(x + r);
    int ty0 = FIX2INT(y - r), ty1 = FIX2INT(y + r);
    int tx, ty;

    for (ty = ty0; ty <= ty1; ty++)
        for (tx = tx0; tx <= tx1; tx++)
        {
            fixed cx, cy, dx, dy;

            if (MAP_Walkable(tx, ty, flying))
                continue;
            /* closest point of the tile square to the circle centre */
            cx = F_Clamp(x, INT2FIX(tx), INT2FIX(tx + 1) - 1);
            cy = F_Clamp(y, INT2FIX(ty), INT2FIX(ty + 1) - 1);
            dx = x - cx;
            dy = y - cy;
            if (F_Mul(dx, dx) + F_Mul(dy, dy) < F_Mul(r, r))
                return 1;
        }
    return 0;
}

/* index of a solid entity overlapping `id` placed at (x, y), or -1 */
int P_EntityCollide(int id, fixed x, fixed y)
{
    int ids[16], n, i;
    entity_t *self = &lf_ents[id];

    if (!(self->flags & EF_SOLID))
        return -1;
    n = E_QueryRadius(x, y, self->radius + FRACUNIT / 2, ids, 16, EF_ACTIVE | EF_SOLID);
    for (i = 0; i < n; i++)
    {
        entity_t *o = &lf_ents[ids[i]];

        if (ids[i] == id)
            continue;
        if (F_Dist(o->x - x, o->y - y) < self->radius + o->radius
            && F_Dist(o->x - self->x, o->y - self->y) >= F_Dist(o->x - x, o->y - y))
            return ids[i];
    }
    return -1;
}

int P_TryMove(entity_t *e, fixed nx, fixed ny)
{
    int flying = (e->flags & EF_FLYING) != 0;
    int id = (int)(e - lf_ents);

    if (P_TileCollide(nx, ny, e->radius, flying))
        return 0;
    if (P_EntityCollide(id, nx, ny) >= 0)
        return 0;
    e->x = nx;
    e->y = ny;
    return 1;
}

void P_Friction(entity_t *e)
{
    int tx = E_TileX(e), ty = E_TileY(e);
    fixed f = FRACUNIT * 13 / 16;

    if (e->flags & EF_FLYING)
        f = FRACUNIT * 15 / 16;
    else if (MAP_Type(tx, ty) == TILE_MUD)
        f = FRACUNIT / 2;
    else if (MAP_Type(tx, ty) == TILE_BRIDGE)
        f = FRACUNIT * 14 / 16;
    e->vx = F_Mul(e->vx, f);
    e->vy = F_Mul(e->vy, f);
    if (LF_ABS(e->vx) < 64)
        e->vx = 0;
    if (LF_ABS(e->vy) < 64)
        e->vy = 0;
}

void P_ClampSpeed(entity_t *e, fixed maxspeed)
{
    fixed s = F_Dist(e->vx, e->vy);

    if (s > maxspeed && s > 0)
    {
        e->vx = F_Mul(e->vx, F_Div(maxspeed, s));
        e->vy = F_Mul(e->vy, F_Div(maxspeed, s));
    }
}

void P_Move(entity_t *e)
{
    fixed wind;

    if (e->vx == 0 && e->vy == 0)
        return;
    if (e->flags & EF_FLYING)
    {
        /* flyers drift with the wind */
        wind = W_WindForce() / 8;
        e->vx += F_Mul(F_Cos(W_WindAngle()), wind);
        e->vy += F_Mul(F_Sin(W_WindAngle()), wind);
    }
    P_ClampSpeed(e, FRACUNIT / 2);
    if (!P_TryMove(e, e->x + e->vx, e->y))
        e->vx = -e->vx / 4;
    if (!P_TryMove(e, e->x, e->y + e->vy))
        e->vy = -e->vy / 4;
    P_Friction(e);
    if (e->kind == EK_PLAYER && (e->anim & 7) == 0)
        ST_Event(STAT_STEPS, 1);
}

void P_Thrust(entity_t *e, int ang, fixed speed)
{
    e->vx += F_Mul(F_Cos(ang), speed);
    e->vy += F_Mul(F_Sin(ang), speed);
}

void P_Push(entity_t *e, int ang, fixed force)
{
    if (e->kind == EK_CARAVAN || e->kind == EK_GLOOMBRUTE)
        force /= 3;
    P_Thrust(e, ang, force);
}

/* keep crowds of creatures from stacking on one tile */
void P_SeparateCrowd(int id)
{
    int ids[12], n, i;
    entity_t *e = &lf_ents[id];

    n = E_QueryRadius(e->x, e->y, e->radius * 2, ids, 12, EF_ACTIVE | EF_HOSTILE);
    for (i = 0; i < n; i++)
    {
        entity_t *o = &lf_ents[ids[i]];
        fixed d;

        if (ids[i] == id || (o->flags & EF_PROJECTILE))
            continue;
        d = F_ApproxDist(o->x - e->x, o->y - e->y);
        if (d < e->radius + o->radius)
            P_Thrust(e, F_Atan2(e->y - o->y, e->x - o->x), FRACUNIT / 64);
    }
}

int P_FireBolt(int owner, int ang, fixed speed, int damage)
{
    entity_t *o = E_Get(owner);
    int id;
    entity_t *b;

    if (o == NULL)
        return -1;
    id = E_Spawn(o->team ? EK_SPORE : EK_BOLT,
                 o->x + F_Mul(F_Cos(ang), o->radius + FRACUNIT / 8),
                 o->y + F_Mul(F_Sin(ang), o->radius + FRACUNIT / 8));
    if (id < 0)
        return -1;
    b = &lf_ents[id];
    b->angle = ang;
    b->vx = F_Mul(F_Cos(ang), speed);
    b->vy = F_Mul(F_Sin(ang), speed);
    b->target = owner;          /* for projectiles, target = who fired it */
    b->param[0] = damage;
    b->timer = 45;
    b->team = o->team;
    if (o->kind == EK_PLAYER)
        ST_Event(STAT_SHOTS, 1);
    return id;
}

static void projectile_step(int id, int splash)
{
    entity_t *b = &lf_ents[id];
    int hits[8], n, i;
    fixed wind = W_WindForce() / 16;

    b->vx += F_Mul(F_Cos(W_WindAngle()), wind);
    b->vy += F_Mul(F_Sin(W_WindAngle()), wind);
    b->x += b->vx;
    b->y += b->vy;
    if (--b->timer <= 0 || MAP_Solid(E_TileX(b), E_TileY(b)))
    {
        if (splash)
            P_Explode(b->x, b->y, FRACUNIT, b->param[0] / 2, b->target);
        PT_Spawn(b->x, b->y, 2, 4);
        E_Remove(id);
        return;
    }
    n = E_QueryRadius(b->x, b->y, b->radius, hits, 8, EF_ACTIVE | EF_SHOOTABLE);
    for (i = 0; i < n; i++)
    {
        entity_t *t = &lf_ents[hits[i]];

        if (hits[i] == b->target || t->team == b->team)
            continue;
        E_Damage(hits[i], b->param[0], b->target);
        P_Push(t, b->angle, FRACUNIT / 10);
        if (b->team == 0)
            ST_Event(STAT_HITS, 1);
        if (splash)
            P_Explode(b->x, b->y, FRACUNIT, b->param[0] / 2, b->target);
        E_Remove(id);
        return;
    }
}

void P_BoltThink(int id)
{
    projectile_step(id, 0);
}

void P_SporeThink(int id)
{
    entity_t *s = &lf_ents[id];

    /* spores wobble and burn out in light */
    s->angle = (s->angle + ((s->timer & 4) ? 6 : -6)) & ANG_MASK;
    if (AI_LightAt(s->x, s->y) > 10)
        s->timer -= 2;
    projectile_step(id, 1);
}

void P_Explode(fixed x, fixed y, fixed radius, int damage, int source)
{
    int ids[24], n, i;

    n = E_QueryRadius(x, y, radius, ids, 24, EF_ACTIVE | EF_SHOOTABLE);
    for (i = 0; i < n; i++)
    {
        entity_t *e = &lf_ents[ids[i]];
        fixed d = F_Dist(e->x - x, e->y - y);
        int dmg = damage - FIX2INT(F_Mul(INT2FIX(damage), F_Div(d, radius + 1)));

        if (dmg > 0)
        {
            E_Damage(ids[i], dmg, source);
            P_Push(e, F_Atan2(e->y - y, e->x - x), FRACUNIT / 6);
        }
    }
    {
        int b = B_At(FIX2INT(x), FIX2INT(y));

        if (b >= 0)
            B_Damage(b, damage / 2);
    }
    MAP_Scorch(FIX2INT(x), FIX2INT(y), 1);
    PT_Burst(x, y, 64, 8, FRACUNIT / 6);
}
