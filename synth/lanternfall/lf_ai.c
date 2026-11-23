/*
 * lf_ai.c - creature and drone behaviour.
 *
 * Gloom creatures hate light: by day they hide in dark tiles, at night they
 * follow the shared flow field toward the colony and attack what they meet,
 * but back off from tiles brighter than their fear level. Drones are the
 * colony's workers and pick a task each time they go idle.
 */
#include "lf.h"

void AI_SetState(int id, int state, int timer)
{
    entity_t *e = &lf_ents[id];

    e->state = state;
    e->timer = timer;
    if (state != ES_ATTACK && state != ES_SEEK)
        e->flags &= ~EF_HASPATH;
}

int AI_LightAt(fixed x, fixed y)
{
    int l = L_At(FIX2INT(x), FIX2INT(y));
    int amb = L_Ambient();

    return l > amb ? l : amb;
}

/* darkest walkable tile within radius, preferring nearer ones on ties */
int AI_FindDarkTile(int x, int y, int radius, int *ox, int *oy)
{
    int dx, dy, best = 1000, score, found = 0;

    for (dy = -radius; dy <= radius; dy++)
        for (dx = -radius; dx <= radius; dx++)
        {
            int tx = x + dx, ty = y + dy;

            if (!MAP_Walkable(tx, ty, 0))
                continue;
            score = L_At(tx, ty) * 16 + LF_ABS(dx) + LF_ABS(dy);
            if (score < best)
            {
                best = score;
                *ox = tx;
                *oy = ty;
                found = 1;
            }
        }
    return found;
}

int AI_PathTo(int id, int tx, int ty)
{
    entity_t *e = &lf_ents[id];
    short path[MAX_PATH];
    int len;

    len = PATH_Find(E_TileX(e), E_TileY(e), tx, ty, (e->flags & EF_FLYING) != 0, path, MAX_PATH);
    if (len <= 0)
    {
        e->flags &= ~EF_HASPATH;
        return len == 0;
    }
    len = PATH_Smooth(path, len, (e->flags & EF_FLYING) != 0);
    E_SetPath(id, path, len);
    e->goal_x = tx;
    e->goal_y = ty;
    return 1;
}

/* steer toward the next waypoint; returns 0 when the path is used up */
int AI_FollowPath(int id)
{
    entity_t *e = &lf_ents[id];
    fixed wx, wy;
    int ang;

    if (!E_NextWaypoint(id, &wx, &wy))
        return 0;
    ang = F_Atan2(wy - e->y, wx - e->x);
    e->angle = F_TurnTowards(e->angle, ang, 64);
    if (e->kind == EK_DRONE)
        P_Thrust(e, e->angle, lf_ekind_info[e->kind].speed * RS_Bonus(BONUS_DRONE) / 9);
    else
        P_Thrust(e, e->angle, lf_ekind_info[e->kind].speed / 3);
    return 1;
}

void AI_Wander(int id)
{
    entity_t *e = &lf_ents[id];

    if (e->timer <= 0)
    {
        e->angle = R_Angle();
        e->timer = R_Range(15, 45);
    }
    e->timer--;
    if (MAP_Solid(FIX2INT(e->x + F_Cos(e->angle)), FIX2INT(e->y + F_Sin(e->angle))))
        e->angle = (e->angle + ANG_HALF + R_Range(-100, 100)) & ANG_MASK;
    P_Thrust(e, e->angle, lf_ekind_info[e->kind].speed / 5);
}

/* nearest thing a gloom creature wants to bite: player, drone, caravan */
int AI_FindTarget(int id)
{
    entity_t *e = &lf_ents[id];
    int sight = lf_ekind_info[e->kind].sight * W_Visibility() / 100;

    if (sight < 2)
        sight = 2;
    return E_Nearest(e->x, e->y, INT2FIX(sight),
                     (1 << EK_PLAYER) | (1 << EK_DRONE) | (1 << EK_CARAVAN), id);
}

