/*
 * lf_game.c - global state, level setup and the per-tick update order.
 */
#include "lf.h"

int lf_gamestate;
int lf_tick;
int lf_daytime;
int lf_day;
int lf_score;
int lf_difficulty;
scenario_t lf_scenario;
int lf_core_tx, lf_core_ty;
input_t lf_input, lf_prev_input;

static const char *const state_names[] = {
    "title", "playing", "paused", "shop", "game over", "victory", "briefing"
};

const char *G_StateName(void)
{
    return state_names[lf_gamestate];
}

void G_SetState(int state)
{
    if (state == lf_gamestate)
        return;
    lf_gamestate = state;
    AU_Play(SND_UI, 0, 0);
}

int G_Running(void)
{
    return lf_gamestate == GS_PLAYING;
}

/* room maps start as a small fort: power, a turret and a workshop */
static void found_fort(void)
{
    static const int ox[4] = { 3, 3, 2, -1 }, oy[4] = { -2, 1, 2, -3 };   /* all within pylon range */
    static const int kinds[4] = { BK_GENERATOR, BK_PYLON, BK_TURRET, BK_WORKSHOP };
    int k, b, x, y;

    for (k = 0; k < 4; k++)
    {
        x = lf_core_tx + ox[k];
        y = lf_core_ty + oy[k];
        if (B_At(x, y) >= 0)
            continue;
        if (!MAP_Walkable(x, y, 0))
            MAP_SetType(x, y, TILE_FLOOR);
        INV_Add(lf_bkind_info[kinds[k]].cost_item[0], lf_bkind_info[kinds[k]].cost_count[0]);
        INV_Add(lf_bkind_info[kinds[k]].cost_item[1], lf_bkind_info[kinds[k]].cost_count[1]);
        b = B_Place(kinds[k], x, y);
        if (b >= 0)
            B_Progress(b, 100000);
    }
}

/* the starting colony: beacon, storage, two lamps, two drones */
static void found_colony(void)
{
    static const int ox[4] = { 0, 2, -2, 0 }, oy[4] = { -2, 0, 0, 2 };
    static const int kinds[4] = { BK_BEACON, BK_STORAGE, BK_LAMP, BK_LAMP };
    int k, b, x, y;

    for (k = 0; k < 4; k++)
    {
        x = lf_core_tx + ox[k];
        y = lf_core_ty + oy[k];
        if (!MAP_Walkable(x, y, 0))
            MAP_SetType(x, y, TILE_FLOOR);
        /* the starting colony is free */
        INV_Add(lf_bkind_info[kinds[k]].cost_item[0], lf_bkind_info[kinds[k]].cost_count[0]);
        INV_Add(lf_bkind_info[kinds[k]].cost_item[1], lf_bkind_info[kinds[k]].cost_count[1]);
        b = B_Place(kinds[k], x, y);
        if (b >= 0)
            B_Progress(b, 100000);
    }
    for (k = 0; k < 2; k++)
        E_Spawn(EK_DRONE, INT2FIX(lf_core_tx + k * 2 - 1) + FRAC_HALF, INT2FIX(lf_core_ty + 1) + FRAC_HALF);
    if (lf_scenario.map_style == 1)
        found_fort();
}

