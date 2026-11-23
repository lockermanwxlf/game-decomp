/*
 * lf_stats.c - counters for everything interesting, achievements derived
 * from them, and the end-of-game rating.
 */
#include "lf.h"

static int stats[NUM_STATS];
static int achieved;      /* bit set */

static const char *const stat_names[NUM_STATS] = {
    "kills", "mined", "built", "crafted", "deaths", "shots", "hits",
    "trades", "lamps lit", "days", "damage taken", "steps"
};

typedef struct {
    int stat, threshold;
    const char *name;
} achievement_t;

static const achievement_t achievements[] = {
    { STAT_KILLS, 10, "gloom hunter" },
    { STAT_KILLS, 40, "nightbreaker" },
    { STAT_MINED, 25, "prospector" },
    { STAT_BUILT, 5, "architect" },
    { STAT_CRAFTED, 5, "tinkerer" },
    { STAT_TRADES, 6, "merchant" },
    { STAT_DAYS, 2, "survivor" },
    { STAT_STEPS, 300, "wanderer" },
};
#define NUM_ACH ((int)(sizeof achievements / sizeof achievements[0]))

void ST_Init(void)
{
    int i;

    for (i = 0; i < NUM_STATS; i++)
        stats[i] = 0;
    achieved = 0;
}

void ST_Event(int stat, int amount)
{
    if (stat < 0 || stat >= NUM_STATS)
        return;
    stats[stat] += amount;
}

int ST_Get(int stat)
{
    if (stat < 0 || stat >= NUM_STATS)
        return 0;
    return stats[stat];
}

const char *ST_Name(int stat)
{
    if (stat < 0 || stat >= NUM_STATS)
        return "?";
    return stat_names[stat];
}

void ST_CheckAchievements(void)
{
    int i;

    for (i = 0; i < NUM_ACH; i++)
    {
        if (achieved & (1 << i))
            continue;
        if (stats[achievements[i].stat] >= achievements[i].threshold)
        {
            achieved |= 1 << i;
            UI_Message(achievements[i].name, 60);
            lf_score += 25;
        }
    }
}

int ST_Achievements(void)
{
    int i, n = 0;

    for (i = 0; i < NUM_ACH; i++)
        n += (achieved >> i) & 1;
    return n;
}

/* 0..5 stars from score, accuracy and survival */
int ST_Rating(void)
{
    int r = 0, acc;

    if (lf_score > 200)
        r++;
    if (lf_score > 800)
        r++;
    acc = stats[STAT_SHOTS] ? stats[STAT_HITS] * 100 / stats[STAT_SHOTS] : 0;
    if (acc > 40)
        r++;
    if (stats[STAT_DEATHS] == 0)
        r++;
    if (stats[STAT_DAYS] >= 3)
        r++;
    return r;
}
