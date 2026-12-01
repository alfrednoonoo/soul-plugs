// Phase 6 for Soul FIR (docs/research/phase6/fir.md, section 6): P6-FIR-4 (EQ mode's gains only
// when the curve changes) and P6-FIR-6 (the display's levels converted once per column, no pow at
// no reduction, no key writes without a key, Gate's thresholds compared as powers), bit-exact for
// every project. LegacyFirV174Engine is SpectralEngine as released in v1.7.4.

#include "FirShared.h"
#include "LegacyFirV174Engine.h"
#include "SpectralEngine.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double rate = 48000.0;
constexpr double pi = std::numbers::pi;

// Noise with a few tones and a level that moves, so gates open and close and compressors move.
std::vector<float> programme (int numSamples, unsigned seed, float level)
{
    std::mt19937 random (seed);
    std::normal_distribution<float> gauss (0.0f, 1.0f);
    std::vector<float> samples ((size_t) numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto t = (double) i / rate;
        const auto swell = 0.5 + 0.5 * std::sin (2.0 * pi * 1.3 * t);
        const auto tones = 0.3 * std::sin (2.0 * pi * 440.0 * t) + 0.2 * std::sin (2.0 * pi * 3150.0 * t) * swell;
        const auto quiet = t > 0.6 && t < 0.7;
        samples[(size_t) i] = quiet ? 0.0f : level * (float) (swell * (double) gauss (random) * 0.3 + tones);
    }

    return samples;
}

template <typename Function>
void setCurve (fir::Shared& shared, int curve, Function&& valueAt)
{
    for (int i = 0; i < fir::curvePoints; ++i)
        shared.curves[(size_t) curve][(size_t) i].store ((float) valueAt (fir::curveHz (i)));

    shared.curveVersions[(size_t) curve].fetch_add (1);
}

void prepareShared (fir::Shared& shared)
{
    setCurve (shared, fir::eq, [] (double hz) { return hz < 1000.0 ? -3.0 : 2.0; });
    setCurve (shared, fir::sideCurve (fir::eq), [] (double hz) { return hz < 300.0 ? -12.0 : 0.0; });
    setCurve (shared, fir::gate, [] (double hz) { return hz < 1000.0 ? -30.0 : -45.0; });
    setCurve (shared, fir::sideCurve (fir::gate), [] (double) { return -40.0; });
    // High above 2 kHz, so many bins there never compress (changeDb exactly 0).
    setCurve (shared, fir::compressor, [] (double hz) { return hz < 2000.0 ? -40.0 : 0.0; });
    setCurve (shared, fir::sideCurve (fir::compressor), [] (double) { return -35.0; });

    for (auto& value : shared.profile)
        value.store (2.0e-4f);

    for (auto& value : shared.sideProfile)
        value.store (1.0e-4f);

    shared.hasProfile.store (true);
    shared.hasSideProfile.store (true);
    shared.profileVersion.fetch_add (1);
}

// Half-way through, the curves change (and the view turns to the side), so cached gains must
// follow.
void changeCurves (fir::Shared& shared)
{
    setCurve (shared, fir::eq, [] (double hz) { return 6.0 * std::sin (std::log2 (hz)); });
    setCurve (shared, fir::sideCurve (fir::eq), [] (double hz) { return hz > 5000.0 ? 4.0 : -1.0; });
    setCurve (shared, fir::gate, [] (double) { return -38.0; });
    setCurve (shared, fir::compressor, [] (double hz) { return hz < 500.0 ? 0.0 : -30.0; });
    shared.viewSide.store (true);
}

struct Render
{
    std::vector<float> left, right;
    std::vector<float> reduction; // every block's display columns, one after the other
};

struct Case
{
    int size;
    bool lowLatency, convolve, midSide;
    int mode, numChannels;
    int key; // 0 none, 1 always, 2 on and off by block
    bool listen;
};

