/*
 * lf_events.c - delayed event queue: night waves, caravans, quakes,
 * spreading roots, messages and script triggers.
 */
#include "lf.h"

#define MAX_EVENTS 48

typedef struct {
    int kind, a, b, when;
    int used;
} event_t;

static event_t events[MAX_EVENTS];

static const char *const messages[] = {
    "night is coming",
    "the gloom stirs",
    "a caravan approaches",
    "the ground shakes",
    "roots creep across the floor",
    "keep the lamps burning",
    "dawn breaks",
};

void EV_Init(void)
{
    int i;

    for (i = 0; i < MAX_EVENTS; i++)
        events[i].used = 0;
}

void EV_Push(int kind, int a, int b, int delay)
{
    int i;

    for (i = 0; i < MAX_EVENTS; i++)
        if (!events[i].used)
        {
            events[i].kind = kind;
            events[i].a = a;
            events[i].b = b;
            events[i].when = lf_tick + delay;
            events[i].used = 1;
            return;
        }
}

int EV_Pending(void)
{
    int i, n = 0;

    for (i = 0; i < MAX_EVENTS; i++)
        n += events[i].used;
    return n;
}

int EV_NextWaveIn(void)
{
    int i, best = -1;

    for (i = 0; i < MAX_EVENTS; i++)
        if (events[i].used && events[i].kind == EV_WAVE)
            if (best < 0 || events[i].when - lf_tick < best)
                best = events[i].when - lf_tick;
    return best;
}

/* schedule tonight's waves: more and stronger as the days go by */
void EV_ScheduleWaves(void)
{
    int waves = 1 + lf_day / 2 + lf_difficulty / 2, i;
    int strength = 2 + lf_day + lf_difficulty * 2;

    if (waves > 4)
        waves = 4;
    for (i = 0; i < waves; i++)
        EV_Push(EV_WAVE, strength + i, i, (NIGHT_START - lf_daytime) + 40 + i * 110);
    EV_Push(EV_MESSAGE, 0, 0, NIGHT_START - lf_daytime - 60);
    if (lf_day % 2 == 1)
        EV_Push(EV_CARAVAN, 0, 0, R_Range(60, 300));
    if (R_Chance(15 + lf_day * 3))
    {
        int power = R_Range(2, 4);

        EV_Push(EV_QUAKE, power, 0, R_Range(100, NIGHT_START));
    }
    if (R_Chance(25))
        EV_Push(EV_BLOOM, 0, 0, R_Range(50, 600));
}

/* `strength` scales the planner's budget; the order list lives in temp memory */
void EV_SpawnWave(int strength)
{
    spawnorder_t *orders;
    int n, x, y, budget;

    if (!SP_PickSpawnPoint(&x, &y, lf_tick))
        return;
    orders = M_Alloc(64 * (int)sizeof(spawnorder_t), TAG_TEMP);
    if (orders == NULL)
        return;
    budget = SP_Budget(lf_day, lf_difficulty) * strength / (4 + lf_day);
    n = SP_Plan(budget, orders, 64);
    SP_Formation(orders, n, x, y, (lf_day + strength) % 3);
    n = SP_Commit(orders, n);
    M_FreeTag(TAG_TEMP);
    LOG_Addf("a wave of %d gloom (budget %d)", n, budget);
    AU_Play(SND_ALARM, 0, 0);
    FX_Shake(2, 10);
    EV_Dispatch(EV_MESSAGE, 1, 0);
}

static void quake(int power)
{
    int i, x, y;

    UI_Message(messages[3], 45);
    FX_Shake(4, 30);
    EC_Shock(IT_ORE, 140);
    EC_Shock(IT_CRYSTAL, 120);
    for (i = 0; i < power * 6; i++)
    {
        if (!MAP_RandomFloor(&x, &y, 10))
            continue;
        if (MAP_CountAround(x, y, TILE_ROCK, 1) >= 3 && B_At(x, y) < 0)
            MAP_SetType(x, y, TILE_RUBBLE);
    }
    for (i = 0; i < lf_num_buildings; i++)
        if (lf_buildings[i].active && R_Chance(20))
        {
            B_Damage(i, power * 5);
            /* a badly shaken building may collapse a little later */
            if (lf_buildings[i].active && lf_buildings[i].kind != BK_BEACON && R_Chance(10 * power))
                EV_Push(EV_COLLAPSE, lf_buildings[i].tx, lf_buildings[i].ty, 30);
        }
    MAP_FloodRegions();
}

static void bloom(void)
{
    int x, y, grown = 0;

    for (y = 1; y < MAP_H - 1; y++)
        for (x = 1; x < MAP_W - 1; x++)
            if (MAP_Type(x, y) == TILE_FLOOR && L_At(x, y) < 3
                && MAP_CountAround(x, y, TILE_ROOTS, 1) >= 2 && R_Chance(20))
            {
                MAP_SetType(x, y, TILE_ROOTS);
                grown++;
            }
    if (grown)
        UI_Message(messages[4], 45);
}

void EV_Dispatch(int kind, int a, int b)
{
    switch (kind)
    {
    case EV_WAVE:
        EV_SpawnWave(a);
        break;
    case EV_CARAVAN:
    {
        int side = R_Chance(50), y = R_Range(4, MAP_H - 5), x = side ? 2 : MAP_W - 3, k, id;

        for (k = 0; k < 20 && !MAP_Walkable(x, y, 0); k++)
            x += side ? 1 : -1;
        id = E_Spawn(EK_CARAVAN, INT2FIX(x) + FRAC_HALF, INT2FIX(y) + FRAC_HALF);
        if (id >= 0)
            lf_ents[id].goal_x = x;
        UI_Message(messages[2], 45);
        break;
    }
    case EV_QUAKE:
        quake(a);
        break;
    case EV_MESSAGE:
        if (a >= 0 && a < (int)(sizeof messages / sizeof messages[0]))
            UI_Message(messages[a], 60);
        break;
    case EV_SCRIPT:
        VM_Load(a);
        break;
    case EV_BLOOM:
        bloom();
        break;
    case EV_COLLAPSE:
        if (B_At(a, b) >= 0)
            B_Damage(B_At(a, b), 1000);
        MAP_SetType(a, b, TILE_RUBBLE);
        break;
    default:
        break;
    }
}

void EV_Tick(void)
{
    int i;

    /* dispatch due events in slot order; an event may push new ones */
    for (i = 0; i < MAX_EVENTS; i++)
    {
        if (!events[i].used || events[i].when > lf_tick)
            continue;
        events[i].used = 0;
        EV_Dispatch(events[i].kind, events[i].a, events[i].b);
    }
    if (lf_daytime == 1)
        EV_ScheduleWaves();
    /* the map may have changed during the day: refresh the creatures' route */
    if (lf_daytime == NIGHT_START)
        PATH_BuildFlowField(lf_core_tx, lf_core_ty);
}
