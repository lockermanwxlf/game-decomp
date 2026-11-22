// Behavioral oracle for Chocolate Doom demo playback. Linked in with
//   -Wl,--wrap=G_Ticker -Wl,--wrap=I_FinishUpdate -Wl,--wrap=I_SetPalette -Wl,--wrap=wipe_ScreenWipe
// so no game source is modified: the linker routes cross-file calls to the
// __wrap_ functions below, which call the real function and then hash state.
//
// Only active when DOOM_STATEHASH=<file> is set; otherwise every wrapper just
// calls through. Output, one line per event:
//   T <gametic> <hash>   game state after each tic (RNG, mobjs, players, sectors)
//   F <gametic> <hash>   first frame drawn after that tic (320x200 buffer + palette)
// Wipe frames are skipped: their count depends on wall-clock time.
// Pointers are never hashed (addresses move when a spliced function changes size);
// state pointers are hashed as indices into states[].

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "doomstat.h"
#include "d_player.h"
#include "i_video.h"
#include "info.h"
#include "m_random.h"
#include "p_local.h"
#include "r_state.h"

extern int gametic;
extern int rndindex, prndindex;

void __real_G_Ticker(void);
void __real_I_FinishUpdate(void);
void __real_I_SetPalette(byte *palette);

static FILE *out;
static int initialized;
static int frame_pending;          // a tic ran since the last hashed frame
static byte palette[768];

// FNV-1a, 64-bit
static unsigned long long h;
static void mix(const void *p, size_t n)
{
    const unsigned char *b = p;
    while (n--) { h ^= *b++; h *= 1099511628211ULL; }
}
static void mixi(long long v) { mix(&v, sizeof v); }

static int open_once(void)
{
    if (!initialized)
    {
        const char *path = getenv("DOOM_STATEHASH");
        initialized = 1;
        out = path ? fopen(path, "w") : NULL;
    }
    return out != NULL;
}

static long long state_index(const state_t *s) { return s ? (long long)(s - states) : -1; }

static void hash_mobj(const mobj_t *m)
{
    mixi(m->x); mixi(m->y); mixi(m->z); mixi(m->angle);
    mixi(m->momx); mixi(m->momy); mixi(m->momz);
    mixi(m->floorz); mixi(m->ceilingz); mixi(m->radius); mixi(m->height);
    mixi(m->type); mixi(m->sprite); mixi(m->frame); mixi(m->tics);
    mixi(state_index(m->state)); mixi(m->flags); mixi(m->health);
    mixi(m->movedir); mixi(m->movecount); mixi(m->reactiontime);
    mixi(m->threshold); mixi(m->lastlook);
    mixi(m->target != NULL); mixi(m->tracer != NULL); mixi(m->player != NULL);
}

static void hash_player(const player_t *p)
{
    int i;
    mixi(p->playerstate); mixi(p->viewz); mixi(p->viewheight);
    mixi(p->deltaviewheight); mixi(p->bob);
    mixi(p->health); mixi(p->armorpoints); mixi(p->armortype);
    mix(p->powers, sizeof p->powers); mix(p->cards, sizeof p->cards);
    mixi(p->backpack); mixi(p->readyweapon); mixi(p->pendingweapon);
    mix(p->weaponowned, sizeof p->weaponowned);
    mix(p->ammo, sizeof p->ammo); mix(p->maxammo, sizeof p->maxammo);
    mixi(p->attackdown); mixi(p->usedown); mixi(p->refire);
    mixi(p->killcount); mixi(p->itemcount); mixi(p->secretcount);
    mixi(p->damagecount); mixi(p->bonuscount);
    mixi(p->extralight); mixi(p->fixedcolormap);
    for (i = 0; i < NUMPSPRITES; i++)
    {
        mixi(state_index(p->psprites[i].state));
        mixi(p->psprites[i].tics); mixi(p->psprites[i].sx); mixi(p->psprites[i].sy);
    }
}

void __wrap_G_Ticker(void)
{
    thinker_t *t;
    int i;

    __real_G_Ticker();
    if (!open_once())
        return;

    h = 14695981039346656037ULL;
    mixi(gametic); mixi(gamestate); mixi(leveltime);
    mixi(rndindex); mixi(prndindex);
    if (gamestate == GS_LEVEL)
    {
        for (i = 0; i < MAXPLAYERS; i++)
        {
            mixi(playeringame[i]);
            if (playeringame[i])
                hash_player(&players[i]);
        }
        for (t = thinkercap.next; t != &thinkercap; t = t->next)
        {
            // mobjs are hashed in full; other thinkers (doors, lifts, lights)
            // act on sectors, which are hashed below
            if (t->function.acp1 == (actionf_p1) P_MobjThinker)
                hash_mobj((const mobj_t *) t);
            else
                mixi(1);
        }
        for (i = 0; i < numsectors; i++)
        {
            mixi(sectors[i].floorheight); mixi(sectors[i].ceilingheight);
            mixi(sectors[i].lightlevel); mixi(sectors[i].special);
        }
    }
    fprintf(out, "T %d %016llx\n", gametic, h);
    frame_pending = 1;
}

// D_RunFrame calls this once per wipe frame, then I_FinishUpdate. How far the melt
// has progressed depends on wall-clock time, so a wipe frame is never hashed (this
// includes the first one, which follows the tic that started the wipe).
int __real_wipe_ScreenWipe(int wipeno, int x, int y, int width, int height, int ticks);
int __wrap_wipe_ScreenWipe(int wipeno, int x, int y, int width, int height, int ticks)
{
    frame_pending = 0;
    return __real_wipe_ScreenWipe(wipeno, x, y, width, height, ticks);
}

void __wrap_I_SetPalette(byte *p)
{
    memcpy(palette, p, sizeof palette);
    __real_I_SetPalette(p);
}

void __wrap_I_FinishUpdate(void)
{
    if (frame_pending && open_once())
    {
        h = 14695981039346656037ULL;
        mix(I_VideoBuffer, SCREENWIDTH * SCREENHEIGHT * sizeof(pixel_t));
        mix(palette, sizeof palette);
        fprintf(out, "F %d %016llx\n", gametic, h);
        frame_pending = 0;
    }
    __real_I_FinishUpdate();
}