template <typename Engine, typename Settings>
Render run (const Case& c, fir::Shared& shared, Settings settings, int blockSize)
{
    constexpr int numSamples = 72000;
    const auto left = programme (numSamples, 1, 0.3f), right = programme (numSamples, 2, 0.15f), key = programme (numSamples, 3, 0.5f);

    prepareShared (shared);
    Engine engine ({ c.size, c.lowLatency, c.convolve, c.midSide }, rate, shared);

    settings.mode = c.mode;
    settings.compSlope = 0.75;
    settings.compRatio = 4.0;
    settings.resDepthDb = 9.0;
    settings.resLowHz = 300.0;
    settings.resHighHz = 6000.0; // bins outside take no reduction: pow skipped
    settings.sidechain = c.key != 0;
    settings.listen = c.listen;
    settings.source = c.mode == fir::subtract ? fir::bothSources : fir::learnedSource;

    Render out { std::vector<float> ((size_t) numSamples), std::vector<float> ((size_t) numSamples), {} };
    auto changed = false;

    for (int position = 0, block = 0; position < numSamples; position += blockSize, ++block)
    {
        if (! changed && position >= numSamples / 2)
        {
            changeCurves (shared);
            changed = true;
        }

        const auto count = std::min (blockSize, numSamples - position);
        const auto keyed = c.key == 1 || (c.key == 2 && (position / 9000) % 2 == 1);
        const auto* keyData = keyed ? key.data() + position : nullptr;

        engine.process (left.data() + position, right.data() + position, keyData, keyData,
                        out.left.data() + position, out.right.data() + position, c.numChannels, count, settings, true);

        for (const auto& column : shared.reduction)
            out.reduction.push_back (column.load());
    }

    return out;
}
} // namespace

TEST_CASE ("FIR P6: every project renders as v1.7.4, to the bit, display included", "[fir][p6]")
{
    const auto c = GENERATE (Case { 2048, false, false, false, fir::eq, 2, 0, false },
                             Case { 4096, false, false, true, fir::eq, 2, 0, false },        // Mid/Side: two cached curves
                             Case { 1024, true, false, false, fir::eq, 1, 0, false },        // mono, low latency
                             Case { 2048, true, false, false, fir::gate, 2, 0, false },
                             Case { 2048, false, false, true, fir::gate, 2, 2, true },       // Mid/Side, key on and off, Listen
                             Case { 4096, false, false, false, fir::gate, 1, 1, false },      // mono, key
                             Case { 8192, true, false, false, fir::gate, 2, 0, false },       // staged, low latency
                             Case { 1024, false, false, false, fir::compressor, 2, 1, false },
                             Case { 4096, false, false, false, fir::compressor, 2, 2, false }, // key on and off
                             Case { 4096, false, false, true, fir::resonance, 2, 0, false },
                             Case { 2048, false, false, false, fir::resonance, 1, 0, true },
                             Case { 8192, false, false, false, fir::subtract, 2, 0, false },   // staged
                             Case { 2048, false, false, false, fir::subtract, 2, 2, false },   // key on and off
                             Case { 2048, false, false, true, fir::subtract, 2, 0, false },
                             Case { 16384, true, false, true, fir::eq, 2, 1, false },          // staged, low latency, Mid/Side
                             Case { 2048, false, true, false, fir::eq, 2, 0, false });         // Convolve L/R

    const auto blockSize = GENERATE (64, 1000);

    INFO ("size " << c.size << ", low latency " << c.lowLatency << ", convolve " << c.convolve << ", Mid/Side " << c.midSide
                  << ", mode " << c.mode << ", channels " << c.numChannels << ", key " << c.key << ", listen " << c.listen
                  << ", block " << blockSize);

    fir::Shared sharedNow, sharedOld;

    const auto now = run<fir::SpectralEngine> (c, sharedNow, fir::FrameSettings {}, blockSize);
    const auto old = run<fir::legacyV174::SpectralEngine> (c, sharedOld, fir::legacyV174::FrameSettings {}, blockSize);

    REQUIRE (now.left == old.left);
    REQUIRE (now.right == old.right);
    REQUIRE (now.reduction == old.reduction);

    // The case did something: the output isn't silent.
    auto peak = 0.0f;

    for (const auto sample : now.left)
        peak = std::max (peak, std::abs (sample));

    CHECK (peak > 0.01f);
}

