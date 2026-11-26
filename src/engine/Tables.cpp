#include "engine/Tables.h"

namespace elixir::tables
{
    const int16_t sine[kSineSize + 1] =
#include "tables/sine_table.inc"
    ;

    const int16_t saw[kWaveBands][kWaveSize] =
#include "tables/saw_table.inc"
    ;

    const int16_t rec[kWaveBands][kWaveSize] =
#include "tables/rec_table.inc"
    ;

    const int16_t tri[kWaveBands][kWaveSize] =
#include "tables/tri_table.inc"
    ;

    const uint8_t transientRaw[kNumTransients][kTransientLength] =
#include "tables/transient_data.inc"
    ;

    const float midiNoteFrequencies[128] =
#include "tables/midi_note_frequencies.inc"
    ;
}
