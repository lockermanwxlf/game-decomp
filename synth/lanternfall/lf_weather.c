/*
 * lf_weather.c - weather state machine: clear, rain, fog, storm, embers.
 * Weather changes on a timer; the scenario's bias makes some kinds likelier.
 */
#include "lf.h"

static int wx_kind, wx_intensity, wx_timer, wx_wind_ang, wx_bias, wx_flash;
static fixed wx_wind;

static const char *const wx_names[NUM_WEATHER] = { "clear", "rain", "fog", "storm", "embers" };

void W_Init(int bias)
{
    wx_kind = WX_CLEAR;
    wx_intensity = 0;
    wx_timer = 600;
    wx_wind_ang = R_Angle();
    wx_wind = FRACUNIT / 64;
    wx_bias = bias;
    wx_flash = 0;
}

int W_Kind(void)
{
    return wx_kind;
}

int W_Intensity(void)
{
    return wx_intensity;
}

int W_WindAngle(void)
{
    return wx_wind_ang;
}

fixed W_WindForce(void)
{
    return wx_wind;
}

const char *W_Name(void)
{
    return wx_names[wx_kind];
}

/* percentage of normal sight range */
int W_Visibility(void)
{
    switch (wx_kind)
    {
    case WX_FOG: return 50 - wx_intensity * 3;
    case WX_STORM: return 70;
    case WX_RAIN: return 85;
    default: return 100;
    }
}

void W_Force(int kind, int duration)
{
    if (kind < 0 || kind >= NUM_WEATHER)
        return;
    wx_kind = kind;
    wx_timer = duration;
    wx_intensity = kind == WX_CLEAR ? 0 : 5;
}

static int pick_next(void)
{
    int weights[NUM_WEATHER] = { 50, 20, 15, 8, 7 };

    if (wx_bias >= 0 && wx_bias < NUM_WEATHER)
        weights[wx_bias] += 40;
    /* storms do not follow storms */
    if (wx_kind == WX_STORM)
        weights[WX_STORM] = 0;
    return R_Weighted(weights, NUM_WEATHER);
}

static void strike_lightning(void)
{
    int x, y;

    if (!MAP_RandomFloor(&x, &y, 20))
        return;
    wx_flash = 4;
    AU_Play(SND_THUNDER, INT2FIX(x), INT2FIX(y));
    P_Explode(INT2FIX(x) + FRAC_HALF, INT2FIX(y) + FRAC_HALF, FRACUNIT * 3 / 2, 20, -1);
    L_AddSource(x, y, 12);
}

void W_Tick(void)
{
    if (--wx_timer <= 0)
    {
        wx_kind = pick_next();
        wx_timer = R_Range(400, 1400);
        wx_intensity = wx_kind == WX_CLEAR ? 0 : R_Range(2, 9);
        wx_wind_ang = (wx_wind_ang + R_Range(-200, 200)) & ANG_MASK;
    }
    /* wind gusts */
    if ((lf_tick & 63) == 0)
    {
        fixed target = (fixed)(FRACUNIT / 128) * (1 + wx_intensity * (wx_kind == WX_STORM ? 3 : 1));

        wx_wind = (wx_wind * 3 + target) / 4;
        wx_wind_ang = (wx_wind_ang + R_Range(-16, 16)) & ANG_MASK;
    }
    switch (wx_kind)
    {
    case WX_RAIN:
        PT_Rain(wx_intensity);
        break;
    case WX_STORM:
        PT_Rain(wx_intensity + 4);
        if (R_Chance(1) && R_Chance(40 + wx_intensity * 5))
            strike_lightning();
        break;
    case WX_EMBERS:
        if ((lf_tick & 15) == 0)
        {
            int x, y, px, py;

            if (MAP_RandomFloor(&x, &y, 5) && MAP_Type(x, y) == TILE_ROOTS)
                MAP_Scorch(x, y, 1);
            px = R_Range(0, MAP_W - 1);
            py = R_Range(0, MAP_H - 1);
            PT_Spawn(INT2FIX(px), INT2FIX(py), 4, 1);
        }
        break;
    default:
        break;
    }
    if (wx_flash > 0)
        wx_flash--;
}
