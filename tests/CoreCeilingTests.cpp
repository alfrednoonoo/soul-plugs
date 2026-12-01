// Phase 6, P6-CORE-6 (docs/research/phase6/core.md): fancy::dsp::OutputCeiling's precise mode,
// each plugin's ceiling from its DSP revision 1 on, holds Soul Limit's true-peak bound on the
// dense test mix (Limit's own test, `Limit: true peak stays under Ceiling + 0.1 dB`), by the same
// independent 8x meter; not precise, it's the v1.7.4 ceiling to the bit.

#include <fancy/dsp/OutputCeiling.h>
#include <fancy/dsp/TruePeakLimiter.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double pi = std::numbers::pi;

double toDb (double gain) { return 20.0 * std::log10 (std::max (gain, 1.0e-12)); }

// An independent reference: 8x windowed-sinc interpolation, 64 taps per phase (as LimitTests.cpp).
double referenceTruePeak (const std::vector<float>& x)
{
    constexpr int factor = 8, taps = 64, half = taps / 2;
    std::vector<std::vector<double>> kernel (factor, std::vector<double> (taps));

    for (int phase = 0; phase < factor; ++phase)
    {
        for (int tap = 0; tap < taps; ++tap)
        {
            const auto t = (double) (tap - half + 1) - (double) phase / factor;
            const auto sinc = std::abs (t) < 1.0e-12 ? 1.0 : std::sin (pi * t) / (pi * t);
            const auto window = 0.42 + 0.5 * std::cos (pi * t / half) + 0.08 * std::cos (2.0 * pi * t / half);
            kernel[(size_t) phase][(size_t) tap] = sinc * window;
        }
    }

    auto peak = 0.0;

    for (int n = taps; n < (int) x.size(); ++n)
    {
        for (int phase = 0; phase < factor; ++phase)
        {
            auto sum = 0.0;

            for (int tap = 0; tap < taps; ++tap)
                sum += kernel[(size_t) phase][(size_t) tap] * (double) x[(size_t) (n - taps + 1 + tap)];

            peak = std::max (peak, std::abs (sum));
        }
    }

    return peak;
}

// Limit's dense test mix (noise rolled off above about 10 kHz, three tones), scaled by `gain`.
std::vector<float> denseMix (int numSamples, double rate, double gain, bool right)
{
    std::mt19937 random (7);
    std::normal_distribution<double> noise (0.0, 0.1);
    double state[2] {};
    std::vector<float> x ((size_t) numSamples);
    const auto coefficient = 1.0 - std::exp (-2.0 * pi * 10000.0 / rate);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto t = (double) i / rate;
        const auto white = noise (random) * ((i / 2205) % 3 == 0 ? 1.0 : 0.3);
        state[0] += (white - state[0]) * coefficient;
        state[1] += (state[0] - state[1]) * coefficient;

        const auto value = 0.2 * std::sin (2.0 * pi * 55.0 * t) + 0.15 * std::sin (2.0 * pi * 1250.0 * t)
                         + 0.1 * std::sin (2.0 * pi * 7300.0 * t) + 2.0 * state[1];
        x[(size_t) i] = (float) (gain * (right ? -0.8 * value : value));
    }

    return x;
}

struct Rendered
{
    std::vector<float> left, right;
    int latency = 0;
};

Rendered throughCeiling (double rate, double gain, double ceilingDb, bool precise, bool useLimiterDirectly = false)
{
    const auto numSamples = (int) (2.0 * rate);
    Rendered out { denseMix (numSamples, rate, gain, false), denseMix (numSamples, rate, gain, true), 0 };

    if (useLimiterDirectly)
    {
        // v1.7.4's ceiling, as it was written: the default limiter at the ceiling's scale.
        fancy::dsp::TruePeakLimiter limiter;
        limiter.prepare (rate);
        const auto ceiling = std::pow (10.0, ceilingDb / 20.0);

        for (int i = 0; i < numSamples; ++i)
        {
            auto l = (double) out.left[(size_t) i] / ceiling;
            auto r = (double) out.right[(size_t) i] / ceiling;
            limiter.process (l, r, 1.0);
            out.left[(size_t) i] = (float) (l * ceiling);
            out.right[(size_t) i] = (float) (r * ceiling);
        }

        out.latency = limiter.getLatencySamples();
        return out;
    }

    fancy::dsp::OutputCeiling ceiling;
    ceiling.prepare (rate);

    for (int start = 0; start < numSamples; start += 256)
    {
        float* channels[] { out.left.data() + start, out.right.data() + start };
        ceiling.process (channels, 2, std::min (256, numSamples - start), ceilingDb, false, precise);
    }

    out.latency = ceiling.getLatencySamples (ceilingDb, precise);
    return out;
}
} // namespace

TEST_CASE ("OutputCeiling P6-CORE-6: not precise, it's the v1.7.4 ceiling to the bit", "[core][p6]")
{
    const auto a = throughCeiling (48000.0, 2.0, -1.0, false);
    const auto b = throughCeiling (48000.0, 2.0, -1.0, false, true);

    REQUIRE (a.left == b.left);
    REQUIRE (a.right == b.right);
    CHECK (a.latency == b.latency);
}

TEST_CASE ("OutputCeiling P6-CORE-6: precise, the dense mix's true peak stays under Ceiling + 0.1 dB", "[core][p6]")
{
    const auto rate = GENERATE (44100.0, 48000.0, 96000.0);
    const auto overDb = GENERATE (3.0, 12.0);
    INFO (rate << " Hz, " << overDb << " dB over");

    // The mix peaks near 0.9 of full scale; this lifts it about overDb above the -1 dB ceiling.
    const auto gain = std::pow (10.0, (overDb - 1.0) / 20.0) / 0.9;

    const auto now = throughCeiling (rate, gain, -1.0, true);
    const auto old = throughCeiling (rate, gain, -1.0, false);

    const auto peakNow = toDb (std::max (referenceTruePeak (now.left), referenceTruePeak (now.right)));
    const auto peakOld = toDb (std::max (referenceTruePeak (old.left), referenceTruePeak (old.right)));

    auto samplePeak = 0.0;

    for (const auto* channel : { &now.left, &now.right })
        for (const auto value : *channel)
            samplePeak = std::max (samplePeak, (double) std::abs (value));

    std::printf ("OutputCeiling at -1 dBTP, %.0f Hz, %.0f dB over: v1.7.4 %.3f dBTP (latency %d), precise %.3f dBTP (latency %d)\n",
                 rate, overDb, peakOld, old.latency, peakNow, now.latency);

    CAPTURE (peakOld, peakNow, samplePeak);
    CHECK (peakNow <= -1.0 + 0.1);
    CHECK (samplePeak <= std::pow (10.0, -1.0 / 20.0) + 1.0e-6);
}
