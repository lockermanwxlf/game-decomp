/*
 * lf_player.c - the lamplighter: movement from input, aiming at the cursor,
 * mining/using, shooting, placing buildings, dying and respawning.
 */
#include "lf.h"

static int respawn_timer;
static int build_kind = BK_LAMP;
static int lives = 3;

void PL_Spawn(int tx, int ty)
{
    lf_player = E_Spawn(EK_PLAYER, INT2FIX(tx) + FRAC_HALF, INT2FIX(ty) + FRAC_HALF);
    respawn_timer = 0;
    MAP_Explore(tx, ty, 8);
}

int PL_BuildKind(void)
{
    return build_kind;
}

int PL_IsAlive(void)
{
    return E_Alive(lf_player);
}

int PL_AimAngle(const entity_t *e)
{
    fixed cx = INT2FIX(lf_input.cursor_x) + FRAC_HALF;
    fixed cy = INT2FIX(lf_input.cursor_y) + FRAC_HALF;

    return F_Atan2(cy - e->y, cx - e->x);
}

int PL_CursorDist(const entity_t *e)
{
    return LF_MAX(LF_ABS(lf_input.cursor_x - E_TileX(e)), LF_ABS(lf_input.cursor_y - E_TileY(e)));
}

void PL_HandleMove(entity_t *e)
{
    int mx = 0, my = 0, ang;
    fixed speed = lf_ekind_info[EK_PLAYER].speed;

    if (lf_input.buttons & BT_UP)
        my--;
    if (lf_input.buttons & BT_DOWN)
        my++;
    if (lf_input.buttons & BT_LEFT)
        mx--;
    if (lf_input.buttons & BT_RIGHT)
        mx++;
    if (mx == 0 && my == 0)
        return;
    ang = F_Atan2(INT2FIX(my), INT2FIX(mx));
    if (INV_Weight() > 120)
        speed = speed * 2 / 3;
    if (W_Kind() == WX_STORM)
        speed = speed * 4 / 5;
    P_Thrust(e, ang, speed / 2);
    if ((e->anim & 7) == 0)
        AU_Play(SND_STEP, e->x, e->y);
}

/* use: mine the cursor tile, talk to a building, or use the selected item */
void PL_HandleUse(entity_t *e)
{
    int cx = lf_input.cursor_x, cy = lf_input.cursor_y;
    int item;

    if (!(lf_input.buttons & BT_USE) || e->cooldown > 0)
        return;
    e->cooldown = 6;
    if (PL_CursorDist(e) <= 1 && (MAP_Tile(cx, cy)->flags & TF_MINEABLE))
    {
        item = MAP_Mine(cx, cy, 2 + INV_Count(IT_GEAR) / 2 + RS_Bonus(BONUS_MINE));
        AU_Play(SND_MINE, e->x, e->y);
        PT_Spawn(INT2FIX(cx) + FRAC_HALF, INT2FIX(cy) + FRAC_HALF, 3, 2);
        if (item != IT_NONE)
        {
            if (!INV_Add(item, 1))
                IT_DropAt(item, 1, e->x, e->y);
            ST_Event(STAT_MINED, 1);
        }
        return;
    }
    if (PL_CursorDist(e) <= 2 && PL_Interact(cx, cy))
        return;
    PL_UseItem(lf_inv_selected);
}

void PL_HandleFire(entity_t *e)
{
    if (!(lf_input.buttons & BT_FIRE) || e->cooldown > 0)
        return;
    if (!INV_Remove(IT_BOLTS, 1))
    {
        /* out of bolts: a weak lantern swing that scares nearby gloom */
        int ids[8], n, i;

        n = E_QueryRadius(e->x, e->y, FRACUNIT * 3 / 2, ids, 8, EF_ACTIVE | EF_HOSTILE);
        for (i = 0; i < n; i++)
            if (!(lf_ents[ids[i]].flags & EF_PROJECTILE))
            {
                E_Damage(ids[i], 3, lf_player);
                AI_SetState(ids[i], ES_FLEE, 20);
            }
        e->cooldown = 20;
        return;
    }
    e->angle = PL_AimAngle(e);
    P_FireBolt(lf_player, e->angle, FRACUNIT / 2, 14 + INV_Count(IT_GEAR) + RS_Bonus(BONUS_BOLT));
    AU_Play(SND_SHOOT, e->x, e->y);
    e->cooldown = 10;
}

void PL_HandleBuild(entity_t *e)
{
    int pressed = (lf_input.buttons & ~lf_prev_input.buttons);
    int cx = lf_input.cursor_x, cy = lf_input.cursor_y;

    if (pressed & BT_NEXT && (lf_input.buttons & BT_BUILD))
    {
        build_kind = build_kind % (NUM_BKINDS - 1) + 1;
        UI_Message(lf_bkind_info[build_kind].name, 40);
    }
    if (!(pressed & BT_BUILD))
        return;
    if (PL_CursorDist(e) > 4)
    {
        UI_Message("too far", 30);
        return;
    }
    if (B_Place(build_kind, cx, cy) >= 0)
    {
        AU_Play(SND_BUILD, e->x, e->y);
        ST_Event(STAT_BUILT, 1);
    }
    else
    {
        AU_Play(SND_UI, e->x, e->y);
    }
}

