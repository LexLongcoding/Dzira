// The LXR-02 FX bus (FxBus.c and DSPAudio/FX/*.c): voices routed to "FX" are summed into a stereo
// FX buffer, which goes through one effect and is added to the output chosen by PAR_FX_ROUTING.
// Effects as compiled in the firmware (USE_REVERB is 0, so there is no reverb):
//   distortion (tube, fold, "RAT"), ring modulator, compressor, delay (normal / ping-pong).
// Ported line by line, keeping the 16-bit buffers, ARM saturation, float/double precision and the
// delay line's half-float (__fp16) storage, so it sounds like the hardware's FX.
#pragma once

#include "engine/FirmwareCompat.h"
#include "engine/Oscillator.h"

#include <array>
#include <vector>

namespace elixir
{
    /** Output routing values (outputNames in MenuText.h): St1 St2 L1 R1 L2 R2 FX. */
    enum Routing : uint8_t { RouteSt1, RouteSt2, RouteL1, RouteR1, RouteL2, RouteR2, RouteFx };

    class FxBus
    {
    public:
        enum Type : uint8_t { Off, Distortion, Ring, Compressor, Delay };

        FxBus();
        void prepare (float sampleRate);

        // parameters, as midiParser_ccHandler sets them
        void setType (int t);
        void setRouting (int r) { routing = (uint8_t) r; }
        void setDryWet (int itg) { dryWet = itg / 100.f; }
        void setDistortionType (int t) { dist.type = (uint8_t) t; }
        void setParameter (int idx, float value);       // P1-P4, 0..1
        void setRatio (int r);
        void setRingWave (int w) { ring.osc.waveform = (uint8_t) w; }   // phase increment not recalculated (as in the firmware)
        void setDelayType (int t) { delay.type = (uint8_t) t; }

        uint8_t getRouting() const { return routing; }

        /** FxBus_process(): fx is interleaved stereo (2n); dac1 / dac2 are interleaved stereo outputs
            (dac1 = "St1", the main output; dac2 = "St2"). routing has already been checked against
            the outputs that exist. */
        void process (const int16_t* fx, int16_t* dac1, int16_t* dac2, int n, uint8_t effectiveRouting, fw::Rng& rng) noexcept;

    private:
        void updateParameters();

        struct DistortionState
        {
            uint8_t type = 0;   // tube, fold, rat
            float drive = 1.0f, p1 = 1.0f, p2 = 0.0f, p3 = 0.0f;
            double hp1[2] {}, hp2[2] {}, hp3[2] {}, lp1[2] {}, lp2[2] {}, lp3[2] {}, slew[2] {}, lastOut[2] {};
        };

        struct RingState
        {
            Oscillator osc;
        };

        struct CompressorState
        {
            float thresh = 3.0f, attack = 0.1f, release = 300.0f, ratio = 0.0f, markupGain = 1.0f;
            double env = 0.0;
        };

        struct DelayState
        {
            uint32_t oldRead = 0, newRead = 0, write = 0;
            float fracReadNew = 0.0f, fracReadOld = 0.0f;
            float interpValue = 0.0f, interpStep = 0.0f;
            int16_t tmp[2] {}, tmp2[2] {};
            float feedback = 0.7f, range = 0.0f, delayTime = 0.0f, pendingDelayTime = 0.0f;
            uint8_t timePending = 0;
            fw::OnePole tone, tone2;
            uint8_t type = 0;   // normal, ping-pong
        };

        void processDistortion (const int16_t* fx, int16_t* out, int n, int channels) noexcept;
        void processRing (const int16_t* fx, int16_t* out, int n, int channels, fw::Rng& rng) noexcept;
        void processCompressor (const int16_t* fx, int16_t* out, int n, int channels) noexcept;
        void processDelay (const int16_t* fx, int16_t* out, int n, int channels) noexcept;
        void processPingPong (const int16_t* fx, int16_t* out, int n, int channels) noexcept;
        void delayCalcBuffer (int idx) noexcept;
        void delayCalcBufferPingPong (int idx) noexcept;
        void setDelayTime (float t) noexcept;
        float calcDelayTime (float timeCv) const noexcept;

        uint8_t type = Off, routing = RouteSt1;
        float dryWet = 0.0f;
        float parameter[4] {};
        float fs = fw::kFirmwareRate;

        DistortionState dist;
        RingState ring;
        CompressorState comp;
        DelayState delay;

        static constexpr uint32_t kBufferMask = 0x7FFF;   // FX_BUFFER_SIZE
        std::vector<uint16_t> buffer;                      // FX_BUFFER, __fp16 bit patterns
    };
}
