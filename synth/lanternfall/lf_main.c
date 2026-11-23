/*
 * lf_main.c - command line driver. Runs one scenario headless and, with
 * --hash, writes the oracle stream: per tick "T tick state", "F tick frame"
 * and "A tick audio" lines (hex FNV-1a hashes).
 *
 *   lanternfall --scenario N [--hash FILE] [--ticks T]
 *   lanternfall --list
 */
#include <stdio.h>
#include "lf.h"

static int usage(void)
{
    fprintf(stderr, "usage: lanternfall --scenario N [--hash FILE] [--ticks T] | --list\n");
    return 2;
}

int main(int argc, char **argv)
{
    int i, scenario = -1, ticks = -1, t, playing = 0;
    const char *hash_path = NULL;
    FILE *out = NULL;
    const scenario_t *sc;

    for (i = 1; i < argc; i++)
    {
        if (S_CaseCmp(argv[i], "--list") == 0)
        {
            for (t = 0; t < VM_NumScripts(); t++)
                printf("script %d: %d bytes, hash %08x\n", t, S_Len(VM_Source(t)), S_Hash(VM_Source(t)));
            for (t = 0; t < RP_NumScenarios(); t++)
                printf("%d seed=%d difficulty=%d style=%d script=%d ticks=%d\n", t, RP_Scenario(t)->seed,
                       RP_Scenario(t)->difficulty, RP_Scenario(t)->map_style, RP_Scenario(t)->script,
                       RP_Scenario(t)->max_ticks);
            return 0;
        }
        if (S_Cmp(argv[i], "--scenario") == 0 && i + 1 < argc)
            S_ToInt(argv[++i], &scenario);
        else if (S_Cmp(argv[i], "--ticks") == 0 && i + 1 < argc)
            S_ToInt(argv[++i], &ticks);
        else if (S_Cmp(argv[i], "--hash") == 0 && i + 1 < argc)
            hash_path = argv[++i];
        else
            return usage();
    }
    if (scenario < 0 || scenario >= RP_NumScenarios())
        return usage();
    if (hash_path != NULL && (out = fopen(hash_path, "w")) == NULL)
    {
        perror(hash_path);
        return 1;
    }

    sc = RP_Scenario(scenario);
    if (ticks < 0)
        ticks = sc->max_ticks;
    G_Init(sc);
    RP_Begin(scenario);
    for (t = 0; t < ticks; t++)
    {
        lf_prev_input = lf_input;
        RP_Input(&lf_input);
        G_Ticker();
        RD_Frame();
        if (out != NULL)
        {
            fprintf(out, "T %d %08x\n", lf_tick, H_State());
            fprintf(out, "F %d %08x\n", lf_tick, H_Frame());
            fprintf(out, "A %d %08x\n", lf_tick, H_Audio());
        }
        playing += G_Running();
    }
    printf("scenario %d: %d ticks (%d playing), day %d, state %s, score %d, kills %d, built %d, techs %d, checks %d, state hash %08x\n",
           scenario, lf_tick, playing, lf_day + 1, G_StateName(), lf_score, ST_Get(STAT_KILLS), ST_Get(STAT_BUILT),
           RS_Count(), CK_Failures(), H_State());
    if (out != NULL)
        fclose(out);
    return 0;
}
