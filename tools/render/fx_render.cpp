// FX bus port renderer: the same cases and test signal as tools/reference/fx_reference.c, through
// Elixir's FxBus. Output per case: <name>_fx_port.raw (int16 dac1 L/R, dac2 L/R per sample).
// Usage: elixir_fxrender fxcases.txt outdir
#include "engine/FxBus.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

using namespace elixir;

static constexpr int kBlock = 64, kBlocks = 1500;
static uint32_t lcg = 12345u;
static int16_t nextNoise() { lcg = lcg * 1664525u + 1013904223u; return (int16_t) (lcg >> 16); }

static void makeInput (int block, int16_t* fx)
{
    for (int i = 0; i < kBlock; ++i)
    {
        const int t = block * kBlock + i;
        const int tri = ((t * 37) % 2000) - 1000;
        const int sq = ((t / 50) & 1) ? 6000 : -6000;
        const int burst = (t % 11025) < 2000 ? nextNoise() / 2 : 0;
        int l = tri * 14 + sq + burst;
        int r = tri * 10 - sq + burst / 2;
        l = std::clamp (l, -32768, 32767);
        r = std::clamp (r, -32768, 32767);
        fx[2 * i] = (int16_t) l;
        fx[2 * i + 1] = (int16_t) r;
    }
}

int main (int argc, char** argv)
{
    if (argc < 3) { std::fprintf (stderr, "usage: elixir_fxrender cases outdir\n"); return 1; }
    std::ifstream cases (argv[1]);
    std::string line;
    int count = 0;
    while (std::getline (cases, line))
    {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ss (line);
        std::string name;
        int type, dist, ratio, wave, dtype, routing, drywet, p[4], changeBlock, newP1;
        if (! (ss >> name >> type >> dist >> ratio >> wave >> dtype >> routing >> drywet >> p[0] >> p[1] >> p[2] >> p[3] >> changeBlock >> newP1))
            continue;

        auto fx = std::make_unique<FxBus>();
        fx->prepare (fw::kFirmwareRate);
        fw::Rng rng;
        lcg = 12345u;

        fx->setType (type);
        fx->setRouting (routing);
        fx->setDryWet (drywet);
        fx->setDistortionType (dist);
        for (int i = 0; i < 4; ++i)
            fx->setParameter (i, p[i] / 127.f);
        fx->setRatio (ratio);
        fx->setRingWave (wave);
        fx->setDelayType (dtype);

        std::FILE* out = std::fopen ((std::string (argv[2]) + "/" + name + "_fx_port.raw").c_str(), "wb");
        for (int b = 0; b < kBlocks; ++b)
        {
            if (changeBlock > 0 && b == changeBlock)
                fx->setParameter (0, newP1 / 127.f);
            int16_t in[kBlock * 2], d1[kBlock * 2] {}, d2[kBlock * 2] {};
            makeInput (b, in);
            fx->process (in, d1, d2, kBlock, (uint8_t) routing, rng);
            for (int i = 0; i < kBlock; ++i)
            {
                const int16_t frame[4] = { d1[2 * i], d1[2 * i + 1], d2[2 * i], d2[2 * i + 1] };
                std::fwrite (frame, sizeof (int16_t), 4, out);
            }
        }
        std::fclose (out);
        ++count;
    }
    std::printf ("rendered %d fx cases\n", count);
    return 0;
}