/* talk to whatever building is on (tx, ty); true if something happened */
int PL_Interact(int tx, int ty)
{
    int b = B_At(tx, ty);
    building_t *bd;

    if (b < 0)
        return 0;
    bd = &lf_buildings[b];
    if (bd->progress < 100)
    {
        B_Progress(b, 5);
        return 1;
    }
    switch (bd->kind)
    {
    case BK_LAMP:
    case BK_TURRET:
        if (bd->kind == BK_LAMP && bd->fuel < 300 && INV_Remove(IT_OIL, 1))
        {
            bd->fuel += 300;
            UI_Message("lamp refuelled", 30);
            return 1;
        }
        if (INV_Count(IT_GEAR) >= bd->level && B_Upgrade(b))
        {
            LOG_Addf("upgraded to level %d", bd->level, 0);
            return 1;
        }
        break;
    case BK_STORAGE:
    {
        int i, moved = 0;

        for (i = IT_ORE; i <= IT_CRYSTAL; i++)
        {
            int n = INV_Count(i);

            if (n > 0 && B_Store(b, i, n))
            {
                INV_Remove(i, n);
                moved += n;
            }
        }
        if (moved)
        {
            UI_Message("stored", 30);
            return 1;
        }
        /* nothing to store: take some ore out instead */
        if (B_Take(b, IT_ORE, 10) && INV_Add(IT_ORE, 10))
        {
            UI_Message("took ore", 30);
            return 1;
        }
        break;
    }
    case BK_WORKSHOP:
        if (CRAFT_Do(CRAFT_Best()))
            return 1;
        break;
    case BK_BEACON:
        G_SetState(GS_SHOP);
        return 1;
    default:
        if (bd->hp < bd->maxhp && INV_Remove(IT_PLANK, 1))
        {
            B_Repair(b, 40);
            return 1;
        }
        break;
    }
    return 0;
}

void PL_UseItem(int slot)
{
    entity_t *e = E_Get(lf_player);
    int item;

    if (e == NULL || slot < 0 || slot >= INV_SLOTS)
        return;
    item = lf_inventory[slot].item;
    switch (item)
    {
    case IT_MEDKIT:
        if (e->health < e->maxhealth && INV_Remove(IT_MEDKIT, 1))
            E_Heal(lf_player, 40 * RS_Bonus(BONUS_HEAL));
        break;
    case IT_FOOD:
        if (INV_Remove(IT_FOOD, 1))
            E_Heal(lf_player, 10);
        break;
    case IT_LAMP_KIT:
        if (B_Place(BK_LAMP, lf_input.cursor_x, lf_input.cursor_y) >= 0)
        {
            INV_Remove(IT_LAMP_KIT, 1);
            {
                int b = B_At(lf_input.cursor_x, lf_input.cursor_y);

                if (b >= 0)
                    lf_buildings[b].progress = 100;
            }
        }
        break;
    case IT_OIL:
    {
        /* throw oil: a short-lived bright patch that scares gloom */
        int ids[16], n, i;

        if (!INV_Remove(IT_OIL, 1))
            break;
        L_AddSource(lf_input.cursor_x, lf_input.cursor_y, 14);
        n = E_QueryRadius(INT2FIX(lf_input.cursor_x), INT2FIX(lf_input.cursor_y), INT2FIX(3), ids, 16,
                          EF_ACTIVE | EF_HOSTILE);
        for (i = 0; i < n; i++)
            AI_SetState(ids[i], ES_FLEE, 45);
        break;
    }
    default:
        break;
    }
}

int PL_Pickup(int pickup)
{
    entity_t *p = E_Get(pickup);

    if (p == NULL)
        return 0;
    if (!INV_Add(p->carry_item, p->carry_count))
        return 0;
    {
        char buf[48];

        S_Format(buf, sizeof buf, "picked up %d %s", p->carry_count, IT_Name(p->carry_item));
        LOG_Add(buf);
    }
    AU_Play(SND_PICKUP, p->x, p->y);
    E_Remove(pickup);
    return 1;
}

void PL_Die(void)
{
    entity_t *e = E_Get(lf_player);

    ST_Event(STAT_DEATHS, 1);
    lives--;
    respawn_timer = 90;
    if (e != NULL)
        e->timer = 1 << 20;     /* the corpse stays until respawn */
    UI_Message(lives > 0 ? "you fell" : "the light goes out", 60);
}

void PL_Respawn(void)
{
    entity_t *e = E_Get(lf_player);

    if (lives <= 0)
    {
        AU_StopAll();
        G_SetState(GS_GAMEOVER);
        return;
    }
    if (e != NULL)
        E_Remove(lf_player);
    PL_Spawn(lf_core_tx, lf_core_ty);
    INV_Remove(IT_ORE, INV_Count(IT_ORE) / 2);
}

void PL_Think(int id)
{
    entity_t *e = &lf_ents[id];

    if (e->state == ES_DEAD)
    {
        if (--respawn_timer <= 0)
            PL_Respawn();
        return;
    }
    if (UI_MenuActive())
        return;
    PL_HandleMove(e);
    PL_HandleUse(e);
    PL_HandleFire(e);
    PL_HandleBuild(e);
    if ((lf_input.buttons & ~lf_prev_input.buttons) & BT_NEXT && !(lf_input.buttons & BT_BUILD))
        INV_SelectNext(1);
    if ((lf_input.buttons & ~lf_prev_input.buttons) & BT_PREV)
        INV_SelectNext(-1);
    if ((e->anim & 15) == 0)
        MAP_Explore(E_TileX(e), E_TileY(e), 7);
    /* standing in deep darkness slowly hurts */
    if (AI_LightAt(e->x, e->y) < 2 && (lf_tick % 60) == 0)
        E_Damage(id, 1, -1);
}
