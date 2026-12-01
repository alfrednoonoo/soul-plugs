#pragma once

#include <fancy/dsp/TruePeakLimiter.h>

#include <algorithm>
#include <cmath>

namespace fancy::dsp
{

// The output ceiling Phase 4 Wave 1 adds to Fancy DS, Delay, Exciter and Kicker: the shared
// true-peak limiter after everything else, holding the output's true peak under the ceiling.
// While it's off it's out of the path entirely, so the plugin is as it was, latency included.
// Switching it changes the latency, so it's a setting, not something to automate.
//
// Phase 6 (P6-CORE-6): `precise` is the ceiling for each plugin's DSP revision 1 on: Soul Limit's
// true-peak guard (32 taps, 8x, the aligned sample checked, a 1 ms window), aimed 0.05 dB under the
// ceiling, then a clip at the ceiling, so neither the true peak nor any sample passes it. Its
// latency is the guard's. Not precise, it's the v1.7.4 limiter, to the bit.
class OutputCeiling
{
public:
    // A ceiling at or below this is Off: the parameters show the bottom of their travel as "Off".
    static constexpr double offDb = -12.5;

    // Soul Limit's true-peak margin (LimitDsp::truePeakMarginDb).
    static constexpr double preciseMarginDb = 0.05;

    // Allocates.
    void prepare (double sampleRate)
    {
        limiter.prepare (sampleRate);
        preciseLimiter.prepare (sampleRate, preciseSettings (sampleRate));
        wasOn = wasPrecise = false;
    }

    static bool isOn (double ceilingDb) noexcept { return ceilingDb > offDb + 0.01; }

    int getLatencySamples (double ceilingDb, bool precise = false) const noexcept
    {
        if (! isOn (ceilingDb))
            return 0;

        return precise ? preciseLimiter.getLatencySamples() : limiter.getLatencySamples();
    }

    // Bypassed, the signal goes through untouched but still delayed, so the latency holds.
    void process (float* const* channels, int numChannels, int numSamples, double ceilingDb, bool bypassed, bool precise = false) noexcept
    {
        const auto on = isOn (ceilingDb);

        if (on != wasOn || precise != wasPrecise)
        {
            limiter.reset();
            preciseLimiter.reset();
            wasOn = on;
            wasPrecise = precise;
        }

        if (! on || numChannels <= 0)
            return;

        const auto ceiling = std::pow (10.0, ceilingDb / 20.0);
        const auto amount = bypassed ? 0.0 : 1.0;

        if (precise)
        {
            const auto aim = ceiling * std::pow (10.0, -preciseMarginDb / 20.0);

            for (int i = 0; i < numSamples; ++i)
            {
                auto l = (double) channels[0][i] / aim;
                auto r = numChannels > 1 ? (double) channels[1][i] / aim : l;
                preciseLimiter.process (l, r, amount);
                l *= aim;
                r *= aim;

                if (! bypassed)
                {
                    l = std::clamp (l, -ceiling, ceiling);
                    r = std::clamp (r, -ceiling, ceiling);
                }

                channels[0][i] = (float) l;

                if (numChannels > 1)
                    channels[1][i] = (float) r;
            }

            return;
        }

        for (int i = 0; i < numSamples; ++i)
        {
            auto l = (double) channels[0][i] / ceiling;
            auto r = numChannels > 1 ? (double) channels[1][i] / ceiling : l;
            limiter.process (l, r, amount);
            channels[0][i] = (float) (l * ceiling);

            if (numChannels > 1)
                channels[1][i] = (float) (r * ceiling);
        }
    }

private:
    static TruePeakLimiter::Settings preciseSettings (double sampleRate) noexcept
    {
        TruePeakLimiter::Settings settings;
        settings.window = settings.maxWindow = std::max (1, (int) std::lround (0.001 * sampleRate));
        settings.minWindow = 1;
        settings.releaseMs = 50.0;
        settings.shape = TruePeakLimiter::Shape::smooth;
        settings.truePeak = true;
        settings.alignedSamplePeak = true;
        settings.interpolatorTaps = 32;
        settings.interpolatorPhases = 7;
        return settings;
    }

    TruePeakLimiter limiter, preciseLimiter;
    bool wasOn = false, wasPrecise = false;
};

} // namespace fancy::dsp
