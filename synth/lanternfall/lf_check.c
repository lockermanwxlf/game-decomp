/*
 * lf_check.c - consistency checks run every 256 ticks. Failures are counted
 * (and folded into the state hash) instead of aborting, so a run that breaks
 * an invariant still finishes and shows up as different behaviour.
 */
#include "lf.h"

static int failures;
static uint32 last_signature;

int CK_Failures(void)
{
    return failures;
}

uint32 CK_Signature(void)
{
    return last_signature;
}

/* entity fields in range, targets valid, player index sane */
int CK_Entities(void)
{
    int i, bad = 0;

    for (i = 0; i < lf_num_ents; i++)
    {
        entity_t *e = &lf_ents[i];

        if (!(e->flags & EF_ACTIVE))
            continue;
        if (e->kind <= EK_NONE || e->kind >= NUM_EKINDS)
            bad++;
        if (e->x < 0 || e->y < 0 || e->x >= INT2FIX(MAP_W) || e->y >= INT2FIX(MAP_H))
            bad++;
        if (e->path_len < 0 || e->path_len > MAX_PATH || e->path_pos > e->path_len)
            bad++;
        if (e->target >= MAX_ENTS)
            bad++;
        if (e->health > e->maxhealth)
            bad++;
    }
    if (lf_player >= 0 && (lf_player >= MAX_ENTS || lf_ents[lf_player].kind != EK_PLAYER))
        bad++;
    return bad;
}

/* building <-> tile back references agree */
int CK_Buildings(void)
{
    int i, x, y, bad = 0;

    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *b = &lf_buildings[i];

        if (!b->active)
            continue;
        if (!MAP_InBounds(b->tx, b->ty) || lf_map[b->ty][b->tx].building != i)
            bad++;
        if (b->progress < 0 || b->progress > 100 || b->hp > b->maxhp)
            bad++;
    }
    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
        {
            int b = lf_map[y][x].building;

            if (b >= 0 && (b >= MAX_BUILDINGS || !lf_buildings[b].active
                           || lf_buildings[b].tx != x || lf_buildings[b].ty != y))
                bad++;
        }
    return bad;
}

/* tile flags implied by the type are present, light in range */
int CK_Map(void)
{
    int x, y, bad = 0;

    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
        {
            const tile_t *t = &lf_map[y][x];
            int implied = MAP_TileFlags(t->type) & (TF_SOLID | TF_LIQUID | TF_MINEABLE | TF_BUILT);

            if (t->type >= NUM_TILES || (t->flags & implied) != implied || t->light > 15)
                bad++;
        }
    return bad;
}

int CK_Inventory(void)
{
    int i, bad = 0;

    for (i = 0; i < INV_SLOTS; i++)
    {
        const slot_t *s = &lf_inventory[i];

        if (s->item == IT_NONE && s->count != 0)
            bad++;
        if (s->item != IT_NONE && (s->count <= 0 || s->count > MAX_STACK || s->item >= NUM_ITEMS))
            bad++;
    }
    if (lf_inv_selected < 0 || lf_inv_selected >= INV_SLOTS)
        bad++;
    return bad;
}

/* every network has a node, and powered consumers sit on a network */
int CK_Power(void)
{
    int i, bad = 0;

    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *b = &lf_buildings[i];

        if (!b->active)
            continue;
        if (b->network >= PW_NetworkCount())
            bad++;
        if (b->powered && lf_bkind_info[b->kind].power < 0 && b->network < 0)
            bad++;
    }
    for (i = 0; i < PW_NetworkCount(); i++)
        if (PW_Supply(i) < 0 || PW_Demand(i) < 0)
            bad++;
    return bad;
}

int CK_Heap(void)
{
    return M_CheckHeap() != 0;
}

void CK_Run(void)
{
    int bad;
    uint32 h;

    if ((lf_tick & 255) != 0)
        return;
    bad = CK_Entities() + CK_Buildings() + CK_Map() + CK_Inventory() + CK_Power() + CK_Heap();
    if (bad)
    {
        failures += bad;
        LOG_Addf("check: %d problems (%d total)", bad, failures);
    }
    H_Begin(&h);
    H_Int(&h, MAP_Checksum());
    H_Int(&h, failures);
    H_Int(&h, M_Used());
    H_Int(&h, M_Largest());
    last_signature = h;
}