void AI_Alert(fixed x, fixed y, fixed radius, int target)
{
    int ids[32], n, i;

    n = E_QueryRadius(x, y, radius, ids, 32, EF_ACTIVE | EF_HOSTILE);
    for (i = 0; i < n; i++)
    {
        entity_t *e = &lf_ents[ids[i]];

        if ((e->flags & EF_PROJECTILE) || e->state == ES_DEAD || e->state == ES_FLEE)
            continue;
        e->target = target;
        AI_SetState(ids[i], ES_ATTACK, 60);
    }
}

static void gloom_melee(int id, int target)
{
    entity_t *e = &lf_ents[id];
    entity_t *t = E_Get(target);

    if (t == NULL || e->cooldown > 0)
        return;
    if (E_DistTo(e, t) > e->radius + t->radius + FRACUNIT / 6)
        return;
    E_Damage(target, lf_ekind_info[e->kind].damage + lf_difficulty, id);
    P_Push(t, F_Atan2(t->y - e->y, t->x - e->x), FRACUNIT / 8);
    e->cooldown = e->kind == EK_GLOOMBRUTE ? 40 : 20;
}

static void gloom_bite_building(int id)
{
    entity_t *e = &lf_ents[id];
    int b, k;
    static const int ox[5] = { 0, 1, -1, 0, 0 }, oy[5] = { 0, 0, 0, 1, -1 };

    if (e->cooldown > 0)
        return;
    for (k = 0; k < 5; k++)
    {
        b = B_At(E_TileX(e) + ox[k], E_TileY(e) + oy[k]);
        if (b >= 0)
        {
            B_Damage(b, lf_ekind_info[e->kind].damage / 2 + 1);
            e->cooldown = 25;
            return;
        }
    }
}

/*
 * Gloomling: the basic night creature. State machine:
 *   IDLE/WANDER  -> SEEK when night falls, -> FLEE when lit
 *   SEEK         -> follow flow field to the colony, -> ATTACK on sight
 *   ATTACK       -> chase + bite, give up after timer, -> FLEE when lit
 *   FLEE         -> run to the darkest nearby tile, then WANDER
 */
void AI_GloomThink(int id)
{
    entity_t *e = &lf_ents[id];
    const ekind_info_t *info = &lf_ekind_info[e->kind];
    int light = AI_LightAt(e->x, e->y);
    int tx = E_TileX(e), ty = E_TileY(e);
    int dx, dy, t;

    /* daylight burns */
    if (!L_IsNight() && L_Ambient() > info->light_fear && (lf_tick & 15) == (id & 15))
    {
        E_Damage(id, 2, -1);
        if (!E_Alive(id))
            return;
    }

    if (light >= info->light_fear && e->state != ES_FLEE)
    {
        int fx, fy;

        if (AI_FindDarkTile(tx, ty, 5, &fx, &fy))
        {
            AI_SetState(id, ES_FLEE, 40);
            AI_PathTo(id, fx, fy);
        }
    }

    switch (e->state)
    {
    case ES_IDLE:
        AI_SetState(id, ES_WANDER, 0);
        break;

    case ES_WANDER:
        AI_Wander(id);
        if (L_IsNight())
        {
            AI_SetState(id, ES_SEEK, 90);
            break;
        }
        t = AI_FindTarget(id);
        if (t >= 0 && R_Chance(5))
        {
            e->target = t;
            AI_SetState(id, ES_ATTACK, 80);
        }
        break;

    case ES_SEEK:
        t = AI_FindTarget(id);
        if (t >= 0)
        {
            e->target = t;
            AI_SetState(id, ES_ATTACK, 120);
            AI_Alert(e->x, e->y, INT2FIX(4), t);
            break;
        }
        if (PATH_FlowDir(tx, ty, &dx, &dy))
        {
            int ang = F_Atan2(INT2FIX(dy), INT2FIX(dx));

            e->angle = F_TurnTowards(e->angle, ang, 48);
            P_Thrust(e, e->angle, info->speed / 3);
        }
        else
        {
            AI_Wander(id);
        }
        if (PATH_FlowDist(tx, ty) < 40)
            gloom_bite_building(id);
        if (!L_IsNight() && --e->timer <= 0)
            AI_SetState(id, ES_WANDER, 0);
        break;

    case ES_ATTACK:
    {
        entity_t *target = E_Get(e->target);

        if (target == NULL || !E_Alive(e->target) || --e->timer <= 0)
        {
            e->target = -1;
            AI_SetState(id, L_IsNight() ? ES_SEEK : ES_WANDER, 60);
            break;
        }
        if (!(e->flags & EF_HASPATH) || (e->anim & 31) == 0)
        {
            if (MAP_LineOfSight(tx, ty, E_TileX(target), E_TileY(target)))
                e->flags &= ~EF_HASPATH;
            else
                AI_PathTo(id, E_TileX(target), E_TileY(target));
        }
        if (!AI_FollowPath(id))
        {
            E_FaceTowards(e, target->x, target->y, 64);
            P_Thrust(e, e->angle, info->speed / 3);
        }
        gloom_melee(id, e->target);
        gloom_bite_building(id);
        break;
    }

    case ES_FLEE:
        if (!AI_FollowPath(id) || --e->timer <= 0)
            AI_SetState(id, ES_WANDER, 20);
        break;

    case ES_STUNNED:
        if (--e->timer <= 0)
            AI_SetState(id, ES_WANDER, 0);
        break;

    default:
        AI_SetState(id, ES_WANDER, 0);
        break;
    }
    P_SeparateCrowd(id);
}

