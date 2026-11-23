/*
 * lf_fx.c - screen shake and full-screen flashes (explosions, lightning,
 * damage to the player). Purely visual, but deterministic like the rest.
 */
#include "lf.h"

static int shake_strength, shake_ticks;
static int flash_color, flash_ticks, flash_total;

void FX_Init(void)
{
    shake_strength = shake_ticks = 0;
    flash_color = flash_ticks = flash_total = 0;
}

void FX_Shake(int strength, int ticks)
{
    if (strength > shake_strength || shake_ticks == 0)
        shake_strength = strength;
    if (ticks > shake_ticks)
        shake_ticks = ticks;
}

void FX_Flash(int color, int ticks)
{
    flash_color = color;
    flash_ticks = ticks;
    flash_total = ticks;
}

void FX_Tick(void)
{
    if (shake_ticks > 0 && --shake_ticks == 0)
        shake_strength = 0;
    if (flash_ticks > 0)
        flash_ticks--;
}

int FX_Active(void)
{
    return shake_ticks > 0 || flash_ticks > 0;
}

/* jitter the camera; the offset fades out over the shake */
void FX_ApplyCamera(int *cx, int *cy)
{
    int amp;

    if (shake_ticks <= 0)
        return;
    amp = shake_strength * shake_ticks / (shake_ticks + 4);
    *cx += (R_Noise2(lf_tick, 1, 77) % (2 * amp + 1)) - amp;
    *cy += (R_Noise2(lf_tick, 2, 77) % (2 * amp + 1)) - amp;
}

/* every other pixel row of the view takes the flash colour, fading out */
void FX_Draw(void)
{
    int y, step;

    if (flash_ticks <= 0 || flash_total <= 0)
        return;
    step = 1 + (flash_total - flash_ticks) * 4 / flash_total;
    for (y = 0; y < VIEW_H; y += step + 1)
        RD_HLine(0, SCREEN_W - 1, y, (byte)flash_color);
}
