/*
 * lf_jobs.c - the drone job board. The colony posts jobs (build, repair,
 * refuel, mine, haul); an idle drone claims the best-scoring open job, so two
 * drones never walk to the same task.
 */
#include "lf.h"

#define MAX_JOBS 48

typedef struct {
    int kind;
    int tx, ty;
    int target;      /* building index, or -1 */
    int priority;
    int claimed_by;  /* drone entity index, -1 = open */
    int age;
} job_t;

static job_t jobs[MAX_JOBS];

void JOB_Init(void)
{
    int i;

    for (i = 0; i < MAX_JOBS; i++)
    {
        jobs[i].kind = JOB_NONE;
        jobs[i].claimed_by = -1;
    }
}

int JOB_Find(int kind, int target)
{
    int i;

    for (i = 0; i < MAX_JOBS; i++)
        if (jobs[i].kind == kind && jobs[i].target == target)
            return i;
    return -1;
}

/* returns the job index; an identical open job is refreshed, not duplicated */
int JOB_Post(int kind, int tx, int ty, int target, int priority)
{
    int i = target >= 0 ? JOB_Find(kind, target) : -1;

    if (i >= 0)
    {
        jobs[i].priority = LF_MAX(jobs[i].priority, priority);
        jobs[i].age = 0;
        return i;
    }
    for (i = 0; i < MAX_JOBS; i++)
        if (jobs[i].kind == JOB_NONE)
        {
            jobs[i].kind = kind;
            jobs[i].tx = tx;
            jobs[i].ty = ty;
            jobs[i].target = target;
            jobs[i].priority = priority;
            jobs[i].claimed_by = -1;
            jobs[i].age = 0;
            return i;
        }
    return -1;
}

void JOB_Cancel(int job)
{
    if (job < 0 || job >= MAX_JOBS)
        return;
    jobs[job].kind = JOB_NONE;
    jobs[job].claimed_by = -1;
}

int JOB_Kind(int job)
{
    return job >= 0 && job < MAX_JOBS ? jobs[job].kind : JOB_NONE;
}

int JOB_Target(int job)
{
    return job >= 0 && job < MAX_JOBS ? jobs[job].target : -1;
}

void JOB_Pos(int job, int *tx, int *ty)
{
    *tx = jobs[job].tx;
    *ty = jobs[job].ty;
}

int JOB_Of(int drone)
{
    int i;

    for (i = 0; i < MAX_JOBS; i++)
        if (jobs[i].kind != JOB_NONE && jobs[i].claimed_by == drone)
            return i;
    return -1;
}

int JOB_Count(int kind)
{
    int i, n = 0;

    for (i = 0; i < MAX_JOBS; i++)
        if (jobs[i].kind != JOB_NONE && (kind == JOB_NONE || jobs[i].kind == kind))
            n++;
    return n;
}

/* higher is better: priority, minus distance, plus a little for old jobs */
int JOB_Score(int job, int drone)
{
    entity_t *d = &lf_ents[drone];
    int dist = LF_ABS(jobs[job].tx - E_TileX(d)) + LF_ABS(jobs[job].ty - E_TileY(d));

    return jobs[job].priority * 20 - dist + jobs[job].age / 30;
}

int JOB_Claim(int drone)
{
    int i, best = -1, bs = -100000, s;

    JOB_Release(drone);
    for (i = 0; i < MAX_JOBS; i++)
    {
        if (jobs[i].kind == JOB_NONE || jobs[i].claimed_by >= 0)
            continue;
        s = JOB_Score(i, drone);
        if (s > bs)
        {
            bs = s;
            best = i;
        }
    }
    if (best >= 0)
        jobs[best].claimed_by = drone;
    return best;
}

void JOB_Release(int drone)
{
    int j = JOB_Of(drone);

    if (j >= 0)
        jobs[j].claimed_by = -1;
}

void JOB_Complete(int drone)
{
    int j = JOB_Of(drone);

    if (j >= 0)
        JOB_Cancel(j);
}

/* drop jobs whose target is gone or done, and claims by dead drones */
void JOB_Expire(void)
{
    int i;

    for (i = 0; i < MAX_JOBS; i++)
    {
        job_t *j = &jobs[i];
        building_t *b;

        if (j->kind == JOB_NONE)
            continue;
        j->age++;
        if (j->claimed_by >= 0 && !E_Alive(j->claimed_by))
            j->claimed_by = -1;
        if (j->target < 0)
        {
            if (j->kind == JOB_MINE && !(MAP_Tile(j->tx, j->ty)->flags & TF_MINEABLE))
                JOB_Cancel(i);
            else if (j->age > 2000)
                JOB_Cancel(i);
            continue;
        }
        b = &lf_buildings[j->target];
        if (!b->active
            || (j->kind == JOB_BUILD && b->progress >= 100)
            || (j->kind == JOB_REPAIR && b->hp >= b->maxhp)
            || (j->kind == JOB_REFUEL && b->fuel >= 300))
            JOB_Cancel(i);
    }
}

/* look at the colony and post whatever needs doing */
void JOB_Refresh(void)
{
    int i, x, y;

    JOB_Expire();
    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *b = &lf_buildings[i];

        if (!b->active)
            continue;
        if (b->progress < 100)
            JOB_Post(JOB_BUILD, b->tx, b->ty, i, 3);
        else if (b->hp < b->maxhp / 2)
            JOB_Post(JOB_REPAIR, b->tx, b->ty, i, b->kind == BK_BEACON ? 5 : 2);
        else if (b->kind == BK_LAMP && !b->powered && b->fuel < 200 && B_ColonyCount(IT_OIL) > 0)
            JOB_Post(JOB_REFUEL, b->tx, b->ty, i, L_IsNight() ? 4 : 2);
    }
    if (JOB_Count(JOB_MINE) < 3)
    {
        if (MAP_NearestOfType(lf_core_tx, lf_core_ty, TILE_ORE, 20, &x, &y))
            JOB_Post(JOB_MINE, x, y, -1, 1);
        if (MAP_NearestOfType(lf_core_tx + 6, lf_core_ty - 6, TILE_CRYSTAL, 20, &x, &y))
            JOB_Post(JOB_MINE, x, y, -1, 1);
    }
}
