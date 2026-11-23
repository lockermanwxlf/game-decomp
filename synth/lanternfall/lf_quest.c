/*
 * lf_quest.c - the task list shown on the HUD. Quests are worked through in
 * order; finishing one pays a reward. All done means victory.
 */
#include "lf.h"

#define NUM_QUESTS 6

typedef struct {
    const char *text;
    int stat;            /* -1 = special */
    int target;
    int reward_item, reward_count, reward_coins;
} questdef_t;

static const questdef_t questdefs[NUM_QUESTS] = {
    { "mine ore",          STAT_MINED,   12, IT_BOLTS, 10, 10 },
    { "build lamps",       -1,           3,  IT_OIL, 3, 15 },
    { "drive off gloom",   STAT_KILLS,   10, IT_MEDKIT, 1, 20 },
    { "craft supplies",    STAT_CRAFTED, 3,  IT_GEAR, 1, 10 },
    { "trade",             STAT_TRADES,  4,  IT_LAMP_KIT, 1, 0 },
    { "survive the nights", STAT_DAYS,   3,  IT_NONE, 0, 100 },
};

static int base[NUM_QUESTS];     /* stat value when the quest became active */
static int done[NUM_QUESTS];
static int active;
static int target_scale;

void Q_Init(int difficulty)
{
    int i;

    for (i = 0; i < NUM_QUESTS; i++)
    {
        base[i] = 0;
        done[i] = 0;
    }
    active = 0;
    target_scale = 100 + difficulty * 25;
}

int Q_Count(void)
{
    return NUM_QUESTS;
}

int Q_Active(void)
{
    return active < NUM_QUESTS ? active : -1;
}

int Q_Target(int q)
{
    if (q < 0 || q >= NUM_QUESTS)
        return 0;
    return (questdefs[q].target * target_scale + 50) / 100;
}

int Q_Progress(int q)
{
    int v;

    if (q < 0 || q >= NUM_QUESTS)
        return 0;
    if (done[q])
        return Q_Target(q);
    if (questdefs[q].stat < 0)
        v = B_Count(BK_LAMP);
    else
        v = ST_Get(questdefs[q].stat) - base[q];
    return LF_MAX(0, LF_MIN(v, Q_Target(q)));
}

int Q_Done(int q)
{
    if (q < 0 || q >= NUM_QUESTS)
        return 0;
    return done[q];
}

const char *Q_Text(int q)
{
    if (q < 0 || q >= NUM_QUESTS)
        return "";
    return questdefs[q].text;
}

int Q_AllDone(void)
{
    return active >= NUM_QUESTS;
}

void Q_Reward(int q)
{
    const questdef_t *d = &questdefs[q];

    if (d->reward_item != IT_NONE && !INV_Add(d->reward_item, d->reward_count))
    {
        entity_t *p = E_Get(lf_player);

        if (p != NULL)
            IT_DropAt(d->reward_item, d->reward_count, p->x, p->y);
    }
    EC_AddCoins(d->reward_coins);
    lf_score += 40 + q * 10;
}

void Q_Tick(void)
{
    int q = Q_Active();

    if (q < 0)
        return;
    if (Q_Progress(q) < Q_Target(q))
        return;
    done[q] = 1;
    Q_Reward(q);
    VM_SetVar(15, q + 1);      /* scripts can see how far the player got */
    UI_Message("task complete", 60);
    active++;
    if (active < NUM_QUESTS && questdefs[active].stat >= 0)
        base[active] = ST_Get(questdefs[active].stat);
}
