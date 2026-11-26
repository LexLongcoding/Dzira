// Renders the cases in tools/reference/cases.txt with Elixir's port of the Drum voice, at the
// firmware's own 44,140 Hz, for comparison with lxr_reference (the original firmware code).
//
//   elixir_render <cases.txt> <output folder> [sample rate]
//
// With a sample rate, renders at that rate instead and names files <case>.port<rate>.raw, to check
// that pitch and timing stay the same at DAW sample rates.
//
// Built with ELIXIR_EMULATE_X86_CASTS=1 so float->int conversions match the PC-compiled firmware.
#include "engine/SoundEngine.h"

#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace elixir;

namespace
{
    const std::map<std::string, DrumParam> kKeys {
        { "osc_wave", DrumParam::OscWave },       { "coarse", DrumParam::Coarse },
        { "fine", DrumParam::Fine },              { "pwm", DrumParam::Pwm },
        { "attack", DrumParam::Attack },          { "decay", DrumParam::Decay },
        { "amp_slope", DrumParam::AmpSlope },     { "pitch_decay", DrumParam::PitchDecay },
        { "pitch_slope", DrumParam::PitchSlope }, { "pitch_amount", DrumParam::PitchAmount },
        { "velo_vol", DrumParam::VeloToVolume },  { "fm_amount", DrumParam::FmAmount },
        { "fm_freq", DrumParam::FmFreq },         { "mod_wave", DrumParam::ModWave },
        { "mix_mode", DrumParam::MixMode },       { "click_wave", DrumParam::ClickWave },
        { "click_volume", DrumParam::ClickVolume }, { "click_freq", DrumParam::ClickFreq },
        { "cutoff", DrumParam::FilterCutoff },    { "reso", DrumParam::FilterReso },
        { "filter_type", DrumParam::FilterType }, { "filter_drive", DrumParam::FilterDrive },
        { "volume", DrumParam::Volume },          { "pan", DrumParam::Pan },
        { "drive", DrumParam::Drive },
    };

    void applyPairs (SoundEngine& engine, const std::string& text, int& velocity)
    {
        std::istringstream ss (text);
        std::string tok;
        while (ss >> tok)
        {
            const auto eq = tok.find ('=');
            const auto key = tok.substr (0, eq);
            const int value = std::stoi (tok.substr (eq + 1));
            if (key == "velocity")
                velocity = value;
            else if (auto it = kKeys.find (key); it != kKeys.end())
                engine.drum1.setParam (it->second, value);
            else
                throw std::runtime_error ("unknown key " + key);
        }
    }
}

int main (int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf (stderr, "usage: elixir_render cases.txt outdir\n");
        return 1;
    }

    const double rate = argc > 3 ? std::stod (argv[3]) : (double) fw::kFirmwareRate;
    const std::string suffix = argc > 3 ? std::string (".port") + argv[3] + ".raw" : ".port.raw";
    const double scale = rate / fw::kFirmwareRate;
    const int kPreSamples = (int) std::lround (345 * fw::kBlockSize * scale);   // 0.5 s settle
    const int kSamples = (int) std::lround (1035 * fw::kBlockSize * scale);     // 1.5 s after the hit

    std::ifstream in (argv[1]);
    std::string line, defaults;
    std::vector<int16_t> out (kSamples), pre (kPreSamples);

    while (std::getline (in, line))
    {
        if (line.empty() || line[0] == '#' || line[0] == '\r')
            continue;

        std::istringstream ss (line);
        std::string name;
        ss >> name;
        std::string rest;
        std::getline (ss, rest);

        if (name == "defaults") { defaults = rest; continue; }

        SoundEngine engine;
        engine.prepare (rate);
        int velocity = 127;
        applyPairs (engine, defaults, velocity);
        applyPairs (engine, rest, velocity);

        engine.renderRawDrum1 (pre.data(), kPreSamples);
        engine.triggerDrum1 ((uint8_t) velocity);
        engine.renderRawDrum1 (out.data(), kSamples);

        const std::string path = std::string (argv[2]) + "/" + name + suffix;
        std::ofstream f (path, std::ios::binary);
        f.write (reinterpret_cast<const char*> (out.data()), (std::streamsize) (out.size() * sizeof (int16_t)));
        std::printf ("%s\n", name.c_str());
    }
    return 0;
}
