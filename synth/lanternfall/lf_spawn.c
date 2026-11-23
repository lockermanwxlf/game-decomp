/*
 * lf_spawn.c - night wave planning. A budget grows with the day and the
 * difficulty; it is spent on creatures by cost, the group is placed at the
 * darkest spawn point in a formation, and a few become elites.
 */
#include "lf.h"

static int last_wave;

int SP_Cost(int kind)
{
    switch (kind)
    {
    case EK_GLOOMLING: return 2;
    case EK_GLOOMBRUTE: return 7;
    case EK_WISP: return 4;
    default: return 100;
    }
}

/* doubles roughly every two days: base + log2 growth */
int SP_Budget(int day, int difficulty)
{
    int b = 6 + difficulty * 3 + day * 4;

    b += F_Log2((uint32)(day + 1) * 8) * 2;
    return b;
}

int SP_LastWaveSize(void)
{
    return last_wave;
}

/* how dark the surroundings of a spawn point are: higher is darker */
int SP_Darkness(int tx, int ty)
{
    int dx, dy, d = 0;

    for (dy = -2; dy <= 2; dy++)
        for (dx = -2; dx <= 2; dx++)
            d += 15 - L_At(tx + dx, ty + dy);
    return d;
}

/* the darkest spawn point, ties broken by `salt` so waves vary */
int SP_PickSpawnPoint(int *ox, int *oy, int salt)
{
    int x, y, best = -1, score;

    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
        {
            if (!(lf_map[y][x].flags & TF_SPAWN))
                continue;
            score = SP_Darkness(x, y) * 4 + R_Noise2(x, y, salt) / 16;
            if (score > best)
            {
                best = score;
                *ox = x;
                *oy = y;
            }
        }
    return best >= 0;
}

/* spend the budget: brutes and wisps unlock as the days pass */
int SP_Plan(int budget, spawnorder_t *out, int max)
{
    int n = 0, w[3], k, kinds[3] = { EK_GLOOMLING, EK_GLOOMBRUTE, EK_WISP };

    w[0] = 60;
    w[1] = lf_day >= 1 ? 10 + lf_day * 4 : 0;
    w[2] = 15 + lf_difficulty * 5;
    while (budget > 0 && n < max)
    {
        k = kinds[R_Weighted(w, 3)];
        if (SP_Cost(k) > budget)
            k = EK_GLOOMLING;
        if (SP_Cost(k) > budget)
            break;
        budget -= SP_Cost(k);
        out[n].kind = k;
        out[n].x = 0;
        out[n].y = 0;
        out[n].elite = R_Dice(2, 6) >= 11 - lf_difficulty;
        n++;
    }
    return n;
}

/* shapes: 0 cluster, 1 line, 2 ring */
void SP_Formation(spawnorder_t *orders, int n, int cx, int cy, int shape)
{
    int i, order[64], m = LF_MIN(n, 64);

    for (i = 0; i < m; i++)
        order[i] = i;
    R_Shuffle(order, m);
    for (i = 0; i < m; i++)
    {
        spawnorder_t *o = &orders[order[i]];

        switch (shape)
        {
        case 1:
            o->x = cx + i - m / 2;
            o->y = cy;
            break;
        case 2:
        {
            int ang = i * ANG_COUNT / (m ? m : 1);

            o->x = cx + FIX2INT(F_Cos(ang) * 3);
            o->y = cy + FIX2INT(F_Sin(ang) * 3);
            break;
        }
        default:
            o->x = cx + R_Range(-1, 1);
            o->y = cy + R_Range(-1, 1);
            break;
        }
        if (!MAP_Walkable(o->x, o->y, o->kind == EK_WISP))
        {
            o->x = cx;
            o->y = cy;
        }
    }
}

void SP_MakeElite(int id)
{
    entity_t *e = E_Get(id);

    if (e == NULL)
        return;
    e->maxhealth = e->maxhealth * 3 / 2;
    e->health = e->maxhealth;
    e->param[3] = 1;           /* marks an elite */
}

int SP_Commit(const spawnorder_t *orders, int n)
{
    int i, spawned = 0, id;

    for (i = 0; i < n; i++)
    {
        id = E_Spawn(orders[i].kind, INT2FIX(orders[i].x) + FRAC_HALF, INT2FIX(orders[i].y) + FRAC_HALF);
        if (id < 0)
            continue;
        if (orders[i].elite)
            SP_MakeElite(id);
        AI_SetState(id, ES_SEEK, 200);
        spawned++;
    }
    last_wave = spawned;
    return spawned;
}
