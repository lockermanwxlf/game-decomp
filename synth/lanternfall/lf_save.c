/*
 * lf_save.c - save games to in-memory slots. Little-endian 32-bit fields,
 * a magic number and version up front, an FNV checksum at the end. Only the
 * world, entities, buildings, inventory and core counters are saved; the
 * weather, event queue and script keep running across a load.
 */
#include "lf.h"

#define SAVE_MAGIC 0x4c465356     /* "LFSV" */
#define SAVE_VERSION 3
#define SLOT_SIZE (160 * 1024)
#define NUM_SLOTS 2

static byte slots[NUM_SLOTS][SLOT_SIZE];
static int slot_len[NUM_SLOTS];

typedef struct {
    byte *buf;
    int pos, max, overflow;
} writer_t;

typedef struct {
    const byte *buf;
    int pos, len, error;
} reader_t;

static void put(writer_t *w, int v)
{
    if (w->pos + 4 > w->max)
    {
        w->overflow = 1;
        return;
    }
    w->buf[w->pos++] = (byte)v;
    w->buf[w->pos++] = (byte)(v >> 8);
    w->buf[w->pos++] = (byte)(v >> 16);
    w->buf[w->pos++] = (byte)(v >> 24);
}

static int get(reader_t *r)
{
    int v;

    if (r->pos + 4 > r->len)
    {
        r->error = 1;
        return 0;
    }
    v = r->buf[r->pos] | (r->buf[r->pos + 1] << 8) | (r->buf[r->pos + 2] << 16)
        | ((int)((uint32)r->buf[r->pos + 3] << 24));
    r->pos += 4;
    return v;
}

uint32 SV_Checksum(const byte *buf, int len)
{
    uint32 h = 2166136261u;
    int i;

    for (i = 0; i < len; i++)
    {
        h ^= buf[i];
        h *= 16777619u;
    }
    return h;
}

static void put_entity(writer_t *w, const entity_t *e)
{
    int i;

    put(w, e->kind);
    put(w, e->flags);
    put(w, e->x);
    put(w, e->y);
    put(w, e->vx);
    put(w, e->vy);
    put(w, e->radius);
    put(w, e->angle);
    put(w, e->health);
    put(w, e->maxhealth);
    put(w, e->state);
    put(w, e->timer);
    put(w, e->target);
    put(w, e->goal_x);
    put(w, e->goal_y);
    put(w, e->team);
    put(w, e->carry_item);
    put(w, e->carry_count);
    put(w, e->anim);
    put(w, e->cooldown);
    put(w, e->path_len);
    put(w, e->path_pos);
    for (i = 0; i < e->path_len; i++)
        put(w, e->path[i]);
    for (i = 0; i < 4; i++)
        put(w, e->param[i]);
}

static void get_entity(reader_t *r, entity_t *e)
{
    int i;

    M_Set(e, 0, sizeof *e);
    e->kind = get(r);
    e->flags = get(r);
    e->x = get(r);
    e->y = get(r);
    e->vx = get(r);
    e->vy = get(r);
    e->radius = get(r);
    e->angle = get(r);
    e->health = get(r);
    e->maxhealth = get(r);
    e->state = get(r);
    e->timer = get(r);
    e->target = get(r);
    e->goal_x = get(r);
    e->goal_y = get(r);
    e->team = get(r);
    e->carry_item = get(r);
    e->carry_count = get(r);
    e->anim = get(r);
    e->cooldown = get(r);
    e->path_len = get(r);
    e->path_pos = get(r);
    if (e->path_len < 0 || e->path_len > MAX_PATH)
    {
        r->error = 1;
        e->path_len = 0;
    }
    for (i = 0; i < e->path_len; i++)
        e->path[i] = (short)get(r);
    for (i = 0; i < 4; i++)
        e->param[i] = get(r);
    e->next_in_cell = -1;
}

