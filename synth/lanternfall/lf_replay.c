/*
 * lf_replay.c - scenarios and the autoplayer that generates their input.
 *
 * Each scenario is a seed plus settings. Its input stream is produced by a
 * closed-loop bot that reads the game state every tick, so the whole run is
 * a deterministic function of the scenario. The bot has its own RNG and never
 * touches the game's. Scripted menu tours at fixed ticks exercise the UI,
 * crafting, options and save/load.
 */
#include "lf.h"

static const scenario_t scenarios[] = {
    /* seed difficulty style script weather_bias max_ticks */
    { 1,  1, 0, 0,  -1,       3000 },
    { 7,  2, 1, 1,  WX_STORM, 3000 },
    { 42, 0, 2, 2,  WX_FOG,   3900 },
    { 99, 3, 0, -1, WX_RAIN,  2400 },
    { 13, 3, 1, 1,  WX_EMBERS, 2400 },   /* last stand: a reckless bot that falls */
};
#define NUM_SCEN ((int)(sizeof scenarios / sizeof scenarios[0]))

enum { GOAL_NONE, GOAL_MINE, GOAL_BUILD, GOAL_REFUEL, GOAL_SHOP, GOAL_STORE, GOAL_EXPLORE, GOAL_FLEE, GOAL_VISIT };

#define QUEUE 64

static int scen;
static uint32 bot_rng;
static int q_bt[QUEUE], q_ticks[QUEUE], q_head, q_tail;
static int goal, goal_x, goal_y, goal_timer;
static short path[MAX_PATH];
static int path_len, path_pos, repath;
static int cursor_x, cursor_y;
static int next_build_kind;
static int bot_tick;            /* the bot's own clock: lf_tick rewinds when a save is loaded */

static uint32 bot_next(void)
{
    bot_rng ^= bot_rng << 13;
    bot_rng ^= bot_rng >> 17;
    bot_rng ^= bot_rng << 5;
    return bot_rng;
}

static int bot_range(int lo, int hi)
{
    return lo + (int)(bot_next() % (uint32)(hi - lo + 1));
}

int RP_NumScenarios(void)
{
    return NUM_SCEN;
}

const scenario_t *RP_Scenario(int n)
{
    if (n < 0 || n >= NUM_SCEN)
        n = 0;
    return &scenarios[n];
}

int RP_Goal(void)
{
    return goal;
}

static void enqueue(int buttons, int ticks)
{
    int next = (q_tail + 1) % QUEUE;

    if (next == q_head)
        return;
    q_bt[q_tail] = buttons;
    q_ticks[q_tail] = ticks;
    q_tail = next;
}

/* a press is the button for one tick followed by one tick of release */
static void tap(int buttons, int times)
{
    while (times-- > 0)
    {
        enqueue(buttons, 1);
        enqueue(0, 1);
    }
}

static int queue_empty(void)
{
    return q_head == q_tail;
}

void RP_Begin(int scenario)
{
    scen = scenario;
    bot_rng = 0x2545f491u ^ (uint32)(scenario * 7919 + 1);
    q_head = q_tail = 0;
    goal = GOAL_NONE;
    path_len = path_pos = 0;
    repath = 0;
    cursor_x = MAP_W / 2;
    cursor_y = MAP_H / 2;
    next_build_kind = BK_LAMP;
    bot_tick = 0;
}

/* menu tours: main menu entries are resume, build, craft, options, save, quit */
static void tour_craft(int recipe)
{
    tap(BT_MENU, 1);
    tap(BT_DOWN, 2);
    tap(BT_OK, 1);
    tap(BT_DOWN, recipe);
    tap(BT_OK, 1);
    tap(BT_CANCEL, 2);
}

static void tour_options(void)
{
    tap(BT_MENU, 1);
    tap(BT_DOWN, 3);
    tap(BT_OK, 1);
    tap(BT_OK, 1);           /* music off */
    tap(BT_DOWN, 1);
    tap(BT_OK, 2);           /* minimap off and on */
    tap(BT_DOWN, 1);
    tap(BT_OK, 1);           /* script debug on */
    tap(BT_DOWN, 1);
    tap(BT_OK, 1);           /* back */
    tap(BT_UP, 1);
    tap(BT_CANCEL, 1);
}

static void tour_save(int load)
{
    tap(BT_MENU, 1);
    tap(BT_DOWN, 4);
    tap(BT_OK, 1);
    tap(BT_DOWN, load ? 2 : 0);
    tap(BT_OK, 1);
}

static void tour_build_menu(int kind)
{
    tap(BT_MENU, 1);
    tap(BT_DOWN, 1);
    tap(BT_OK, 1);
    tap(BT_DOWN, kind - 1);
    tap(BT_OK, 1);
    tap(BT_CANCEL, 2);
}