/* brutes behave like gloomlings but go for buildings first and stun on hit */
void AI_BruteThink(int id)
{
    entity_t *e = &lf_ents[id];
    int b;

    if (e->state == ES_SEEK && (e->anim & 63) == 0)
    {
        b = B_Nearest(E_TileX(e), E_TileY(e), BK_LAMP, 10);
        if (b >= 0)
            AI_PathTo(id, lf_buildings[b].tx, lf_buildings[b].ty + 1);
    }
    if (e->state == ES_SEEK && (e->flags & EF_HASPATH))
    {
        AI_FollowPath(id);
        gloom_bite_building(id);
        if (!L_IsNight() && --e->timer <= 0)
            AI_SetState(id, ES_WANDER, 0);
        return;
    }
    AI_GloomThink(id);
    if (e->state == ES_ATTACK && e->cooldown == 39)
    {
        entity_t *t = E_Get(e->target);

        if (t != NULL && t->kind != EK_PLAYER && t->kind != EK_CARAVAN)
        {
            t->state = ES_STUNNED;
            t->timer = 30;
        }
    }
}

/* wisps fly over walls, spit spores from range and drain lamp fuel */
void AI_WispThink(int id)
{
    entity_t *e = &lf_ents[id];
    entity_t *t;
    int b;

    if (e->state == ES_IDLE || e->state == ES_WANDER)
    {
        AI_Wander(id);
        if (L_IsNight() || R_Chance(2))
        {
            e->target = AI_FindTarget(id);
            if (e->target >= 0)
                AI_SetState(id, ES_ATTACK, 150);
        }
    }
    else if (e->state == ES_ATTACK)
    {
        t = E_Get(e->target);
        if (t == NULL || !E_Alive(e->target) || --e->timer <= 0)
        {
            AI_SetState(id, ES_WANDER, 0);
            return;
        }
        /* hover at a distance of about three tiles */
        E_FaceTowards(e, t->x, t->y, 96);
        if (E_DistTo(e, t) > INT2FIX(3))
            P_Thrust(e, e->angle, lf_ekind_info[EK_WISP].speed / 3);
        else
            P_Thrust(e, (e->angle + ANG_QUARTER) & ANG_MASK, lf_ekind_info[EK_WISP].speed / 4);
        if (e->cooldown == 0 && MAP_LineOfSight(E_TileX(e), E_TileY(e), E_TileX(t), E_TileY(t)))
        {
            P_FireBolt(id, e->angle, FRACUNIT / 5, lf_ekind_info[EK_WISP].damage + lf_difficulty);
            e->cooldown = 45 - lf_difficulty * 5;
        }
    }
    else if (e->state == ES_FLEE)
    {
        P_Thrust(e, (e->angle + ANG_HALF) & ANG_MASK, lf_ekind_info[EK_WISP].speed / 3);
        if (--e->timer <= 0)
            AI_SetState(id, ES_WANDER, 0);
    }
    else
    {
        AI_SetState(id, ES_WANDER, 0);
    }

    b = B_At(E_TileX(e), E_TileY(e));
    if (b >= 0 && lf_buildings[b].kind == BK_LAMP && lf_buildings[b].fuel > 0 && (lf_tick & 7) == 0)
        lf_buildings[b].fuel--;
    if (AI_LightAt(e->x, e->y) >= lf_ekind_info[EK_WISP].light_fear + 4 && e->state != ES_FLEE)
        AI_SetState(id, ES_FLEE, 30);
}