int SV_Save(byte *buf, int max)
{
    writer_t w;
    int x, y, i, inv[2 * INV_SLOTS + 1], n;

    w.buf = buf;
    w.pos = 0;
    w.max = max - 4;
    w.overflow = 0;
    put(&w, SAVE_MAGIC);
    put(&w, SAVE_VERSION);
    put(&w, lf_tick);
    put(&w, lf_daytime);
    put(&w, lf_day);
    put(&w, lf_score);
    put(&w, (int)R_State());
    put(&w, lf_core_tx);
    put(&w, lf_core_ty);
    put(&w, EC_Coins());
    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
        {
            const tile_t *t = &lf_map[y][x];

            put(&w, t->type | (t->flags << 8) | (t->amount << 16));
            put(&w, t->building);
        }
    put(&w, lf_num_ents);
    put(&w, lf_player);
    for (i = 0; i < lf_num_ents; i++)
    {
        put(&w, (lf_ents[i].flags & EF_ACTIVE) != 0);
        if (lf_ents[i].flags & EF_ACTIVE)
            put_entity(&w, &lf_ents[i]);
    }
    put(&w, lf_num_buildings);
    for (i = 0; i < lf_num_buildings; i++)
    {
        const building_t *b = &lf_buildings[i];
        int k;

        put(&w, b->active);
        put(&w, b->kind);
        put(&w, b->tx);
        put(&w, b->ty);
        put(&w, b->hp);
        put(&w, b->maxhp);
        put(&w, b->progress);
        put(&w, b->level);
        put(&w, b->fuel);
        put(&w, b->timer);
        for (k = 0; k < 4; k++)
            put(&w, b->stock[k]);
    }
    n = INV_Encode(inv, 2 * INV_SLOTS + 1);
    put(&w, n);
    for (i = 0; i < n; i++)
        put(&w, inv[i]);
    if (w.overflow)
        return 0;
    {
        uint32 sum = SV_Checksum(buf, w.pos);

        w.max = max;
        put(&w, (int)sum);
    }
    return w.pos;
}

int SV_Load(const byte *buf, int len)
{
    reader_t r;
    int x, y, i, n, coins, inv[2 * INV_SLOTS + 1];
    uint32 sum;

    if (len < 8)
        return 0;
    sum = SV_Checksum(buf, len - 4);
    r.buf = buf;
    r.pos = len - 4;
    r.len = len;
    r.error = 0;
    if ((uint32)get(&r) != sum)
        return 0;
    r.pos = 0;
    r.len = len - 4;
    {
        static const byte magic[4] = { 0x56, 0x53, 0x46, 0x4c };   /* SAVE_MAGIC, little-endian */

        if (M_Compare(buf, magic, 4) != 0)
            return 0;
    }
    if (get(&r) != SAVE_MAGIC || get(&r) != SAVE_VERSION)
        return 0;

    lf_tick = get(&r);
    lf_daytime = get(&r);
    lf_day = get(&r);
    lf_score = get(&r);
    R_SetState((uint32)get(&r));
    lf_core_tx = get(&r);
    lf_core_ty = get(&r);
    coins = get(&r);
    EC_AddCoins(coins - EC_Coins());
    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
        {
            int v = get(&r);
            tile_t *t = &lf_map[y][x];

            t->type = (byte)(v & 0xff);
            t->flags = (byte)((v >> 8) & 0xff);
            t->amount = (byte)((v >> 16) & 0xff);
            t->building = (short)get(&r);
        }
    E_Init();
    n = get(&r);
    lf_player = get(&r);
    if (n < 0 || n > MAX_ENTS)
        return 0;
    for (i = 0; i < n && !r.error; i++)
        if (get(&r))
            get_entity(&r, &lf_ents[i]);
    lf_num_ents = n;
    B_Init();
    n = get(&r);
    if (n < 0 || n > MAX_BUILDINGS)
        return 0;
    for (i = 0; i < n && !r.error; i++)
    {
        building_t *b = &lf_buildings[i];
        int k;

        b->active = get(&r);
        b->kind = get(&r);
        b->tx = get(&r);
        b->ty = get(&r);
        b->hp = get(&r);
        b->maxhp = get(&r);
        b->progress = get(&r);
        b->level = get(&r);
        b->fuel = get(&r);
        b->timer = get(&r);
        for (k = 0; k < 4; k++)
            b->stock[k] = get(&r);
        b->network = -1;
    }
    lf_num_buildings = n;
    n = get(&r);
    if (n < 0 || n > 2 * INV_SLOTS + 1)
        return 0;
    for (i = 0; i < n; i++)
        inv[i] = get(&r);
    INV_Decode(inv, n);
    if (r.error)
        return 0;
    MAP_FloodRegions();
    PW_Rebuild();
    L_Recompute();
    E_GridRebuild();
    PATH_BuildFlowField(lf_core_tx, lf_core_ty);
    return 1;
}

int SV_Slot(int slot)
{
    if (slot < 0 || slot >= NUM_SLOTS)
        return 0;
    return slot_len[slot];
}

int SV_SaveSlot(int slot)
{
    if (slot < 0 || slot >= NUM_SLOTS)
        return 0;
    slot_len[slot] = SV_Save(slots[slot], SLOT_SIZE);
    return slot_len[slot] > 0;
}

int SV_LoadSlot(int slot)
{
    if (slot < 0 || slot >= NUM_SLOTS || slot_len[slot] <= 0)
        return 0;
    return SV_Load(slots[slot], slot_len[slot]);
}
