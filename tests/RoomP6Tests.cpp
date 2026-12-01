// Phase 6 for Soul Room (docs/research/phase6/room.md, section 6): P6-ROOM-1 (a NaN or infinite
// input or key sample reads as silence), P6-ROOM-2 (floors without the library call), P6-ROOM-3
// (whole-sample reads when settled; each knot's sine reused) and P6-ROOM-4's Ducking and gate
// parts (Ducking's log10 only where it matters, the gate's threshold compared as a level),
// bit-exact for finite input. LegacyRoomV174Dsp is RoomDsp as released in v1.7.4.

#include "LegacyRoomV174Dsp.h"
#include "RoomDsp.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>
#include <vector>

namespace
{
constexpr double rate = 48000.0;

LegacyRoomV174Dsp::Targets toLegacy (const RoomDsp::Targets& n)
{
    LegacyRoomV174Dsp::Targets o;
    o.predelayMs = n.predelayMs; o.size = n.size; o.decay = n.decay; o.diffusion = n.diffusion; o.mod = n.mod;
    o.width = n.width; o.damping = n.damping; o.lowCutHz = n.lowCutHz; o.highCutHz = n.highCutHz; o.freeze = n.freeze;
    o.ducking = n.ducking; o.quality = n.quality; o.erGain = n.erGain; o.monoSum = n.monoSum; o.wetGain = n.wetGain;
    o.dryGain = n.dryGain; o.outputGain = n.outputGain; o.bypass = n.bypass; o.modRate = n.modRate;
    o.eqLowHz = n.eqLowHz; o.eqLowDb = n.eqLowDb; o.eqMidHz = n.eqMidHz; o.eqMidDb = n.eqMidDb; o.eqMidQ = n.eqMidQ;
    o.eqHighHz = n.eqHighHz; o.eqHighDb = n.eqHighDb; o.gate = n.gate; o.gateThresholdDb = n.gateThresholdDb;
    o.gateHoldMs = n.gateHoldMs; o.gateDecayMs = n.gateDecayMs; o.autoGain = n.autoGain; o.lowDecay = n.lowDecay;
    o.attackMs = n.attackMs; o.duckSidechain = n.duckSidechain; o.listenDucking = n.listenDucking;
    o.shimmer = n.shimmer; o.shimmerRatio = n.shimmerRatio;
    return o;
}

RoomDsp::Targets variantTargets (int variant, int step)
{
    RoomDsp::Targets t;
    t.dryGain = 0.5;
    t.quality = step % 3;
    t.mod = 0.4;
    t.size = step % 2 == 0 ? 0.55 : 0.8;          // settled most of the time, moving after each step
    t.predelayMs = step % 3 == 0 ? 12.0 : 40.0;
    t.modRate = step % 4 < 2 ? 1.0 : 2.5;

    switch (variant)
    {
        case 1: t.ducking = 0.6; t.gate = true; t.gateThresholdDb = step % 2 == 0 ? -30.0 : -20.0; break;
        case 2: t.ducking = 0.8; t.duckSidechain = true; t.listenDucking = step == 5; break;
        case 3: t.freeze = step >= 4 && step < 7; t.lowDecay = 2.0; t.attackMs = 150.0; break;
        case 4: t.shimmer = 0.5; t.eqMidDb = 3.0; t.autoGain = true; break;
        case 5: t.gate = true; t.gateThresholdDb = -41.3 + 2.71 * step; t.gateHoldMs = 10.0; t.gateDecayMs = 5.0; break;
        default: break;
    }

    return t;
}

// Noise bursts with silences between (so Ducking and the gate open and close), stereo, and a
// key that differs. Bad samples (NaN, infinities) where `bad`, else zeros there.
struct Input
{
    std::vector<float> left, right, keyLeft, keyRight;
};

Input makeInput (int numSamples, bool bad)
{
    std::mt19937 random (31);
    std::uniform_real_distribution<float> noise (-0.7f, 0.7f);
    Input in { std::vector<float> ((size_t) numSamples), std::vector<float> ((size_t) numSamples),
               std::vector<float> ((size_t) numSamples), std::vector<float> ((size_t) numSamples) };

    for (int i = 0; i < numSamples; ++i)
    {
        const auto on = (i / 9000) % 3 != 2;
        const auto keyOn = (i / 5000) % 2 == 0;
        in.left[(size_t) i] = on ? noise (random) : 0.0f;
        in.right[(size_t) i] = on ? 0.7f * noise (random) : 0.0f;
        in.keyLeft[(size_t) i] = keyOn ? noise (random) : 0.0f;
        in.keyRight[(size_t) i] = keyOn ? 0.5f * noise (random) : 0.0f;
    }

    const auto nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();

    for (const auto i : { 2000, 20000, 20001 })
    {
        in.left[(size_t) i] = bad ? (i == 2000 ? nan : inf) : 0.0f;
        in.keyLeft[(size_t) i] = bad ? (i == 20001 ? -inf : nan) : 0.0f;
    }

    return in;
}

template <typename Dsp, typename Targets, typename Convert>
std::vector<float> render (int variant, const Input& in, Convert&& convert)
{
    Dsp dsp;
    dsp.prepare (rate);
    dsp.snapToTargets (convert (variantTargets (variant, 0)));

    const auto numSamples = (int) in.left.size();
    auto left = in.left, right = in.right;
    std::mt19937 random (5);
    std::uniform_int_distribution<int> sizes (1, 600);

    for (int start = 0, step = 0; start < numSamples;)
    {
        if (start >= (step + 1) * 12000)
        {
            ++step;
            dsp.setTargets (convert (variantTargets (variant, step)));
        }

        const auto count = std::min (sizes (random), numSamples - start);
        float* channels[] { left.data() + start, right.data() + start };
        const float* key[] { in.keyLeft.data() + start, in.keyRight.data() + start };
        dsp.process (channels, 2, count, key, 2);
        start += count;
    }

    left.insert (left.end(), right.begin(), right.end());
    return left;
}
} // namespace

