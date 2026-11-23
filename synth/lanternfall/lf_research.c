/*
 * lf_research.c - a short tech list. Finished workshops turn crystals from
 * storage into research points; techs unlock in order of affordability and
 * feed bonuses back into the rest of the game through RS_Bonus.
 */
#include "lf.h"

typedef struct {
    const char *name;
    int cost;
    int requires;    /* tech index or -1 */
} tech_t;

static const tech_t techs[NUM_TECHS] = {
    { "bright wicks", 20, -1 },
    { "hard bolts",   25, -1 },
    { "fast drones",  30, TECH_BRIGHT_WICKS },
    { "deep picks",   30, -1 },
    { "big crates",   35, TECH_DEEP_PICKS },
    { "solar glass",  45, TECH_BRIGHT_WICKS },
    { "tripwires",    40, TECH_HARD_BOLTS },
    { "medicine",     50, -1 },
};

static int points, unlocked, spent;

void RS_Init(void)
{
    points = 0;
    unlocked = 0;
    spent = 0;
}

int RS_Points(void)
{
    return points;
}

int RS_Has(int tech)
{
    return tech >= 0 && tech < NUM_TECHS && (unlocked >> tech) & 1;
}

int RS_Cost(int tech)
{
    if (tech < 0 || tech >= NUM_TECHS)
        return 0;
    return techs[tech].cost + lf_difficulty * 5;
}

const char *RS_Name(int tech)
{
    if (tech < 0 || tech >= NUM_TECHS)
        return "?";
    return techs[tech].name;
}

int RS_Count(void)
{
    int i, n = 0;

    for (i = 0; i < NUM_TECHS; i++)
        n += RS_Has(i);
    return n;
}

int RS_Progress(void)
{
    return spent;
}

int RS_Unlock(int tech)
{
    if (tech < 0 || tech >= NUM_TECHS || RS_Has(tech))
        return 0;
    if (techs[tech].requires >= 0 && !RS_Has(techs[tech].requires))
        return 0;
    if (points < RS_Cost(tech))
        return 0;
    points -= RS_Cost(tech);
    spent += RS_Cost(tech);
    unlocked |= 1 << tech;
    {
        char buf[48];

        S_Format(buf, sizeof buf, "researched %s", techs[tech].name);
        LOG_Add(buf);
    }
    UI_Message(techs[tech].name, 60);
    return 1;
}

/* cheapest tech whose requirement is met and that we can afford, or -1 */
int RS_NextAffordable(void)
{
    int i, best = -1;

    for (i = 0; i < NUM_TECHS; i++)
    {
        if (RS_Has(i) || (techs[i].requires >= 0 && !RS_Has(techs[i].requires)))
            continue;
        if (RS_Cost(i) > points)
            continue;
        if (best < 0 || RS_Cost(i) < RS_Cost(best))
            best = i;
    }
    return best;
}

int RS_Bonus(int what)
{
    switch (what)
    {
    case BONUS_LAMP: return RS_Has(TECH_BRIGHT_WICKS) + RS_Has(TECH_SOLAR_GLASS);
    case BONUS_BOLT: return RS_Has(TECH_HARD_BOLTS) * 4 + RS_Has(TECH_TRIPWIRES) * 2;
    case BONUS_DRONE: return RS_Has(TECH_FAST_DRONES) ? 4 : 3;     /* speed numerator over 3 */
    case BONUS_MINE: return RS_Has(TECH_DEEP_PICKS) ? 2 : 0;
    case BONUS_STORAGE: return RS_Has(TECH_BIG_CRATES) ? 2 : 1;
    case BONUS_HEAL: return RS_Has(TECH_MEDICINE) ? 2 : 1;
    default: return 0;
    }
}

void RS_Tick(void)
{
    int i, t;

    if ((lf_tick % 120) != 0)
        return;
    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *b = &lf_buildings[i];

        if (!b->active || b->kind != BK_WORKSHOP || b->progress < 100)
            continue;
        /* one crystal from the colony stock becomes research */
        if (B_ColonyTake(IT_CRYSTAL, 1))
            points += 6 + b->level * 2 + (b->powered ? 4 : 0);
        else
            points += b->powered ? 3 : 2;   /* slow progress without crystals */
    }
    t = RS_NextAffordable();
    if (t >= 0)
        RS_Unlock(t);
}
