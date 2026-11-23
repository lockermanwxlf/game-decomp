/*
 * lf_particle.c - cosmetic particles (dust, sparks, rain). They use the
 * shared RNG, so even cosmetic effects are part of the deterministic run.
 */
#include "lf.h"

#define MAX_PARTICLES 256

typedef struct {
    fixed x, y, vx, vy;
    int life;
    int color;
    int kind;     /* 0 free, 1 dust, 2 spark, 3 chip, 4 ember, 5 rain */
} particle_t;

static particle_t parts[MAX_PARTICLES];
static int next_part;

void PT_Init(void)
{
    M_Set(parts, 0, sizeof parts);
    next_part = 0;
}

/* ring buffer: when full the oldest particle is replaced */
static particle_t *alloc_part(void)
{
    particle_t *p = &parts[next_part];

    next_part = (next_part + 1) % MAX_PARTICLES;
    return p;
}

void PT_Spawn(fixed x, fixed y, int kind, int count)
{
    static const int colors[6] = { 0, 0x0a, 0x9f, 0x29, 0xfc, 0x5c };

    if (kind < 1 || kind > 5)
        return;
    while (count-- > 0)
    {
        particle_t *p = alloc_part();
        int ang = R_Angle();
        fixed speed = R_Fixed() / 12;

        p->x = x;
        p->y = y;
        p->vx = F_Mul(F_Cos(ang), speed);
        p->vy = F_Mul(F_Sin(ang), speed);
        if (kind == 4)
            p->vy = -FRACUNIT / 40;
        p->life = R_Range(8, 20) + (kind == 4 ? 40 : 0);
        p->color = colors[kind];
        p->kind = kind;
    }
}

void PT_Burst(fixed x, fixed y, int color, int count, fixed speed)
{
    int i;

    for (i = 0; i < count; i++)
    {
        particle_t *p = alloc_part();
        int ang = i * ANG_COUNT / (count ? count : 1) + R_Range(-20, 20);

        p->x = x;
        p->y = y;
        p->vx = F_Mul(F_Cos(ang), speed);
        p->vy = F_Mul(F_Sin(ang), speed);
        p->life = R_Range(10, 25);
        p->color = color;
        p->kind = 2;
    }
}

/* rain streaks over the visible part of the map */
void PT_Rain(int intensity)
{
    int i;

    for (i = 0; i < intensity / 2 + 1; i++)
    {
        particle_t *p = alloc_part();

        p->x = INT2FIX(lf_cam_x / TILE_PX) + R_Range(0, INT2FIX(SCREEN_W / TILE_PX));
        p->y = INT2FIX(lf_cam_y / TILE_PX) + R_Range(0, INT2FIX(VIEW_H / TILE_PX)) - FRACUNIT * 2;
        p->vx = F_Mul(F_Cos(W_WindAngle()), W_WindForce() * 4);
        p->vy = FRACUNIT / 4;
        p->life = 10;
        p->color = 0x5b;
        p->kind = 5;
    }
}

void PT_Tick(void)
{
    int i;

    for (i = 0; i < MAX_PARTICLES; i++)
    {
        particle_t *p = &parts[i];

        if (p->kind == 0)
            continue;
        if (--p->life <= 0)
        {
            p->kind = 0;
            continue;
        }
        p->x += p->vx;
        p->y += p->vy;
        if (p->kind == 1 || p->kind == 3)
            p->vy += FRACUNIT / 256;           /* gravity for debris */
        if (p->kind == 2)
        {
            p->vx = p->vx * 7 / 8;
            p->vy = p->vy * 7 / 8;
        }
    }
}

void PT_Draw(void)
{
    int i, sx, sy;

    for (i = 0; i < MAX_PARTICLES; i++)
    {
        particle_t *p = &parts[i];

        if (p->kind == 0 || !RD_WorldToScreen(p->x, p->y, &sx, &sy))
            continue;
        if (sy >= VIEW_H)
            continue;
        if (p->kind == 5)
            RD_VLine(sx, sy, LF_MIN(VIEW_H - 1, sy + 3), (byte)p->color);
        else
            RD_Pixel(sx, sy, (byte)((p->color & 0xf0) | LF_MIN(15, (p->color & 15) * p->life / 10)));
    }
}

int PT_Count(void)
{
    int i, n = 0;

    for (i = 0; i < MAX_PARTICLES; i++)
        n += parts[i].kind != 0;
    return n;
}