/*
 * Drone task selection, in priority order: deliver cargo, build an
 * unfinished building, refuel a low lamp, repair, mine ore. Returns the task
 * state chosen (ES_IDLE if nothing to do).
 */
int AI_DroneTask(int id)
{
    entity_t *e = &lf_ents[id];
    int tx = E_TileX(e), ty = E_TileY(e);
    int b, ox, oy, i;

    if ((e->flags & EF_CARRYING) && e->carry_count > 0)
    {
        b = B_Nearest(tx, ty, BK_STORAGE, 60);
        if (b >= 0 && AI_PathTo(id, lf_buildings[b].tx, lf_buildings[b].ty + 1))
        {
            e->param[0] = b;
            return ES_RETURN;
        }
    }
    /* the job board first */
    {
        int job = JOB_Claim(id), jx, jy;

        if (job >= 0)
        {
            JOB_Pos(job, &jx, &jy);
            e->param[0] = JOB_Target(job);
            switch (JOB_Kind(job))
            {
            case JOB_BUILD:
                if (AI_PathTo(id, jx + 1, jy) || AI_PathTo(id, jx, jy + 1))
                    return ES_BUILD;
                break;
            case JOB_REPAIR:
            case JOB_REFUEL:
                e->param[1] = JOB_Kind(job) == JOB_REFUEL;
                if (AI_PathTo(id, jx, jy + 1) || AI_PathTo(id, jx - 1, jy))
                    return ES_REPAIR;
                break;
            case JOB_MINE:
                e->param[2] = jx;
                e->param[3] = jy;
                if (AI_PathTo(id, jx + 1, jy) || AI_PathTo(id, jx - 1, jy)
                    || AI_PathTo(id, jx, jy + 1) || AI_PathTo(id, jx, jy - 1))
                    return ES_GATHER;
                break;
            default:
                break;
            }
            JOB_Release(id);
        }
    }
    b = B_Unfinished(tx, ty, 30);
    if (b >= 0 && AI_PathTo(id, lf_buildings[b].tx + 1, lf_buildings[b].ty))
    {
        e->param[0] = b;
        return ES_BUILD;
    }
    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *bd = &lf_buildings[i];

        if (!bd->active || bd->progress < 100)
            continue;
        if (bd->kind == BK_LAMP && bd->fuel < 200 && INV_Count(IT_OIL) > 0)
        {
            if (AI_PathTo(id, bd->tx, bd->ty + 1))
            {
                e->param[0] = i;
                e->param[1] = 1;   /* refuel */
                return ES_REPAIR;
            }
        }
        if (bd->hp < bd->maxhp * 2 / 3 && AI_PathTo(id, bd->tx, bd->ty + 1))
        {
            e->param[0] = i;
            e->param[1] = 0;       /* repair */
            return ES_REPAIR;
        }
    }
    if (MAP_NearestOfType(tx, ty, TILE_ORE, 14, &ox, &oy)
        || MAP_NearestOfType(tx, ty, TILE_CRYSTAL, 14, &ox, &oy))
    {
        int k;
        static const int nx[4] = { 1, -1, 0, 0 }, ny[4] = { 0, 0, 1, -1 };

        for (k = 0; k < 4; k++)
            if (MAP_Walkable(ox + nx[k], oy + ny[k], 0) && AI_PathTo(id, ox + nx[k], oy + ny[k]))
            {
                e->param[2] = ox;
                e->param[3] = oy;
                return ES_GATHER;
            }
    }
    return ES_IDLE;
}

