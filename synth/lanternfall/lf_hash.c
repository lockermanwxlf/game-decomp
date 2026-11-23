/*
 * lf_hash.c - the behavioural oracle. FNV-1a over the game state (field by
 * field, so struct padding never matters), the framebuffer plus palette, and
 * the tick's audio samples. lf_main.c prints one line per hash per tick.
 */
#include "lf.h"

void H_Begin(uint32 *h)
{
    *h = 2166136261u;
}

void H_Bytes(uint32 *h, const void *p, int n)
{
    const byte *b = p;

    while (n-- > 0)
    {
        *h ^= *b++;
        *h *= 16777619u;
    }
}

void H_Int(uint32 *h, int v)
{
    byte b[4];

    b[0] = (byte)v;
    b[1] = (byte)(v >> 8);
    b[2] = (byte)(v >> 16);
    b[3] = (byte)(v >> 24);
    H_Bytes(h, b, 4);
}

uint32 H_Entity(const entity_t *e)
{
    uint32 h;
    int i;

    H_Begin(&h);
    H_Int(&h, e->kind);
    H_Int(&h, e->flags);
    H_Int(&h, e->x);
    H_Int(&h, e->y);
    H_Int(&h, e->vx);
    H_Int(&h, e->vy);
    H_Int(&h, e->angle);
    H_Int(&h, e->health);
    H_Int(&h, e->state);
    H_Int(&h, e->timer);
    H_Int(&h, e->target);
    H_Int(&h, e->goal_x);
    H_Int(&h, e->goal_y);
    H_Int(&h, e->team);
    H_Int(&h, e->carry_item);
    H_Int(&h, e->carry_count);
    H_Int(&h, e->cooldown);
    H_Int(&h, e->path_len);
    H_Int(&h, e->path_pos);
    for (i = 0; i < e->path_len && i < MAX_PATH; i++)
        H_Int(&h, e->path[i]);
    for (i = 0; i < 4; i++)
        H_Int(&h, e->param[i]);
    return h;
}

uint32 H_Building(const building_t *b)
{
    uint32 h;
    int i;

    H_Begin(&h);
    H_Int(&h, b->kind);
    H_Int(&h, b->tx);
    H_Int(&h, b->ty);
    H_Int(&h, b->hp);
    H_Int(&h, b->maxhp);
    H_Int(&h, b->progress);
    H_Int(&h, b->level);
    H_Int(&h, b->powered);
    H_Int(&h, b->fuel);
    H_Int(&h, b->timer);
    H_Int(&h, b->network);
    for (i = 0; i < 4; i++)
        H_Int(&h, b->stock[i]);
    return h;
}

uint32 H_State(void)
{
    uint32 h;
    int x, y, i;

    H_Begin(&h);
    H_Int(&h, lf_tick);
    H_Int(&h, lf_gamestate);
    H_Int(&h, lf_daytime);
    H_Int(&h, lf_day);
    H_Int(&h, lf_score);
    H_Int(&h, (int)R_State());
    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
        {
            const tile_t *t = &lf_map[y][x];

            H_Int(&h, (int)((uint32)t->type | ((uint32)t->flags << 8) | ((uint32)t->light << 16) | ((uint32)t->amount << 24)));
            H_Int(&h, t->building);
        }
    for (i = 0; i < lf_num_ents; i++)
        if (lf_ents[i].flags & EF_ACTIVE)
        {
            H_Int(&h, i);
            H_Int(&h, (int)H_Entity(&lf_ents[i]));
        }
    for (i = 0; i < lf_num_buildings; i++)
        if (lf_buildings[i].active)
        {
            H_Int(&h, i);
            H_Int(&h, (int)H_Building(&lf_buildings[i]));
        }
    for (i = 0; i < INV_SLOTS; i++)
    {
        H_Int(&h, lf_inventory[i].item);
        H_Int(&h, lf_inventory[i].count);
    }
    H_Int(&h, lf_inv_selected);
    H_Int(&h, EC_Coins());
    for (i = IT_ORE; i < NUM_ITEMS; i++)
        H_Int(&h, EC_Price(i));
    H_Int(&h, W_Kind());
    H_Int(&h, W_Intensity());
    H_Int(&h, W_WindAngle());
    H_Int(&h, W_WindForce());
    H_Int(&h, EV_Pending());
    for (i = 0; i < Q_Count(); i++)
        H_Int(&h, Q_Progress(i));
    for (i = 0; i < NUM_STATS; i++)
        H_Int(&h, ST_Get(i));
    for (i = 0; i < 4; i++)
        H_Int(&h, VM_Var(i));
    H_Int(&h, PT_Count());
    H_Int(&h, PW_TotalSupply());
    H_Int(&h, L_LitPercent());
    H_Int(&h, RS_Points());
    H_Int(&h, JOB_Count(JOB_NONE));
    H_Int(&h, T_Wetness());
    H_Int(&h, (int)CK_Signature());
    H_Int(&h, LOG_Count());
    return h;
}

uint32 H_Frame(void)
{
    uint32 h;

    H_Begin(&h);
    H_Bytes(&h, lf_screen, sizeof lf_screen);
    H_Bytes(&h, lf_palette, sizeof lf_palette);
    H_Int(&h, lf_cam_x);
    H_Int(&h, lf_cam_y);
    return h;
}

uint32 H_Audio(void)
{
    uint32 h;
    int i;

    H_Begin(&h);
    for (i = 0; i < AUDIO_PER_TICK; i++)
        H_Int(&h, lf_audio_buf[i]);
    return h;
}
