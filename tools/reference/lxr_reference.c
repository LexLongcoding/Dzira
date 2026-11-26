/* Reference renderer: runs the ORIGINAL LXR-02 firmware Drum voice code (compiled for the PC with
 * GCC) through the test cases in cases.txt and writes raw 16-bit output for compare.py.
 *
 *   lxr_reference <cases.txt> <output folder>
 *
 * The firmware code is GPL-3.0-only, Copyright (C) 2012-2026 Erica Synths. This harness is part of
 * Elixir (GPL-3.0). The parameter mappings below are copied from midiParser_ccHandler(). */
#include "Soundengine/DSPAudio/DrumVoice.h"
#include "Soundengine/DSPAudio/modulationNode.h"
#include "Soundengine/MIDI/valueShaper.h"
#include "Soundengine/globals.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- stubs for firmware functions the Drum voice calls but that aren't part of the sound ---- */
RNG_HandleTypeDef hrng;
ModulationNode velocityModulators[6];
void lfo_retrigger (uint8_t voice) { (void) voice; }
void lfo_init (Lfo* lfo) { (void) lfo; }
void modNode_updateValue (ModulationNode* vm, float val) { (void) vm; (void) val; }
float adc_getFaderVolume (uint8_t voice) { (void) voice; return 1.0f; }

static uint32_t rngState;   /* same generator as Elixir's fw::Rng */
uint32_t GetRngValue (void)
{
    rngState ^= rngState << 13;
    rngState ^= rngState >> 17;
    rngState ^= rngState << 5;
    return rngState;
}

/* Copied verbatim from MidiParser.c (the rest of that file isn't needed). */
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

/* ---- parameters ---- */
static int velocity;

static void setParam (const char* key, int v)
{
    DrumVoice* d = &voiceArray[0];
    const uint8_t itg = (uint8_t) v;
    const float flt = itg / 127.f;

    if (! strcmp (key, "osc_wave"))          d->osc.waveform = itg;
    else if (! strcmp (key, "coarse"))       { d->osc.midiFreq &= 0x00ff; d->osc.midiFreq |= itg << 8; osc_recalcFreq (&d->osc); }
    else if (! strcmp (key, "fine"))         { d->osc.midiFreq &= 0xff00; d->osc.midiFreq |= itg; osc_recalcFreq (&d->osc); }
    else if (! strcmp (key, "pwm"))          d->pwm = flt;
    else if (! strcmp (key, "attack"))       slopeEg2_setAttack (&d->oscVolEg, itg, AMP_EG_SYNC);
    else if (! strcmp (key, "decay"))        slopeEg2_setDecay (&d->oscVolEg, itg, AMP_EG_SYNC);
    else if (! strcmp (key, "amp_slope"))    slopeEg2_setSlope (&d->oscVolEg, itg);
    else if (! strcmp (key, "pitch_decay"))  DecayEg_setDecay (&d->oscPitchEg, itg);
    else if (! strcmp (key, "pitch_slope"))  DecayEg_setSlope (&d->oscPitchEg, itg);
    else if (! strcmp (key, "pitch_amount")) { const float val = itg / 127.f; d->egPitchModAmount = val * val * PITCH_AMOUNT_FACTOR; }
    else if (! strcmp (key, "velo_vol"))     d->volumeMod = itg != 0;
    else if (! strcmp (key, "fm_amount"))    d->fmModAmount = flt;
    else if (! strcmp (key, "fm_freq"))      { d->modOsc.midiFreq &= 0x00ff; d->modOsc.midiFreq |= itg << 8; osc_recalcFreq (&d->modOsc); }
    else if (! strcmp (key, "mod_wave"))     d->modOsc.waveform = itg;
    else if (! strcmp (key, "mix_mode"))     d->mixOscs = itg != 0;
    else if (! strcmp (key, "click_wave"))   transient_setWaveform (&d->transGen, itg);
    else if (! strcmp (key, "click_volume")) d->transGen.volume = flt;
    else if (! strcmp (key, "click_freq"))   d->transGen.pitch = 1.f + ((itg / 33.9f) - 0.75f);
    else if (! strcmp (key, "cutoff"))       SVF_directSetFilterValue (&d->filter, valueShaperF2F (flt, FILTER_SHAPER));
    else if (! strcmp (key, "reso"))         SVF_setReso (&d->filter, flt);
    else if (! strcmp (key, "filter_type"))  d->filterType = itg + 1;
    else if (! strcmp (key, "filter_drive")) SVF_setDrive (&d->filter, flt);
    else if (! strcmp (key, "volume"))       d->vol = flt;
    else if (! strcmp (key, "pan"))          setPan (0, itg);
    else if (! strcmp (key, "drive"))        setDistortionShape (&d->distortion, flt);
    else if (! strcmp (key, "velocity"))     velocity = v;
    else { fprintf (stderr, "unknown key %s\n", key); exit (1); }
}

static void applyPairs (char* s)
{
    for (char* tok = strtok (s, " \t\r\n"); tok; tok = strtok (NULL, " \t\r\n"))
    {
        char* eq = strchr (tok, '=');
        if (! eq) { fprintf (stderr, "bad token %s\n", tok); exit (1); }
        *eq = 0;
        setParam (tok, atoi (eq + 1));
    }
}

enum { PRE_BLOCKS = 345, BLOCKS = 1035 };   /* 0.5 s settle, then 1.5 s after the hit */

int main (int argc, char** argv)
{
    if (argc < 3) { fprintf (stderr, "usage: lxr_reference cases.txt outdir\n"); return 1; }

    FILE* in = fopen (argv[1], "r");
    if (! in) { perror (argv[1]); return 1; }

    char line[2048], defaults[2048] = "";
    while (fgets (line, sizeof line, in))
    {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;

        char name[128];
        int consumed = 0;
        if (sscanf (line, "%127s%n", name, &consumed) != 1) continue;

        if (! strcmp (name, "defaults")) { strcpy (defaults, line + consumed); continue; }

        /* fresh voice, as after power-up (voiceArray lives in zeroed memory) */
        memset (voiceArray, 0, sizeof voiceArray);
        rngState = 0x12345678u;
        initDrumVoice();

        char tmp[2048];
        strcpy (tmp, defaults); applyPairs (tmp);
        strcpy (tmp, line + consumed); applyPairs (tmp);

        int16_t buf[OUTPUT_DMA_SIZE];
        for (int b = 0; b < PRE_BLOCKS; ++b)
        {
            calcDrumVoiceAsync (0);
            calcDrumVoiceSyncBlock (0, buf, OUTPUT_DMA_SIZE);
        }

        Drum_trigger (0, (uint8_t) velocity, 60);

        char path[1024];
        snprintf (path, sizeof path, "%s/%s.ref.raw", argv[2], name);
        FILE* out = fopen (path, "wb");
        if (! out) { perror (path); return 1; }

        for (int b = 0; b < BLOCKS; ++b)
        {
            calcDrumVoiceAsync (0);
            calcDrumVoiceSyncBlock (0, buf, OUTPUT_DMA_SIZE);
            fwrite (buf, sizeof (int16_t), OUTPUT_DMA_SIZE, out);
        }
        fclose (out);
        printf ("%s\n", name);
    }
    fclose (in);
    return 0;
}