void AI_DroneThink(int id)
{
    entity_t *e = &lf_ents[id];
    building_t *b;
    int item;

    /* drones flee to the nearest lamp when a hostile is close */
    if (e->state != ES_FLEE && (e->anim & 7) == 0)
    {
        int h = E_NearestHostile(e->x, e->y, INT2FIX(3));

        if (h >= 0)
        {
            int lamp = B_Nearest(E_TileX(e), E_TileY(e), BK_LAMP, 20);

            AI_SetState(id, ES_FLEE, 60);
            if (lamp >= 0)
                AI_PathTo(id, lf_buildings[lamp].tx, lf_buildings[lamp].ty + 1);
        }
    }

    switch (e->state)
    {
    case ES_IDLE:
        if (--e->timer <= 0)
        {
            int s = AI_DroneTask(id);

            AI_SetState(id, s, 200);
            if (s == ES_IDLE)
                e->timer = 30;
            else
                e->flags |= EF_HASPATH;
        }
        break;

    case ES_GATHER:
        if (AI_FollowPath(id))
            break;
        item = MAP_Mine(e->param[2], e->param[3], 1);
        AU_Play(SND_MINE, e->x, e->y);
        if (item != IT_NONE)
        {
            e->carry_item = item;
            e->carry_count++;
            e->flags |= EF_CARRYING;
            ST_Event(STAT_MINED, 1);
        }
        if (e->carry_count >= 3 || MAP_Type(e->param[2], e->param[3]) == TILE_FLOOR || --e->timer <= 0)
        {
            if (MAP_Type(e->param[2], e->param[3]) == TILE_FLOOR)
                JOB_Complete(id);
            else
                JOB_Release(id);
            AI_SetState(id, ES_IDLE, 1);
        }
        break;

    case ES_RETURN:
        if (AI_FollowPath(id))
            break;
        if (B_Store(e->param[0], e->carry_item, e->carry_count) || INV_Add(e->carry_item, e->carry_count))
        {
            e->carry_count = 0;
            e->carry_item = IT_NONE;
            e->flags &= ~EF_CARRYING;
        }
        AI_SetState(id, ES_IDLE, 5);
        break;

    case ES_BUILD:
        if (AI_FollowPath(id))
            break;
        if (B_Progress(e->param[0], 2) >= 100 || --e->timer <= 0)
        {
            JOB_Complete(id);
            AI_SetState(id, ES_IDLE, 5);
        }
        if ((lf_tick & 7) == 0)
            AU_Play(SND_BUILD, e->x, e->y);
        break;

    case ES_REPAIR:
        if (AI_FollowPath(id))
            break;
        b = &lf_buildings[e->param[0]];
        if (e->param[1] == 1)
        {
            if (B_ColonyTake(IT_OIL, 1))
                b->fuel += 300;
            JOB_Complete(id);
            AI_SetState(id, ES_IDLE, 5);
        }
        else if (B_Repair(e->param[0], 2) >= b->maxhp || --e->timer <= 0)
        {
            JOB_Complete(id);
            AI_SetState(id, ES_IDLE, 5);
        }
        break;

    case ES_FLEE:
        if (!AI_FollowPath(id) && --e->timer <= 0)
            AI_SetState(id, ES_IDLE, 10);
        break;

    case ES_STUNNED:
        if (--e->timer <= 0)
            AI_SetState(id, ES_IDLE, 1);
        break;

    default:
        AI_SetState(id, ES_IDLE, 1);
        break;
    }
}