static void tour_quit_to_title(void)
{
    tap(BT_MENU, 1);
    tap(BT_UP, 1);           /* wraps to "quit to title" */
    tap(BT_OK, 1);
}

static void schedule_tours(void)
{
    int t = bot_tick;

    if (t > 0 && t % 450 == 0)
        tour_craft((t / 450) % CRAFT_Count());
    if (scen == 3)
    {
        if (t == 300)
            tour_options();
        if (t == 700)
            tour_save(0);
        if (t == 1300)
            tour_save(1);
        if (t == 1900)
            tour_quit_to_title();
    }
    if (scen == 1 && t == 1000)
        tour_build_menu(BK_STORAGE);
    if (scen == 4 && t == 100)
        tour_options();
    if (scen == 4 && t == 400)
        tap(BT_NEXT, 3);            /* flip through the inventory */
    if (scen == 4 && t == 420)
        tap(BT_PREV, 2);
    if (scen == 2 && t == 800)
        tour_build_menu(BK_FARM);
}

static int path_to(entity_t *p, int gx, int gy)
{
    path_len = PATH_Find(E_TileX(p), E_TileY(p), gx, gy, 0, path, MAX_PATH);
    path_pos = 0;
    repath = 40;
    return path_len >= 0;
}

/* direction buttons toward the next waypoint */
static int steer(entity_t *p)
{
    int tx, ty, b = 0;
    fixed wx, wy;

    while (path_pos < path_len)
    {
        MAP_FromIndex(path[path_pos], &tx, &ty);
        wx = INT2FIX(tx) + FRAC_HALF;
        wy = INT2FIX(ty) + FRAC_HALF;
        if (F_ApproxDist(wx - p->x, wy - p->y) > FRACUNIT / 3)
        {
            if (wx > p->x + FRACUNIT / 8)
                b |= BT_RIGHT;
            if (wx < p->x - FRACUNIT / 8)
                b |= BT_LEFT;
            if (wy > p->y + FRACUNIT / 8)
                b |= BT_DOWN;
            if (wy < p->y - FRACUNIT / 8)
                b |= BT_UP;
            return b;
        }
        path_pos++;
    }
    return 0;
}

/* a free tile near the colony for the next building, or 0 */
static int pick_build_site(int kind, int *ox, int *oy)
{
    int r, k;

    for (r = 2; r <= 9; r++)
        for (k = 0; k < 16; k++)
        {
            int ang = k * (ANG_COUNT / 16) + r * 37;
            int x = lf_core_tx + FIX2INT(F_Cos(ang) * r);
            int y = lf_core_ty + FIX2INT(F_Sin(ang) * r);

            if (B_CanPlace(kind, x, y))
            {
                *ox = x;
                *oy = y;
                return 1;
            }
        }
    return 0;
}

static int lamp_needing_fuel(entity_t *p)
{
    int i;

    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *b = &lf_buildings[i];

        if (b->active && b->kind == BK_LAMP && b->progress >= 100 && b->fuel < 150
            && LF_ABS(b->tx - E_TileX(p)) + LF_ABS(b->ty - E_TileY(p)) < 20)
            return i;
    }
    return -1;
}

/* last stand agenda: visit the shop, upgrade the turret, use the workshop,
   then walk into the spawn points at night */
static int agenda(entity_t *p)
{
    int b = -1, x, y;

    if (scen != 4)
        return 0;
    if (bot_tick >= 200 && bot_tick < 320)
    {
        b = B_Nearest(E_TileX(p), E_TileY(p), BK_BEACON, 80);
        goal = GOAL_SHOP;
    }
    else if (bot_tick >= 600 && bot_tick < 720)
    {
        b = B_Nearest(E_TileX(p), E_TileY(p), BK_TURRET, 80);
        goal = GOAL_VISIT;
    }
    else if (bot_tick >= 800 && bot_tick < 920)
    {
        b = B_Nearest(E_TileX(p), E_TileY(p), BK_WORKSHOP, 80);
        goal = GOAL_VISIT;
    }
    else if (bot_tick >= 1500 && L_IsNight() && SP_PickSpawnPoint(&x, &y, 0))
    {
        goal = GOAL_EXPLORE;
        goal_x = x;
        goal_y = y;
        return path_to(p, x, y);
    }
    if (b < 0)
    {
        goal = GOAL_NONE;
        return 0;
    }
    goal_x = lf_buildings[b].tx;
    goal_y = lf_buildings[b].ty;
    return path_to(p, goal_x, goal_y + 1) || path_to(p, goal_x + 1, goal_y);
}