void G_Init(const scenario_t *sc)
{
    lf_scenario = *sc;
    lf_difficulty = sc->difficulty;
    lf_tick = 0;
    lf_daytime = 0;
    lf_day = 0;
    lf_score = 0;
    lf_input.buttons = 0;
    lf_prev_input.buttons = 0;

    R_Seed((uint32)sc->seed);
    F_Init();
    M_Init();
    E_Init();
    B_Init();
    INV_Clear();
    ST_Init();
    UI_Init();
    PT_Init();
    AU_Init();
    RD_Init();
    EV_Init();
    EC_Init();
    Q_Init(sc->difficulty);
    W_Init(sc->weather_bias);
    T_Init();
    JOB_Init();
    LOG_Init();
    RS_Init();
    FX_Init();

    GEN_Level(sc);
    L_Clear();
    GEN_FindStart(&lf_core_tx, &lf_core_ty);
    found_colony();
    PL_Spawn(lf_core_tx, lf_core_ty + 1);
    INV_Add(IT_ORE, 6);
    INV_Add(IT_CRYSTAL, 2);
    INV_Add(IT_OIL, 4);
    INV_Add(IT_BOLTS, 30);
    INV_Add(IT_FOOD, 3);
    INV_Add(IT_PLANK, 4);
    INV_Add(IT_MEDKIT, 1);
    INV_Add(IT_GEAR, 2);
    PW_Rebuild();
    L_Recompute();
    PATH_BuildFlowField(lf_core_tx, lf_core_ty);
    E_GridRebuild();
    if (sc->script >= 0)
        VM_Load(sc->script);
    lf_gamestate = GS_TITLE;
}

void G_Restart(void)
{
    scenario_t sc = lf_scenario;

    sc.seed += 1000;
    AU_StopAll();
    G_Init(&sc);
    lf_gamestate = GS_BRIEFING;
}

void G_NewDay(void)
{
    lf_day++;
    lf_daytime = 0;
    ST_Event(STAT_DAYS, 1);
    EV_Dispatch(EV_MESSAGE, 6, 0);
    E_Compact();
    E_Heal(lf_player, 20 * RS_Bonus(BONUS_HEAL));
    INV_Merge();
    INV_Sort();
    PATH_ResetStats();
    LOG_Addf("day %d dawns, %d%% explored", lf_day + 1, MAP_ExploredPercent());
    lf_score += 30;
}

void G_CheckEnd(void)
{
    if (lf_gamestate != GS_PLAYING)
        return;
    if (B_Count(BK_BEACON) == 0)
    {
        UI_Message("the beacon has fallen", 90);
        AU_StopAll();
        G_SetState(GS_GAMEOVER);
        return;
    }
    /* surviving 3 + difficulty full days, or finishing every task, wins */
    if (Q_AllDone() || lf_day >= 3 + lf_difficulty)
        G_SetState(GS_VICTORY);
}

/* moths gather around lamps at dusk */
static void spawn_ambient(void)
{
    int b;

    if (lf_daytime < NIGHT_START - 150 || lf_daytime > NIGHT_START + 100 || (lf_tick % 40) != 0)
        return;
    if (E_Count(EK_MOTH) >= 6)
        return;
    b = B_Nearest(lf_core_tx, lf_core_ty, BK_LAMP, 40);
    if (b >= 0)
    {
        fixed x = INT2FIX(lf_buildings[b].tx) + R_Fixed();
        fixed y = INT2FIX(lf_buildings[b].ty) + R_Fixed();

        E_Spawn(EK_MOTH, x, y);
    }
}

/*
 * One tick. UI first (it reacts to this tick's input), then the world in a
 * fixed order: entities, buildings, lighting, weather, events, economy,
 * script, quests, cosmetics. Audio is mixed every tick, even in menus.
 */
void G_Ticker(void)
{
    lf_tick++;
    UI_Tick();
    if (lf_gamestate == GS_PLAYING)
    {
        E_GridRebuild();
        E_ThinkAll();
        B_ThinkAll();
        if ((lf_tick & 3) == 0)
        {
            L_Flicker();
            L_Recompute();
        }
        W_Tick();
        T_Tick();
        EV_Tick();
        if ((lf_tick & 63) == 0)
            JOB_Refresh();
        RS_Tick();
        CK_Run();
        EC_Tick();
        VM_Run(64);
        Q_Tick();
        ST_CheckAchievements();
        spawn_ambient();
        G_CheckEnd();
        if (++lf_daytime >= DAY_LENGTH)
            G_NewDay();
    }
    PT_Tick();
    FX_Tick();
    AU_Mix();
}
