/* Declarations the extracted firmware code needs from parts of the firmware that the reference
 * renderer doesn't compile (menu, sequencer, mixer globals). Defined in lxr_reference.c. */
#ifndef ELIXIR_HARNESS_STUBS_H
#define ELIXIR_HARNESS_STUBS_H

#include "Soundengine/DSPAudio/DrumVoice.h"
#include "Soundengine/DSPAudio/Snare.h"
#include "Soundengine/DSPAudio/HiHat.h"
#include "Soundengine/DSPAudio/CymbalVoice.h"
#include "Soundengine/DSPAudio/lfo.h"
#include "Soundengine/MIDI/valueShaper.h"
#include "Soundengine/DSPAudio/modulationNode.h"
#include "Soundengine/FxBus.h"
#include "Soundengine/MIDI/MidiMessages.h"
#include "Soundengine/globals.h"

#define FX_MODE_PAGE 0xEE
extern uint8_t menu_activePage;
uint8_t menu_getSubPage (void);
void menu_switchSubPage (uint8_t subPage, uint8_t a);
void seq_setMute (uint8_t voice, uint8_t mute);

extern float mixer_decimation_rate[7];
extern uint8_t mixer_audioRouting[6];
extern uint8_t activeParameters[];

#endif