TEST_CASE ("FIR P6-FIR-6: Gate's power thresholds decide as the dB compare does", "[fir][p6]")
{
    std::mt19937 random (23);
    std::uniform_real_distribution<float> thresholds (-120.0f, 10.0f);
    std::vector<float> list { -std::numeric_limits<float>::infinity(), -200.0f, -199.99f, -100.0f, -60.0f, -45.0f,
                              -38.0f, -30.0f, 0.0f, 6.0f };

    for (int i = 0; i < 1000; ++i)
        list.push_back (thresholds (random));

    // 2 / window sum for Hann frames of 1024 to 16384, and others.
    for (const auto scale : { 2.0 / 512.0, 2.0 / 2048.0, 2.0 / 8192.0, 1.0, 0.37, 3.0e-5 })
    {
        for (const auto thresholdDb : list)
        {
            INFO ("scale " << scale << ", threshold " << thresholdDb);
            const auto at = fir::SpectralEngine::smallestLoudestAt (thresholdDb, scale);
            REQUIRE (at >= 0.0f);

            std::vector<float> powers { 0.0f, 1.0e-30f, 1.0e-12f, 1.0e-6f, 0.001f, 1.0f, 1000.0f, 1.0e30f,
                                        std::numeric_limits<float>::infinity() };
            auto below = at, above = at;

            for (int k = 0; k < 8; ++k)
            {
                powers.push_back (below);
                powers.push_back (above);
                below = std::nextafter (below, 0.0f);
                above = std::nextafter (above, std::numeric_limits<float>::infinity());
            }

            for (const auto power : powers)
            {
                INFO ("power " << power);
                const auto byDb = (double) fir::SpectralEngine::levelDbOf (power, scale) >= (double) thresholdDb;
                REQUIRE ((power >= at) == byDb);
            }
        }
    }

    // A threshold no power reaches.
    REQUIRE (std::isnan (fir::SpectralEngine::smallestLoudestAt (std::numeric_limits<float>::quiet_NaN(), 1.0)));
}

// CPU before and after, in the same run: v1.7.4's engine against today's, stereo, at 4096 (the
// default size), 48 kHz, 128-sample blocks.
TEST_CASE ("fir p6 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, runs = 5, numSamples = (int) (4.0 * rate);
    static const auto left = programme (numSamples, 1, 0.3f), right = programme (numSamples, 2, 0.15f);

    const auto measure = [] <typename Engine, typename Settings> (int mode, Settings settings)
    {
        std::vector<double> results;

        for (int r = 0; r < runs; ++r)
        {
            fir::Shared shared;
            prepareShared (shared);
            Engine engine ({ 4096, false, false, false }, rate, shared);
            settings.mode = mode;

            std::vector<float> outLeft ((size_t) numSamples), outRight ((size_t) numSamples);
            std::chrono::duration<double> spent {};

            for (int start = 0; start + blockSize <= numSamples; start += blockSize)
            {
                const auto begin = std::chrono::steady_clock::now();
                engine.process (left.data() + start, right.data() + start, nullptr, nullptr,
                                outLeft.data() + start, outRight.data() + start, 2, blockSize, settings, true);
                spent += std::chrono::steady_clock::now() - begin;
            }

            results.push_back (100.0 * spent.count() / ((double) numSamples / rate));
        }

        std::sort (results.begin(), results.end());
        return results[(size_t) runs / 2];
    };

    const struct
    {
        const char* name;
        int mode;
    } modes[] { { "EQ", fir::eq }, { "Gate", fir::gate }, { "Compressor", fir::compressor }, { "Subtract", fir::subtract }, { "Resonance", fir::resonance } };

    for (const auto& m : modes)
    {
        const auto old = measure.template operator()<fir::legacyV174::SpectralEngine> (m.mode, fir::legacyV174::FrameSettings {});
        const auto now = measure.template operator()<fir::SpectralEngine> (m.mode, fir::FrameSettings {});

        std::printf ("fir p6 cpu (median of 5, 48 kHz, 128 samples, stereo, 4096), %s: v1.7.4 %.3f %%; today %.3f %% (%+.0f %%)\n",
                     m.name, old, now, 100.0 * (now / old - 1.0));
    }

    SUCCEED();
}
