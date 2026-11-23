/*
 * lf_power.c - power networks. Two finished buildings are linked when they
 * are within LINK_RANGE tiles and at least one of them is a pylon or a
 * generator. Each connected group is a network; generators with fuel supply
 * it, consumers draw from it in priority order.
 */
#include "lf.h"

#define LINK_RANGE 4
#define MAX_NETS 32

static int num_nets;
static int net_supply[MAX_NETS], net_demand[MAX_NETS];

static int is_node(const building_t *b)
{
    return b->kind == BK_PYLON || b->kind == BK_GENERATOR;
}

static int linked(const building_t *a, const building_t *b)
{
    if (!is_node(a) && !is_node(b))
        return 0;
    return LF_MAX(LF_ABS(a->tx - b->tx), LF_ABS(a->ty - b->ty)) <= LINK_RANGE;
}

int PW_Connected(int a, int b)
{
    if (a < 0 || b < 0)
        return 0;
    return lf_buildings[a].network >= 0 && lf_buildings[a].network == lf_buildings[b].network;
}

void PW_Rebuild(void)
{
    int stack[MAX_BUILDINGS];
    int i, j, sp, cur;

    for (i = 0; i < lf_num_buildings; i++)
        lf_buildings[i].network = -1;
    num_nets = 0;
    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *b = &lf_buildings[i];

        if (!b->active || b->progress < 100 || b->network >= 0 || !is_node(b))
            continue;
        if (num_nets >= MAX_NETS)
            break;
        b->network = num_nets;
        sp = 0;
        stack[sp++] = i;
        while (sp > 0)
        {
            cur = stack[--sp];
            for (j = 0; j < lf_num_buildings; j++)
            {
                building_t *o = &lf_buildings[j];

                if (!o->active || o->progress < 100 || o->network >= 0)
                    continue;
                if (!linked(&lf_buildings[cur], o))
                    continue;
                o->network = num_nets;
                /* only nodes extend the network further */
                if (is_node(o))
                    stack[sp++] = j;
            }
        }
        num_nets++;
    }
    PW_Distribute();
}

int PW_NetworkCount(void)
{
    return num_nets;
}

int PW_Supply(int net)
{
    if (net < 0 || net >= num_nets)
        return 0;
    return net_supply[net];
}

int PW_Demand(int net)
{
    if (net < 0 || net >= num_nets)
        return 0;
    return net_demand[net];
}

int PW_IsPowered(int b)
{
    if (b < 0 || b >= lf_num_buildings)
        return 0;
    return lf_buildings[b].powered;
}

int PW_TotalSupply(void)
{
    int n, s = 0;

    for (n = 0; n < num_nets; n++)
        s += net_supply[n];
    return s;
}

static int priority(int kind)
{
    switch (kind)
    {
    case BK_TURRET: return 0;
    case BK_BEACON: return 1;
    case BK_LAMP: return 2;
    case BK_WORKSHOP: return 3;
    default: return 4;
    }
}

void PW_Distribute(void)
{
    int i, n, p, left[MAX_NETS];

    for (n = 0; n < MAX_NETS; n++)
    {
        net_supply[n] = 0;
        net_demand[n] = 0;
    }
    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *b = &lf_buildings[i];
        int pw = lf_bkind_info[b->kind].power;

        b->powered = 0;
        if (!b->active || b->progress < 100 || b->network < 0)
            continue;
        if (pw > 0 && b->fuel > 0)
            net_supply[b->network] += pw * b->level;
        else if (pw < 0)
            net_demand[b->network] += -pw;
    }
    for (n = 0; n < num_nets; n++)
        left[n] = net_supply[n];
    /* hand out power by priority class, lowest building index first */
    for (p = 0; p <= 4; p++)
        for (i = 0; i < lf_num_buildings; i++)
        {
            building_t *b = &lf_buildings[i];
            int need = -lf_bkind_info[b->kind].power;

            if (!b->active || b->progress < 100 || b->network < 0 || need <= 0)
                continue;
            if (priority(b->kind) != p || left[b->network] < need)
                continue;
            left[b->network] -= need;
            b->powered = 1;
        }
    for (i = 0; i < lf_num_buildings; i++)
        if (lf_buildings[i].active && lf_bkind_info[lf_buildings[i].kind].power > 0)
            lf_buildings[i].powered = lf_buildings[i].fuel > 0;
}