/* caravans enter from an edge, walk to the colony, trade, and leave */
void AI_CaravanThink(int id)
{
    entity_t *e = &lf_ents[id];

    switch (e->state)
    {
    case ES_IDLE:
        if (AI_PathTo(id, lf_core_tx, lf_core_ty + 2))
            AI_SetState(id, ES_TRAVEL, 900);
        else
            AI_SetState(id, ES_FLEE, 60);
        e->flags |= EF_HASPATH;
        break;
    case ES_TRAVEL:
        if (!AI_FollowPath(id))
        {
            if (LF_ABS(E_TileX(e) - lf_core_tx) + LF_ABS(E_TileY(e) - lf_core_ty) <= 4)
            {
                EC_CaravanArrive(id);
                AI_SetState(id, ES_WANDER, 150);
            }
            else if (!AI_PathTo(id, lf_core_tx, lf_core_ty + 2) || --e->timer <= 0)
            {
                AI_SetState(id, ES_FLEE, 120);
            }
        }
        break;
    case ES_WANDER:
        if (--e->timer <= 0)
        {
            AI_SetState(id, ES_FLEE, 300);
            AI_PathTo(id, e->goal_x < MAP_W / 2 ? 2 : MAP_W - 3, E_TileY(e));
        }
        break;
    case ES_FLEE:
        AI_FollowPath(id);
        if (--e->timer <= 0 || E_TileX(e) <= 2 || E_TileX(e) >= MAP_W - 3)
            E_Remove(id);
        break;
    default:
        AI_SetState(id, ES_IDLE, 0);
        break;
    }
}

/* moths flutter toward the brightest lit tile nearby */
void AI_MothThink(int id)
{
    entity_t *e = &lf_ents[id];
    int dx, dy, best = -1, bx = 0, by = 0, tx = E_TileX(e), ty = E_TileY(e);

    if ((e->anim & 15) == 0)
    {
        for (dy = -4; dy <= 4; dy += 2)
            for (dx = -4; dx <= 4; dx += 2)
            {
                int l = L_At(tx + dx, ty + dy);

                if (l > best)
                {
                    best = l;
                    bx = tx + dx;
                    by = ty + dy;
                }
            }
        e->goal_x = bx;
        e->goal_y = by;
    }
    if (e->goal_x >= 0)
        E_FaceTowards(e, INT2FIX(e->goal_x) + FRAC_HALF, INT2FIX(e->goal_y) + FRAC_HALF, 40);
    e->angle = (e->angle + R_Range(-40, 40)) & ANG_MASK;
    P_Thrust(e, e->angle, lf_ekind_info[EK_MOTH].speed / 4);
    if (++e->timer > 2400)
        E_Remove(id);
}

/* pickups drift toward a nearby living player and expire eventually */
void AI_PickupThink(int id)
{
    entity_t *e = &lf_ents[id];
    entity_t *p = E_Get(lf_player);

    if (++e->timer > 1800)
    {
        E_Remove(id);
        return;
    }
    if (p == NULL || !PL_IsAlive())
        return;
    if (E_DistTo(e, p) < FRACUNIT * 2)
    {
        E_FaceTowards(e, p->x, p->y, ANG_HALF);
        e->x += F_Mul(F_Cos(e->angle), FRACUNIT / 10);
        e->y += F_Mul(F_Sin(e->angle), FRACUNIT / 10);
    }
    if (E_DistTo(e, p) < p->radius + e->radius)
        PL_Pickup(id);
}

void AI_Think(int id)
{
    switch (lf_ents[id].kind)
    {
    case EK_DRONE:
        AI_DroneThink(id);
        break;
    case EK_GLOOMLING:
        AI_GloomThink(id);
        break;
    case EK_GLOOMBRUTE:
        AI_BruteThink(id);
        break;
    case EK_WISP:
        AI_WispThink(id);
        break;
    case EK_CARAVAN:
        AI_CaravanThink(id);
        break;
    case EK_MOTH:
        AI_MothThink(id);
        break;
    case EK_PICKUP:
        AI_PickupThink(id);
        break;
    default:
        break;
    }
}