static void choose_goal(entity_t *p)
{
    int x, y, b;

    goal = GOAL_NONE;
    if (agenda(p))
    {
        goal_timer = 120;
        return;
    }
    goal = GOAL_NONE;
    if (L_IsNight() && INV_Count(IT_OIL) > 0 && (b = lamp_needing_fuel(p)) >= 0)
    {
        goal = GOAL_REFUEL;
        goal_x = lf_buildings[b].tx;
        goal_y = lf_buildings[b].ty;
    }
    else if (B_ColonyCount(IT_ORE) >= lf_bkind_info[next_build_kind].cost_count[0] + 1)
    {
        int kind = next_build_kind;

        /* skip kinds whose second ingredient we lack */
        if (B_ColonyCount(lf_bkind_info[kind].cost_item[1]) < lf_bkind_info[kind].cost_count[1])
            next_build_kind = kind = (kind == BK_LAMP ? BK_WALL : BK_LAMP);
        if (pick_build_site(kind, &x, &y))
        {
            goal = GOAL_BUILD;
            goal_x = x;
            goal_y = y;
        }
    }
    if (goal == GOAL_NONE && ((EC_Coins() >= 20 && INV_Count(IT_ORE) >= 25 && bot_range(0, 3) == 0)
                              || (scen == 4 && (bot_tick == 200 || bot_tick == 1200)))
        && (b = B_Nearest(E_TileX(p), E_TileY(p), BK_BEACON, 60)) >= 0)
    {
        goal = GOAL_SHOP;
        goal_x = lf_buildings[b].tx;
        goal_y = lf_buildings[b].ty;
    }
    if (goal == GOAL_NONE && (INV_Count(IT_ORE) > 40 || INV_FreeSlots() == 0)
        && (b = B_Nearest(E_TileX(p), E_TileY(p), BK_STORAGE, 60)) >= 0)
    {
        goal = GOAL_STORE;
        goal_x = lf_buildings[b].tx;
        goal_y = lf_buildings[b].ty;
    }
    if (goal == GOAL_NONE)
    {
        int type = bot_range(0, 2) == 0 ? TILE_CRYSTAL : TILE_ORE;

        if (MAP_NearestOfType(E_TileX(p), E_TileY(p), type, 16, &x, &y)
            || MAP_NearestOfType(E_TileX(p), E_TileY(p), TILE_ORE, 24, &x, &y))
        {
            goal = GOAL_MINE;
            goal_x = x;
            goal_y = y;
        }
    }
    if (goal == GOAL_NONE)
    {
        goal = GOAL_EXPLORE;
        goal_x = bot_range(2, MAP_W - 3);
        goal_y = bot_range(2, MAP_H - 3);
    }
    goal_timer = 400;
    /* walk to a walkable tile next to the goal */
    {
        static const int nx[5] = { 0, 1, -1, 0, 0 }, ny[5] = { 0, 0, 0, 1, -1 };
        int k;

        for (k = 0; k < 5; k++)
            if (MAP_Walkable(goal_x + nx[k], goal_y + ny[k], 0)
                && (k > 0 || goal == GOAL_EXPLORE || goal == GOAL_BUILD)
                && path_to(p, goal_x + nx[k], goal_y + ny[k]))
                return;
        /* unreachable: wander somewhere reachable instead (bot RNG, not the game's) */
        for (k = 0; k < 8; k++)
        {
            x = bot_range(2, MAP_W - 3);
            y = bot_range(2, MAP_H - 3);
            if (MAP_Walkable(x, y, 0) && PATH_Reachable(E_TileX(p), E_TileY(p), x, y) && path_to(p, x, y) && path_len > 0)
            {
                goal = GOAL_EXPLORE;
                goal_x = x;
                goal_y = y;
                return;
            }
        }
        goal = GOAL_NONE;
    }
}

