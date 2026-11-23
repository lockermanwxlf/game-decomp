/*
 * lf_econ.c - coins, prices and trading with caravans. Prices drift each
 * day with demand; selling floods the market and lowers the price.
 */
#include "lf.h"

static int coins;
static int price[NUM_ITEMS];
static int demand[NUM_ITEMS];     /* percent, 100 = normal */
static int sold_today[NUM_ITEMS];

void EC_Init(void)
{
    int i;

    coins = 30;
    for (i = 0; i < NUM_ITEMS; i++)
    {
        demand[i] = 100;
        sold_today[i] = 0;
        price[i] = IT_Value(i);
    }
}

int EC_Coins(void)
{
    return coins;
}

void EC_AddCoins(int n)
{
    coins += n;
    if (coins < 0)
        coins = 0;
    if (n > 0)
        ST_Event(STAT_TRADES, 0);
}

int EC_Demand(int item)
{
    if (item <= IT_NONE || item >= NUM_ITEMS)
        return 0;
    return demand[item];
}

int EC_Price(int item)
{
    if (item <= IT_NONE || item >= NUM_ITEMS)
        return 0;
    return price[item];
}

static void reprice(int item)
{
    int p = IT_Value(item) * demand[item] / 100;

    price[item] = p < 1 ? 1 : p;
}

void EC_Shock(int item, int percent)
{
    if (item <= IT_NONE || item >= NUM_ITEMS)
        return;
    demand[item] = demand[item] * percent / 100;
    demand[item] = LF_MAX(25, LF_MIN(400, demand[item]));
    reprice(item);
}

/* once a day: demand relaxes toward 100, with a random wobble */
void EC_Tick(void)
{
    int i;

    if (lf_daytime != 0)
        return;
    for (i = IT_ORE; i < NUM_ITEMS; i++)
    {
        demand[i] += (100 - demand[i]) / 4 + R_Range(-8, 8);
        demand[i] -= sold_today[i] / 2;
        demand[i] = LF_MAX(25, LF_MIN(400, demand[i]));
        sold_today[i] = 0;
        reprice(i);
    }
    coins -= EC_Upkeep();
    if (coins < 0)
        coins = 0;
}

int EC_Buy(int item, int count)
{
    int cost;

    if (item <= IT_NONE || item >= NUM_ITEMS || count <= 0)
        return 0;
    cost = (price[item] * 5 / 4 + 1) * count;    /* buying costs more */
    if (cost > coins)
        return 0;
    if (!INV_Add(item, count))
        return 0;
    coins -= cost;
    demand[item] += count;
    reprice(item);
    ST_Event(STAT_TRADES, 1);
    AU_Play(SND_COIN, 0, 0);
    return 1;
}

int EC_Sell(int item, int count)
{
    if (item <= IT_NONE || item >= NUM_ITEMS || count <= 0)
        return 0;
    if (!INV_Remove(item, count))
        return 0;
    coins += price[item] * count;
    sold_today[item] += count;
    demand[item] -= count;
    demand[item] = LF_MAX(25, demand[item]);
    reprice(item);
    ST_Event(STAT_TRADES, 1);
    AU_Play(SND_COIN, 0, 0);
    return 1;
}

/* daily cost of keeping the colony going */
int EC_Upkeep(void)
{
    return B_Count(BK_TURRET) * 2 + B_Count(BK_WORKSHOP) + E_Count(EK_DRONE);
}

int EC_NetWorth(void)
{
    int i, w = coins;

    for (i = 0; i < INV_SLOTS; i++)
        w += price[lf_inventory[i].item] * lf_inventory[i].count;
    for (i = 0; i < lf_num_buildings; i++)
        if (lf_buildings[i].active)
            w += lf_bkind_info[lf_buildings[i].kind].maxhp / 10;
    return w;
}

/*
 * A caravan reached the colony: it buys surplus ore and crystal and sells
 * what the colony is short of, as far as coins allow.
 */
void EC_CaravanArrive(int id)
{
    int keep_ore = 20, keep_crystal = 6, n;

    (void)id;
    n = INV_Count(IT_ORE) - keep_ore;
    if (n > 0)
        EC_Sell(IT_ORE, n);
    n = INV_Count(IT_CRYSTAL) - keep_crystal;
    if (n > 0)
        EC_Sell(IT_CRYSTAL, n);
    if (INV_Count(IT_OIL) < 5)
        EC_Buy(IT_OIL, 5 - INV_Count(IT_OIL));
    if (INV_Count(IT_BOLTS) < 20)
        EC_Buy(IT_BOLTS, 10);
    if (INV_Count(IT_FOOD) < 3)
        EC_Buy(IT_FOOD, 3);
    if (INV_Count(IT_PLANK) < 4)
        EC_Buy(IT_PLANK, 4);
    if (coins > 120 && INV_Count(IT_GEAR) < 2)
        EC_Buy(IT_GEAR, 1);
    UI_Message("a caravan trades with you", 60);
}
