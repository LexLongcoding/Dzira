/* Reference renderer: runs the ORIGINAL LXR-02 firmware sound engine (all six voices, LFOs,
 * velocity modulation and the firmware's own parameter handler, compiled for the PC with GCC)
 * through the test cases in cases.txt, and writes raw 16-bit stereo for compare.py.
 *
 *   lxr_reference <cases.txt> <output folder>
 *
 * The firmware code is GPL-3.0-only, Copyright (C) 2012-2026 Erica Synths. This harness is part
 * of Elixir (GPL-3.0). block() follows mixer_calcNextSampleBlock() from mixer.c. */
#include "harness_stubs.h"
#include "Soundengine/MIDI/ParameterArray.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- globals and functions from firmware files that aren't compiled here ---- */
RNG_HandleTypeDef hrng;
uint8_t activeParameters[NUM_PARAMS];
uint8_t menu_activePage = 0;
uint8_t menu_getSubPage (void) { return 0; }
void menu_switchSubPage (uint8_t s, uint8_t a) { (void) s; (void) a; }
void seq_setMute (uint8_t v, uint8_t m) { (void) v; (void) m; }
uint16_t seq_getBpm (void) { return 120; }
float mixer_decimation_rate[7];
uint8_t mixer_audioRouting[6];
FxBus fxBus;
void FxBus_prepareFxChange (void) {}
void FxBus_updateParameter (void) {}
void FxBus_setParameter (uint8_t i, float v) { (void) i; (void) v; }
void Compressor_setRatio (Compressor* c, uint8_t r) { (void) c; (void) r; }
void Ringmod_setWave (Ringmod* r, uint8_t w) { (void) r; (void) w; }
float adc_getFaderVolume (uint8_t voice) { (void) voice; return 1.0f; }
void midiParser_ccHandler (MidiMsg msg, uint8_t updateOriginalValue, uint8_t isFloatModulator, float v);

static uint32_t rngState;   /* same generator as Elixir's fw::Rng */
uint32_t GetRngValue (void)
{
    rngState ^= rngState << 13;
    rngState ^= rngState >> 17;
    rngState ^= rngState << 5;
    return rngState;
}

/* Copied verbatim from MidiParser.c. */
#define SEMITONE_UP 1.0594630943592952645618252949463f
float midiParser_calcDetune (uint8_t value)
{
    float frac = (value / 127.f - 0.5f);
    float cent = 1;
    if (cent >= 0)
        cent += frac * (SEMITONE_UP - 1);
    else
        cent += frac * (SEMITONE_UP - 1);
    return cent;
}

/* ---- tables generated from the firmware by tools/extract_firmware_tables.py ---- */
static const char* kParamNames[] =
#include "../../src/engine/tables/param_names.inc"
;
static const uint16_t kModTargetParams[] =
#include "../../src/engine/tables/mod_target_params.inc"
;
static const uint8_t kInitKit[] =
#include "../../src/engine/tables/init_kit.inc"
;

static Lfo* lfoOf (int v)
{
    return v < 3 ? &voiceArray[v].lfo : v == 3 ? &snareVoice.lfo : v == 4 ? &cymbalVoice.lfo : &hatVoice.lfo;
}

/* Set a parameter as a knob/kit load does: through the firmware's own midiParser_ccHandler(). */
static void setParam (int par, int value)
{
    activeParameters[par] = (uint8_t) value;

    if (par >= PAR_VEL_DEST_1 && par <= PAR_VEL_DEST_6)
    {
        modNode_setDestination (&velocityModulators[par - PAR_VEL_DEST_1], kModTargetParams[value]);
        return;
    }
    if (par >= PAR_TARGET_LFO1 && par <= PAR_TARGET_LFO6)
    {
        modNode_setDestination (&lfoOf (par - PAR_TARGET_LFO1)->modTarget, kModTargetParams[value]);
        return;
    }

    MidiMsg msg;
    memset (&msg, 0, sizeof msg);
    if (par < 127) { msg.status = MIDI_CC; msg.data1 = (uint8_t) (par + 1); }
    else if (par >= 128) { msg.status = MIDI_CC2; msg.data1 = (uint8_t) (par - 128); }
    else return;
    msg.data2 = (uint8_t) value;
    midiParser_ccHandler (msg, 1, 0, 0.f);
}

static int paramNumber (const char* name)
{
    for (int i = 0; i < END_OF_SOUND_PARAMETERS; ++i)
        if (! strcmp (kParamNames[i], name)) return i;
    fprintf (stderr, "unknown parameter %s\n", name);
    exit (1);
}

/* ---- the mixer ---- */
static float decimationCnt[6];
static int16_t voiceSamples[6];

static void decimate (int v, int16_t* buf)   /* mixer_decimateBlock() */
{
    const float phaseInc = mixer_decimation_rate[v] * mixer_decimation_rate[6];
    for (int i = 0; i < OUTPUT_DMA_SIZE; i++)
    {
        decimationCnt[v] += phaseInc;
        if (decimationCnt[v] >= 1.f)
        {
            decimationCnt[v] -= 1.f;
            voiceSamples[v] = buf[i];
        }
        buf[i] = voiceSamples[v];
    }
}

