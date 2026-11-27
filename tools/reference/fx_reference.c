/* FX bus reference: the LXR-02 firmware's own FxBus.c and DSPAudio/FX/*.c compiled for the PC,
 * fed a fixed integer test signal for each case in fxcases.txt. Output per case: <name>_fx_ref.raw,
 * interleaved int16 [dac1 L, dac1 R, dac2 L, dac2 R] per sample. Build: tools/reference/build_fx.sh
 * Usage: fx_reference fxcases.txt outdir
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Soundengine/FxBus.h"

#define BLOCK 64
#define BLOCKS 1500

/* test signal: integer only, identical in fx_render.cpp */
static uint32_t lcg = 12345u;
static int16_t nextNoise(void) { lcg = lcg * 1664525u + 1013904223u; return (int16_t)(lcg >> 16); }
static void makeInput(int block, int16_t *fx)
{
    for (int i = 0; i < BLOCK; i++)
    {
        const int t = block * BLOCK + i;
        const int tri = ((t * 37) % 2000) - 1000;          /* ~22 Hz-ish triangle-saw */
        const int sq = ((t / 50) & 1) ? 6000 : -6000;      /* 441 Hz square */
        const int burst = (t % 11025) < 2000 ? nextNoise() / 2 : 0;
        int l = tri * 14 + sq + burst;
        int r = tri * 10 - sq + burst / 2;
        if (l > 32767) l = 32767; if (l < -32768) l = -32768;
        if (r > 32767) r = 32767; if (r < -32768) r = -32768;
        fx[2 * i] = (int16_t) l;
        fx[2 * i + 1] = (int16_t) r;
    }
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: fx_reference cases outdir\n"); return 1; }
    FILE *cf = fopen(argv[1], "r");
    char line[512];
    int count = 0;
    while (fgets(line, sizeof line, cf))
    {
        char name[64];
        int type, dist, ratio, wave, dtype, routing, drywet, p[4], changeBlock, newP1;
        if (line[0] == '#' || sscanf(line, "%63s %d %d %d %d %d %d %d %d %d %d %d %d %d", name, &type, &dist, &ratio, &wave,
                                      &dtype, &routing, &drywet, &p[0], &p[1], &p[2], &p[3], &changeBlock, &newP1) != 14)
            continue;

        memset(&fxBus, 0, sizeof fxBus);
        memset(FX_BUFFER, 0, sizeof(__fp16) * (FX_BUFFER_SIZE + 1));
        FxBus_init();
        lcg = 12345u;

        /* the order midiParser_ccHandler would see them in a kit */
        fxBus.fxType = type; FxBus_updateParameter();
        fxBus.audioRouting = routing;
        fxBus.dryWet = drywet / 100.f;
        fxBus.distortion.distortionType = dist;
        FxBus_setParameter(0, p[0] / 127.f);
        FxBus_setParameter(1, p[1] / 127.f);
        FxBus_setParameter(2, p[2] / 127.f);
        FxBus_setParameter(3, p[3] / 127.f);
        Compressor_setRatio(&fxBus.compressor, ratio);
        Ringmod_setWave(&fxBus.ringmod, wave);
        fxBus.delay.delayType = dtype;

        char path[512];
        snprintf(path, sizeof path, "%s/%s_fx_ref.raw", argv[2], name);
        FILE *out = fopen(path, "wb");
        for (int b = 0; b < BLOCKS; b++)
        {
            if (changeBlock > 0 && b == changeBlock)
                FxBus_setParameter(0, newP1 / 127.f);
            int16_t fx[BLOCK * 2], out1[BLOCK * 2], out2[BLOCK * 2];
            memset(out1, 0, sizeof out1);
            memset(out2, 0, sizeof out2);
            makeInput(b, fx);
            /* mixer.c: FxBus_process(fxBusData, output (dac2: outL/outR), output2 (dac1: outL2/outR2)) */
            FxBus_process(fx, &out2[0], &out2[1], &out1[0], &out1[1], BLOCK);
            for (int i = 0; i < BLOCK; i++)
            {
                int16_t frame[4] = { out1[2 * i], out1[2 * i + 1], out2[2 * i], out2[2 * i + 1] };
                fwrite(frame, sizeof(int16_t), 4, out);
            }
        }
        fclose(out);
        count++;
    }
    fclose(cf);
    printf("rendered %d fx cases\n", count);
    return 0;
}
