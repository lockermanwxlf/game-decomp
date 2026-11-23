/*
 * lf_audio.c - a tiny synthesizer. Each tick AU_Mix renders AUDIO_PER_TICK
 * samples of 8 kHz mono into lf_audio_buf: square, triangle and noise
 * voices with linear decay, scaled by distance to the player, plus a simple
 * arpeggio when music is on. Integer only, like everything else.
 */
#include "lf.h"

#define VOICES 8

short lf_audio_buf[AUDIO_PER_TICK + 1];

typedef struct {
    int sound;        /* -1 = idle */
    int phase;        /* 16.16 cycles */
    int step;         /* phase increment per sample */
    int sweep;        /* added to step per sample */
    int volume;       /* 0..256 */
    int length, pos;
    int wave;         /* 0 square, 1 triangle, 2 noise */
} voice_t;

typedef struct {
    int freq, sweep, length, wave, volume;
} sounddef_t;

static const sounddef_t sounds[NUM_SOUNDS] = {
    { 180, 0,    200,  2, 40 },   /* STEP */
    { 520, -30,  600,  0, 90 },   /* MINE */
    { 900, -80,  900,  0, 120 },  /* SHOOT */
    { 300, -20,  700,  2, 140 },  /* HIT */
    { 400, 25,   1200, 1, 100 },  /* BUILD */
    { 600, -60,  2400, 0, 160 },  /* DIE */
    { 800, 60,   800,  1, 110 },  /* PICKUP */
    { 700, 0,    3000, 0, 150 },  /* ALARM */
    { 1200, 40,  600,  1, 100 },  /* COIN */
    { 60, -1,    6000, 2, 220 },  /* THUNDER */
    { 1000, 0,   300,  0, 70 },   /* UI */
};

static voice_t voices[VOICES];
static int music_on = 1, music_pos;
static uint32 noise_state = 12345;

void AU_Init(void)
{
    int i;

    for (i = 0; i < VOICES; i++)
        voices[i].sound = -1;
    music_pos = 0;
    noise_state = 12345;
}

void AU_StopAll(void)
{
    int i;

    for (i = 0; i < VOICES; i++)
        voices[i].sound = -1;
}

void AU_Music(int on)
{
    music_on = on;
}

int AU_Active(void)
{
    int i, n = 0;

    for (i = 0; i < VOICES; i++)
        n += voices[i].sound >= 0;
    return n;
}

/* 0..256 gain from the distance between (x, y) and the player */
static int distance_gain(fixed x, fixed y)
{
    entity_t *p = E_Get(lf_player);
    fixed d;

    if (p == NULL || (x == 0 && y == 0))
        return 256;
    d = F_Sqrt(F_Mul(x - p->x, x - p->x) + F_Mul(y - p->y, y - p->y));
    if (d >= INT2FIX(16))
        return 0;
    return 256 - FIX2INT(d * 16);
}

void AU_Play(int sound, fixed x, fixed y)
{
    int i, best = 0, gain;
    const sounddef_t *s;

    if (sound < 0 || sound >= NUM_SOUNDS)
        return;
    gain = distance_gain(x, y);
    if (gain <= 0)
        return;
    /* free voice, else steal the one closest to finishing */
    for (i = 0; i < VOICES; i++)
    {
        if (voices[i].sound < 0)
        {
            best = i;
            break;
        }
        if (voices[i].length - voices[i].pos < voices[best].length - voices[best].pos)
            best = i;
    }
    s = &sounds[sound];
    voices[best].sound = sound;
    voices[best].phase = 0;
    voices[best].step = (s->freq << 16) / AUDIO_RATE;
    voices[best].sweep = s->sweep;
    voices[best].volume = s->volume * gain / 256;
    voices[best].length = s->length;
    voices[best].pos = 0;
    voices[best].wave = s->wave;
}

static int noise(void)
{
    noise_state = noise_state * 1103515245u + 12345u;
    return (int)((noise_state >> 16) & 0xff) - 128;
}

static int voice_sample(voice_t *v)
{
    int frac = (v->phase >> 8) & 0xff, s, env;

    switch (v->wave)
    {
    case 0:
        s = frac < 128 ? 100 : -100;
        break;
    case 1:
        s = frac < 128 ? frac * 2 - 128 : 383 - frac * 2;
        s = s * 100 / 128;
        break;
    default:
        s = noise() * 100 / 128;
        break;
    }
    env = v->volume * (v->length - v->pos) / v->length;
    v->phase += v->step;
    v->step += v->sweep / 8;
    if (v->step < 16)
        v->step = 16;
    if (++v->pos >= v->length)
        v->sound = -1;
    return s * env / 64;
}

static int music_sample(int i)
{
    static const int scale[8] = { 262, 294, 330, 392, 440, 392, 330, 294 };
    int note, t = music_pos + i, freq, period;

    if (!music_on || lf_gamestate != GS_PLAYING)
        return 0;
    note = (t / 1600) % 8;
    freq = scale[note] / (L_IsNight() ? 2 : 1);
    period = AUDIO_RATE / freq;
    return ((t % period) < period / 2 ? 12 : -12);
}

void AU_Mix(void)
{
    int i, k, acc;

    for (i = 0; i < AUDIO_PER_TICK; i++)
    {
        acc = music_sample(i);
        for (k = 0; k < VOICES; k++)
            if (voices[k].sound >= 0)
                acc += voice_sample(&voices[k]);
        if (acc > 32767)
            acc = 32767;
        if (acc < -32768)
            acc = -32768;
        lf_audio_buf[i] = (short)acc;
    }
    lf_audio_buf[AUDIO_PER_TICK] = 0;
    music_pos += AUDIO_PER_TICK;
}