static void block (int16_t* out)   /* mixer_calcNextSampleBlock(): interleaved L/R */
{
    modNode_resetTargets();
    modNode_reassignVeloMod();

    for (int v = 0; v < 6; ++v)
        lfo_dispatchNextValue (lfoOf (v));

    SVF_recalcFreq (&voiceArray[0].filter);
    SVF_recalcFreq (&voiceArray[1].filter);
    SVF_recalcFreq (&voiceArray[2].filter);
    SVF_recalcFreq (&snareVoice.filter);
    SVF_recalcFreq (&cymbalVoice.filter);
    SVF_recalcFreq (&hatVoice.filter);

    calcDrumVoiceAsync (0);
    calcDrumVoiceAsync (1);
    calcDrumVoiceAsync (2);
    Snare_calcAsync();
    Cymbal_calcAsync();
    HiHat_calcAsync();

    memset (out, 0, sizeof (int16_t) * OUTPUT_DMA_SIZE * 2);
    for (int v = 0; v < 6; ++v)
    {
        int16_t buf[OUTPUT_DMA_SIZE];
        float pl, pr;
        if (v < 3)       { calcDrumVoiceSyncBlock (v, buf, OUTPUT_DMA_SIZE); pl = voiceArray[v].triggeredPanL; pr = voiceArray[v].triggeredPanR; }
        else if (v == 3) { Snare_calcSyncBlock (buf, OUTPUT_DMA_SIZE); pl = snareVoice.triggeredPanL; pr = snareVoice.triggeredPanR; }
        else if (v == 4) { Cymbal_calcSyncBlock (buf, OUTPUT_DMA_SIZE); pl = cymbalVoice.triggeredPanL; pr = cymbalVoice.triggeredPanR; }
        else             { HiHat_calcSyncBlock (buf, OUTPUT_DMA_SIZE); pl = hatVoice.triggeredPanL; pr = hatVoice.triggeredPanR; }

        decimate (v, buf);

        for (int i = 0; i < OUTPUT_DMA_SIZE; ++i)
        {
            uint32_t y = *(uint32_t*) &out[2 * i];
            uint32_t x = __PKHBT ((uint16_t) (int16_t) (buf[i] * pl), (uint16_t) (int16_t) (buf[i] * pr), 16);
            *(uint32_t*) &out[2 * i] = __QADD16 (x, y);
        }
    }
}

static void triggerTrack (int track, int vel)   /* voiceControl_noteOn() */
{
    if (track < 3)       Drum_trigger ((uint8_t) track, (uint8_t) vel, 60);
    else if (track == 3) Snare_trigger ((uint8_t) vel, 60);
    else if (track == 4) Cymbal_trigger ((uint8_t) vel, 60);
    else                 HiHat_trigger ((uint8_t) vel, (uint8_t) (track - 5), 60);
}

enum { PRE_BLOCKS = 345, BLOCKS = 1035 };   /* 0.5 s settle, then 1.5 s after the hit */

int main (int argc, char** argv)
{
    if (argc < 3) { fprintf (stderr, "usage: lxr_reference cases.txt outdir\n"); return 1; }
    FILE* in = fopen (argv[1], "r");
    if (! in) { perror (argv[1]); return 1; }

    char line[4096];
    while (fgets (line, sizeof line, in))
    {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        char* name = strtok (line, " \t\r\n");
        if (! name) continue;

        /* power-up state (these live in zeroed memory on the hardware) */
        memset (voiceArray, 0, sizeof voiceArray);
        memset (&snareVoice, 0, sizeof snareVoice);
        memset (&cymbalVoice, 0, sizeof cymbalVoice);
        memset (&hatVoice, 0, sizeof hatVoice);
        memset (velocityModulators, 0, sizeof velocityModulators);
        memset (activeParameters, 0, sizeof activeParameters);
        memset (decimationCnt, 0, sizeof decimationCnt);
        memset (voiceSamples, 0, sizeof voiceSamples);
        rngState = 0x12345678u;

        parameterArray_init();
        for (int i = 0; i < 6; ++i) modNode_init (&velocityModulators[i]);
        initDrumVoice();
        Snare_init();
        HiHat_init();
        Cymbal_init();
        for (int i = 0; i < 7; ++i) mixer_decimation_rate[i] = 1.f;

        for (int par = 1; par < END_OF_SOUND_PARAMETERS; ++par)
            setParam (par, kInitKit[par]);

        int track = 0, velocity = 127, track2 = -1, block2 = 0, vel2 = 127;
        for (char* tok = strtok (NULL, " \t\r\n"); tok; tok = strtok (NULL, " \t\r\n"))
        {
            char* eq = strchr (tok, '=');
            if (! eq) { fprintf (stderr, "bad token %s\n", tok); return 1; }
            *eq = 0;
            const char* val = eq + 1;
            if (! strcmp (tok, "track")) track = atoi (val);
            else if (! strcmp (tok, "velocity")) velocity = atoi (val);
            else if (! strcmp (tok, "hit2")) sscanf (val, "%d:%d:%d", &track2, &block2, &vel2);
            else setParam (paramNumber (tok), atoi (val));
        }

        int16_t out[OUTPUT_DMA_SIZE * 2];
        for (int b = 0; b < PRE_BLOCKS; ++b) block (out);

        char path[1024];
        snprintf (path, sizeof path, "%s/%s.ref.raw", argv[2], name);
        FILE* f = fopen (path, "wb");
        if (! f) { perror (path); return 1; }

        triggerTrack (track, velocity);
        for (int b = 0; b < BLOCKS; ++b)
        {
            if (track2 >= 0 && b == block2) triggerTrack (track2, vel2);
            block (out);
            fwrite (out, sizeof (int16_t), OUTPUT_DMA_SIZE * 2, f);
        }
        fclose (f);
        printf ("%s\n", name);
    }
    fclose (in);
    return 0;
}
