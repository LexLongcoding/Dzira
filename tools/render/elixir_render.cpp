// Renders tools/reference/cases.txt with Elixir's engine, for comparison with lxr_reference (the
// original firmware engine). Output: raw 16-bit stereo.
//
//   elixir_render <cases.txt> <output folder> [sample rate]
//
// Without a sample rate it runs at the firmware's 44,140 Hz and writes <case>.port.raw.
// With one, it writes <case>.port<rate>.raw, to check pitch and timing at DAW sample rates.
// Built with ELIXIR_EMULATE_X86_CASTS=1 so float->int conversions match the PC-compiled firmware.
#include "engine/RateAdapter.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace elixir;

namespace
{
    const char* const kParamNames[] =
#include "engine/tables/param_names.inc"
    ;

    int paramNumber (const std::string& name)
    {
        for (int i = 0; i < fwp::kNumSoundParams; ++i)
            if (name == kParamNames[i])
                return i;
        throw std::runtime_error ("unknown parameter " + name);
    }
}

int main (int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf (stderr, "usage: elixir_render cases.txt outdir [rate]\n");
        return 1;
    }

    const double rate = argc > 3 ? std::stod (argv[3]) : (double) fw::kFirmwareRate;
    const std::string suffix = argc > 3 ? std::string (".port") + argv[3] + ".raw" : ".port.raw";
    const double blockLen = fw::kBlockSize * rate / fw::kFirmwareRate;   // samples per firmware block
    const int preSamples = (int) std::lround (345 * blockLen);
    const int samples = (int) std::lround (1035 * blockLen);

    std::ifstream in (argv[1]);
    std::string line;
    std::vector<int16_t> left (samples), right (samples), pre (preSamples), preR (preSamples), out (2 * (size_t) samples);

    while (std::getline (in, line))
    {
        if (line.empty() || line[0] == '#' || line[0] == '\r')
            continue;

        std::istringstream ss (line);
        std::string name, tok;
        ss >> name;

        RateAdapter adapter;  // what the plugin uses: native at 44.1/44.14 kHz, resampled otherwise
        SoundEngine& engine = adapter.engine;   // starts from the init kit
        adapter.prepare (rate);

        int track = 0, velocity = 127, track2 = -1, block2 = 0, vel2 = 127;
        while (ss >> tok)
        {
            const auto eq = tok.find ('=');
            const auto key = tok.substr (0, eq);
            const auto val = tok.substr (eq + 1);
            if (key == "track") track = std::stoi (val);
            else if (key == "velocity") velocity = std::stoi (val);
            else if (key == "hit2") std::sscanf (val.c_str(), "%d:%d:%d", &track2, &block2, &vel2);
            else engine.setParam ((uint16_t) paramNumber (key), std::stoi (val));
        }

        const int split = track2 >= 0 ? (int) std::lround (block2 * blockLen) : samples;

        if (! adapter.isResampling())
        {
            engine.render16 (pre.data(), preR.data(), preSamples, true);
            engine.trigger (track, (uint8_t) velocity);
            engine.render16 (left.data(), right.data(), split, true);
            if (track2 >= 0)
            {
                engine.trigger (track2, (uint8_t) vel2);
                engine.render16 (left.data() + split, right.data() + split, samples - split, true);
            }
        }
        else
        {
            // float output through the resampler; drop its latency so the hit starts at sample 0
            const int lat = adapter.getLatencySamples();
            std::vector<float> fl ((size_t) (samples + lat)), fr ((size_t) (samples + lat)), pl ((size_t) preSamples), pr ((size_t) preSamples);
            adapter.render (pl.data(), pr.data(), preSamples);
            adapter.trigger (track, (uint8_t) velocity);
            adapter.render (fl.data(), fr.data(), split);
            if (track2 >= 0)
            {
                adapter.trigger (track2, (uint8_t) vel2);
                adapter.render (fl.data() + split, fr.data() + split, samples + lat - split);
            }
            else
            {
                adapter.render (fl.data() + split, fr.data() + split, lat);
            }
            const auto to16 = [] (float x) { return (int16_t) std::clamp ((int) std::lround (x * 32768.f), -32768, 32767); };
            for (int i = 0; i < samples; ++i)
            {
                left[(size_t) i] = to16 (fl[(size_t) (i + lat)]);
                right[(size_t) i] = to16 (fr[(size_t) (i + lat)]);
            }
        }

        for (int i = 0; i < samples; ++i)
        {
            out[2 * (size_t) i] = left[(size_t) i];
            out[2 * (size_t) i + 1] = right[(size_t) i];
        }

        std::ofstream f (std::string (argv[2]) + "/" + name + suffix, std::ios::binary);
        f.write (reinterpret_cast<const char*> (out.data()), (std::streamsize) (out.size() * sizeof (int16_t)));
        std::printf ("%s\n", name.c_str());
    }
    return 0;
}