TEST_CASE ("Room P6: every project renders as v1.7.4, to the bit", "[room][p6]")
{
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5);
    INFO ("variant " << variant);

    const auto input = makeInput (96000, false);
    const auto now = render<RoomDsp, RoomDsp::Targets> (variant, input, [] (const RoomDsp::Targets& t) { return t; });
    const auto old = render<LegacyRoomV174Dsp, LegacyRoomV174Dsp::Targets> (variant, input, toLegacy);

    REQUIRE (now == old);
}

TEST_CASE ("Room P6-ROOM-1: a NaN or infinity on the input or key renders as a zero would", "[room][p6]")
{
    const auto variant = GENERATE (0, 2, 3);
    INFO ("variant " << variant);

    const auto identity = [] (const RoomDsp::Targets& t) { return t; };
    const auto withBad = render<RoomDsp, RoomDsp::Targets> (variant, makeInput (72000, true), identity);
    const auto withZero = render<RoomDsp, RoomDsp::Targets> (variant, makeInput (72000, false), identity);

    for (const auto sample : withBad)
        REQUIRE (std::isfinite (sample));

    REQUIRE (withBad == withZero);
}

TEST_CASE ("Room P6-ROOM-4: the gate's level threshold decides as the dB compare does", "[room][p6]")
{
    const auto overDb = [] (double level, double thresholdDb)
    { return 20.0 * std::log10 (std::max (level, 1.0e-9)) > thresholdDb; };

    std::mt19937 random (11);
    std::uniform_real_distribution<double> thresholds (-100.0, 0.0);
    std::vector<double> list { -std::numeric_limits<double>::infinity(), -180.0, -179.999, -100.0, -60.0, -30.0,
                               -20.0, -6.0, 0.0, 6.0 };

    for (int i = 0; i < 2000; ++i)
        list.push_back (thresholds (random));

    for (const auto thresholdDb : list)
    {
        INFO ("threshold " << thresholdDb);
        const auto at = RoomDsp::smallestLevelOver (thresholdDb);
        REQUIRE (at >= 0.0);

        // The levels around the edge, a few doubles each way, and some far from it.
        std::vector<double> levels { 0.0, 1.0e-12, 1.0e-9, 1.0e-6, 0.001, 0.5, 1.0, 4.0 };
        auto below = at, above = at;

        for (int k = 0; k < 8; ++k)
        {
            levels.push_back (below);
            levels.push_back (above);
            below = std::nextafter (below, 0.0);
            above = std::nextafter (above, 10.0);
        }

        for (const auto level : levels)
        {
            INFO ("level " << level);
            REQUIRE ((level >= at) == overDb (level, thresholdDb));
        }
    }

    // A threshold no level is over: nothing opens the gate, as before.
    REQUIRE (std::isnan (RoomDsp::smallestLevelOver (std::numeric_limits<double>::infinity())));
}

TEST_CASE ("room p6 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, runs = 5;
    const auto numSamples = (int) (4.0 * rate);

    std::mt19937 random (3);
    std::uniform_real_distribution<float> noise (-0.5f, 0.5f);
    std::vector<float> input ((size_t) numSamples * 2);

    for (auto& x : input)
        x = noise (random);

    const auto measure = [&] <typename Dsp, typename Targets> (const Targets& targets)
    {
        std::vector<double> results;

        for (int r = 0; r < runs; ++r)
        {
            Dsp dsp;
            dsp.prepare (rate);
            dsp.snapToTargets (targets);
            auto data = input;
            std::chrono::duration<double> spent {};

            for (int start = 0; start + blockSize <= numSamples; start += blockSize)
            {
                float* channels[] { data.data() + start, data.data() + numSamples + start };
                const auto begin = std::chrono::steady_clock::now();
                dsp.setTargets (targets);
                dsp.process (channels, 2, blockSize);
                spent += std::chrono::steady_clock::now() - begin;
            }

            results.push_back (100.0 * spent.count() / ((double) numSamples / rate));
        }

        std::sort (results.begin(), results.end());
        return results[(size_t) runs / 2];
    };

    for (const auto quality : { (int) RoomDsp::eco, (int) RoomDsp::normal, (int) RoomDsp::high })
    {
        RoomDsp::Targets t;
        t.quality = quality;
        t.ducking = 0.5;
        t.gate = true;

        const auto old = measure.template operator()<LegacyRoomV174Dsp> (toLegacy (t));
        const auto now = measure.template operator()<RoomDsp> (t);

        std::printf ("room p6 cpu (median of 5, 48 kHz, 128 samples, stereo, Ducking 50 %%, gate on), quality %d: v1.7.4 %.3f %%; today %.3f %% (%+.0f %%)\n",
                     quality, old, now, 100.0 * (now / old - 1.0));
    }

    SUCCEED();
}