static int play(entity_t *p)
{
    int buttons = 0, h, d;
    entity_t *e;

    cursor_x = E_TileX(p) + 1;
    cursor_y = E_TileY(p);

    /* heal (the last-stand bot never does) */
    if (scen != 4 && p->health < 40 && INV_Count(IT_MEDKIT) > 0)
    {
        if (lf_inventory[lf_inv_selected].item != IT_MEDKIT)
            return BT_NEXT * ((lf_tick & 1) == 0);
        cursor_x = E_TileX(p);
        cursor_y = E_TileY(p);
        return (lf_tick & 1) ? BT_USE : 0;
    }

    /* fight or flee */
    h = E_NearestHostile(p->x, p->y, INT2FIX(6));
    if (h >= 0)
    {
        e = &lf_ents[h];
        cursor_x = E_TileX(e);
        cursor_y = E_TileY(e);
        buttons |= BT_FIRE;
        d = FIX2INT(E_DistTo(p, e));
        if (scen != 4 && (d < 2 || p->health < 30))
        {
            if (e->x > p->x)
                buttons |= BT_LEFT;
            else
                buttons |= BT_RIGHT;
            if (e->y > p->y)
                buttons |= BT_UP;
            else
                buttons |= BT_DOWN;
            goal = GOAL_FLEE;
        }
        return buttons;
    }
    if (goal == GOAL_FLEE)
        goal = GOAL_NONE;

    if (goal == GOAL_NONE || --goal_timer <= 0)
        choose_goal(p);
    if (--repath <= 0 && goal != GOAL_NONE && path_pos >= path_len)
        choose_goal(p);

    buttons |= steer(p);
    d = LF_MAX(LF_ABS(goal_x - E_TileX(p)), LF_ABS(goal_y - E_TileY(p)));
    switch (goal)
    {
    case GOAL_MINE:
        if (d <= 1)
        {
            cursor_x = goal_x;
            cursor_y = goal_y;
            buttons |= BT_USE;
            if (!(MAP_Tile(goal_x, goal_y)->flags & TF_MINEABLE))
                goal = GOAL_NONE;
        }
        break;
    case GOAL_BUILD:
        if (d <= 3)
        {
            cursor_x = goal_x;
            cursor_y = goal_y;
            if (B_At(goal_x, goal_y) >= 0)
            {
                /* help construct it, then pick the next kind to build */
                buttons |= (lf_tick & 1) ? BT_USE : 0;
                if (lf_buildings[B_At(goal_x, goal_y)].progress >= 100)
                {
                    static const int order[] = { BK_LAMP, BK_WORKSHOP, BK_PYLON, BK_GENERATOR, BK_LAMP,
                                                 BK_TURRET, BK_FARM, BK_LAMP, BK_WALL, BK_STORAGE };
                    int idx = (ST_Get(STAT_BUILT) + scen) % (int)(sizeof order / sizeof order[0]);

                    next_build_kind = order[idx];
                    /* cycle the player's build kind to match: BUILD held + NEXT taps */
                    tap(0, 1);
                    goal = GOAL_NONE;
                }
            }
            else if (PL_BuildKind() != next_build_kind)
            {
                /* select the kind first: BUILD held + NEXT, aimed off the map so nothing is placed */
                if (lf_tick & 1)
                    buttons |= BT_BUILD | BT_NEXT;
                cursor_x = 0;
                cursor_y = 0;
            }
            else if ((lf_tick & 3) == 0)
            {
                buttons |= BT_BUILD;
            }
            else if (!B_CanPlace(next_build_kind, goal_x, goal_y))
            {
                goal = GOAL_NONE;       /* site taken or no longer affordable */
            }
        }
        break;
    case GOAL_REFUEL:
    case GOAL_SHOP:
    case GOAL_STORE:
    case GOAL_VISIT:
        if (d <= 1)
        {
            cursor_x = goal_x;
            cursor_y = goal_y;
            buttons |= BT_USE;
            if (goal == GOAL_SHOP)
            {
                tap(BT_LEFT, 6);                 /* sell ore */
                tap(BT_DOWN, 6);                 /* to bolts */
                tap(BT_RIGHT, 2);
                tap(BT_UP, 4);                   /* to oil */
                tap(BT_RIGHT, 1);
                tap(BT_CANCEL, 1);
            }
            goal = GOAL_NONE;
        }
        break;
    case GOAL_EXPLORE:
        if (d <= 1)
            goal = GOAL_NONE;
        break;
    default:
        break;
    }
    return buttons;
}

void RP_Input(input_t *in)
{
    entity_t *p;

    in->buttons = 0;
    bot_tick++;
    if (!queue_empty())
    {
        in->buttons = q_bt[q_head];
        if (--q_ticks[q_head] <= 0)
            q_head = (q_head + 1) % QUEUE;
        in->cursor_x = cursor_x;
        in->cursor_y = cursor_y;
        return;
    }
    switch (lf_gamestate)
    {
    case GS_TITLE:
    case GS_BRIEFING:
    case GS_GAMEOVER:
    case GS_VICTORY:
        in->buttons = (lf_tick & 1) ? BT_OK : 0;
        break;
    case GS_SHOP:
    case GS_PAUSED:
        tap(BT_CANCEL, 1);
        break;
    case GS_PLAYING:
        schedule_tours();
        if (!queue_empty())
            break;
        p = E_Get(lf_player);
        if (p != NULL && p->state != ES_DEAD)
            in->buttons = play(p);
        break;
    default:
        break;
    }
    in->cursor_x = cursor_x;
    in->cursor_y = cursor_y;
}
