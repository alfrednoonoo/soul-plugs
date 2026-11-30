// Phase 6 for Soul Comp (docs/research/phase6/comp.md, section 6): P6-COMP-1 to 3, bit-exact
// speed-ups, and revision 1's P6-COMP-5 (feedback detection before make-up and Character) and
// P6-CORE-8 (the detector's cuts rest while off). LegacyCompV174Dsp is CompDsp as released in
// v1.7.4. The switch-on bound comes from a Python model of the cut (max step ratio 1.000 from
// rest, 1.13 for the old running state, at 12, 24 and 48 dB/oct).
#include "CompDsp.h"
#include "LegacyCompV174Dsp.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double pi = std::numbers::pi;
constexpr double rate = 48000.0;

struct Stereo
{
    std::vector<float> left, right;
    explicit Stereo (int numSamples) : left ((size_t) numSamples, 0.0f), right ((size_t) numSamples, 0.0f) {}
    int size() const { return (int) left.size(); }
};

Stereo programme (int numSamples, unsigned seed)
{
    std::mt19937 random (seed);
    std::uniform_real_distribution<double> noise (-1.0, 1.0);
    Stereo signal (numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto envelope = 0.05 + 0.9 * std::pow (0.5 + 0.5 * std::sin (2.0 * pi * 3.0 * i / rate), 4.0);
        const auto tone = std::sin (2.0 * pi * 220.0 * i / rate) + 0.3 * std::sin (2.0 * pi * 3300.0 * i / rate);

        signal.left[(size_t) i] = (float) (envelope * (0.7 * tone + 0.2 * noise (random)));
        signal.right[(size_t) i] = (float) (envelope * (0.5 * tone + 0.3 * noise (random)));
    }

    return signal;
}

// Settings that reach every path: each variant on v1.7.4's engine and today's.
template <typename Targets>
void configure (Targets& t, int oversampling, int variant)
{
    t.thresholdDb = -24.0;
    t.ratio = 4.0;
    t.kneeDb = 3.0;
    t.attackMs = 5.0;
    t.releaseMs = 120.0;
    t.oversampling = oversampling;
    t.wetGain = 0.8;
    t.dryGain = 0.3;

    switch (variant)
    {
        case 1: t.highpassHz = 150.0; t.lowpassHz = 6000.0; break;
        case 2: t.classic = true; t.autoRelease = true; t.weirdKnee = true; t.detector = 1; break;
        case 3: t.feedback = true; t.linkChannels = false; t.preCompMs = 3.0; t.autoMakeup = true; t.character = 1; break;
        case 4: t.detector = 3; t.limitOutput = true; t.minimumPhase = true; t.linkChannels = false; break;
        case 5: t.autoMakeup = true; t.linearRelease = true; t.attack90 = true; t.detector = 6; t.rmsMs = 30.0; break;
        case 6: t.character = 2; t.characterPost = false; t.driveDb = 12.0; t.detector = 7; break;
        case 7: t.upward = true; t.optical = true; t.holdMs = 20.0; t.rangeDb = 9.0; t.detector = 5; t.autoMakeup = true; break;
        case 8:
            t.autoThreshold = true;
            t.eq[0].gainDb = -6.0;
            t.eq[1].gainDb = 6.0;
            t.eq[1].frequencyHz = 2500.0;
            t.eq[2].gainDb = 4.0;
            t.highpassHz = 80.0;
            t.lowpassHz = 9000.0;
            t.detector = 2;
            break;
        case 9:
            t.eqTypes[3] = 2; t.eq[3].gainDb = 5.0;
            t.eqTypes[4] = 1; t.eq[4].gainDb = -4.0;
            t.eqTypes[5] = 3; t.eq[5].gainDb = 3.0;
            t.highpassHz = 120.0; t.highPassSlope = 2;
            t.lowpassHz = 7000.0; t.lowPassSlope = 1;
            t.linkMode = 1;
            break;
        case 10: t.linkMode = 2; t.feedback = true; t.autoMakeup = true; t.character = 1; t.preCompMs = 1.0; break;
        case 11: t.linkMode = 3; t.listenRemoved = true; t.upward = true; t.previewFilter = true; break;
        case 12: t.detector = 8; t.syncShape = 0.4; break; // Host sync
        default: break;
    }
}

// A second set of moves, half-way: cuts on and off, slopes, EQ bands moving, make-up.
template <typename Targets>
void change (Targets& t)
{
    t.highpassHz = t.highpassHz > 21.0 ? 20.0 : 300.0;
    t.lowpassHz = t.lowpassHz < 23000.0 ? 24000.0 : 5000.0;
    t.highPassSlope = (t.highPassSlope + 1) % 3;
    t.eq[1].gainDb += 4.0;
    t.eq[4].gainDb = 2.0;
    t.eqTypes[4] = 2;
    t.thresholdDb = -30.0;
    t.autoMakeup = ! t.autoMakeup;
    t.preCompMs += 0.5;
}

// Variable block sizes, with setTargets before each block as the processor does.
template <typename Dsp, typename Targets>
void render (Dsp& dsp, Targets targets, Stereo& signal, Stereo& key, bool changeHalfWay)
{
    constexpr int sizes[] { 333, 1, 64, 517, 7 };
    auto turn = 0;
    auto changed = false;

    for (int start = 0; start < signal.size();)
    {
        if (changeHalfWay && ! changed && start >= signal.size() / 2)
        {
            change (targets);
            changed = true;
        }

        const auto count = std::min (sizes[turn++ % 5], signal.size() - start);
        float* main[] { signal.left.data() + start, signal.right.data() + start };
        const float* keys[] { key.left.data() + start, key.right.data() + start };

        dsp.setTargets (targets);
        dsp.process (main, 2, keys, 2, count);
        start += count;
    }
}

template <typename Dsp, typename Targets>
void prepare (Dsp& dsp, const Targets& targets)
{
    dsp.prepare (rate);
    dsp.snapToTargets (targets);
}

// Per-block peak gain reduction of channel 0, for the feedback test.
std::vector<float> reductionTrace (const CompDsp::Targets& targets, const Stereo& input)
{
    CompDsp dsp;
    prepare (dsp, targets);

    auto signal = input;
    std::vector<float> trace;

    for (int start = 0; start < signal.size(); start += 256)
    {
        float* main[] { signal.left.data() + start, signal.right.data() + start };
        dsp.setTargets (targets);
        dsp.process (main, 2, nullptr, 0, std::min (256, signal.size() - start));
        trace.push_back (dsp.takeGainReduction (0));
    }

    return trace;
}

double largestStep (const std::vector<float>& x, int from, int to)
{
    auto largest = 0.0;

    for (int i = std::max (from, 1); i < to; ++i)
        largest = std::max (largest, std::abs ((double) x[(size_t) i] - (double) x[(size_t) i - 1]));

    return largest;
}
} // namespace

TEST_CASE ("Comp P6: revision 0 renders exactly as v1.7.4, with every path and settings moving", "[comp][p6]")
{
    const auto oversampling = GENERATE (0, 1, 2, 3);
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12);
    const auto moving = GENERATE (false, true);

    LegacyCompV174Dsp::Targets old;
    CompDsp::Targets now;
    configure (old, oversampling, variant);
    configure (now, oversampling, variant);
    now.dspRevision = 0;

    LegacyCompV174Dsp legacy;
    CompDsp current;
    prepare (legacy, old);
    prepare (current, now);

    REQUIRE (current.getLatencySamples() == legacy.getLatencySamples());

    auto a = programme (16000, 11);
    auto b = a;
    auto keyA = programme (16000, 12);
    auto keyB = keyA;

    render (legacy, old, a, keyA, moving);
    render (current, now, b, keyB, moving);

    INFO ("oversampling " << oversampling << ", variant " << variant << ", moving " << moving);
    REQUIRE (a.left == b.left);
    REQUIRE (a.right == b.right);
}

TEST_CASE ("Comp P6: revision 1 is v1.7.4's sound without feedback or a cut switched on", "[comp][p6]")
{
    const auto oversampling = GENERATE (0, 2);
    const auto variant = GENERATE (0, 1, 2, 4, 5, 6, 7, 8, 9, 11, 12);

    LegacyCompV174Dsp::Targets old;
    CompDsp::Targets now;
    configure (old, oversampling, variant);
    configure (now, oversampling, variant);
    now.dspRevision = 1;

    LegacyCompV174Dsp legacy;
    CompDsp current;
    prepare (legacy, old);
    prepare (current, now);

    auto a = programme (16000, 21);
    auto b = a;
    auto keyA = programme (16000, 22);
    auto keyB = keyA;

    render (legacy, old, a, keyA, false);
    render (current, now, b, keyB, false);

    INFO ("oversampling " << oversampling << ", variant " << variant);
    REQUIRE (a.left == b.left);
    REQUIRE (a.right == b.right);
}

TEST_CASE ("Comp P6-COMP-5: in revision 1, feedback compression doesn't depend on make-up or Character Post", "[comp][p6]")
{
    const auto input = programme (48000, 31);

    CompDsp::Targets plain;
    plain.thresholdDb = -24.0;
    plain.ratio = 4.0;
    plain.kneeDb = 3.0;
    plain.feedback = true;
    plain.oversampling = GENERATE (0, 1);
    plain.linkMode = GENERATE (0, 1);

    auto boosted = plain;
    boosted.autoMakeup = true;
    boosted.character = CompDsp::warm;
    boosted.characterPost = true;
    boosted.driveDb = 12.0;

    SECTION ("Revision 1: the same reduction, to the bit")
    {
        plain.dspRevision = boosted.dspRevision = 1;
        const auto a = reductionTrace (plain, input);
        CHECK (*std::max_element (a.begin(), a.end()) > 3.0f);
        CHECK (a == reductionTrace (boosted, input));
    }

    SECTION ("Revision 0 (v1.7.4): make-up feeds back and moves it")
    {
        plain.dspRevision = boosted.dspRevision = 0;
        CHECK (reductionTrace (plain, input) != reductionTrace (boosted, input));
    }
}

TEST_CASE ("Comp P6-CORE-8: in revision 1, a Highpass switched on mid-file starts from rest, without a click", "[comp][p6]")
{
    const auto slope = GENERATE (0, 1, 2);
    const auto hz = GENERATE (60.0, 100.0);
    const auto amplitude = hz < 80.0 ? 0.9 : 0.5;

    constexpr int total = 24000, switchAt = 12000, window = 2400;

    CompDsp::Targets targets;
    targets.previewFilter = true; // the detector's signal is what plays
    targets.highPassSlope = slope;

    const auto renderAt = [&] (int revision)
    {
        auto t = targets;
        t.dspRevision = revision;

        CompDsp dsp;
        prepare (dsp, t);

        Stereo signal (total);

        for (int i = 0; i < total; ++i)
            signal.left[(size_t) i] = signal.right[(size_t) i] = (float) (amplitude * std::sin (2.0 * pi * hz * i / rate));

        for (int start = 0; start < total; start += 100)
        {
            if (start == switchAt)
                t.highpassHz = 1000.0;

            float* main[] { signal.left.data() + start, signal.right.data() + start };
            dsp.setTargets (t);
            dsp.process (main, 2, nullptr, 0, 100);
        }

        return signal.left;
    };

    const auto rested = renderAt (1);
    const auto running = renderAt (0);

    INFO ("slope " << slope << ", " << hz << " Hz");

    // Off, the cut changes nothing; on, it starts from rest instead of a running state.
    CHECK (std::equal (rested.begin(), rested.begin() + switchAt, running.begin()));
    CHECK_FALSE (std::equal (rested.begin() + switchAt, rested.end(), running.begin() + switchAt));

    const auto before = largestStep (rested, switchAt - window, switchAt);
    CHECK (largestStep (rested, switchAt, switchAt + window) <= 1.2 * before);
}

// CPU before and after, in the same run (the runners differ too much between runs): v1.7.4's
// engine against today's at revision 0 (a saved project) and 1 (a new instance).
TEST_CASE ("comp p6 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, blocks = 6000, runs = 5;

    const auto measure = [] (auto& dsp, auto targets)
    {
        dsp.prepare (rate);
        dsp.snapToTargets (targets);

        std::mt19937 random (8);
        std::uniform_real_distribution<float> noise (-0.25f, 0.25f);
        float left[blockSize], right[blockSize];
        float* channels[] { left, right };
        std::chrono::duration<double> spent {};

        for (int block = 0; block < blocks; ++block)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                left[i] = noise (random);
                right[i] = noise (random);
            }

            const auto start = std::chrono::steady_clock::now();
            dsp.process (channels, 2, nullptr, 0, blockSize);
            spent += std::chrono::steady_clock::now() - start;
        }

        return 100.0 * spent.count() / ((double) (blocks * blockSize) / rate);
    };

    struct Row
    {
        const char* name;
        int oversampling;
        double thresholdDb;
    };

    for (const auto& row : { Row { "defaults", 0, 0.0 }, Row { "4x, quiet input", 2, 0.0 }, Row { "4x, compressing", 2, -30.0 } })
    {
        std::vector<double> old, revision0, revision1;

        for (int run = 0; run < runs; ++run)
        {
            LegacyCompV174Dsp::Targets o;
            o.oversampling = row.oversampling;
            o.thresholdDb = row.thresholdDb;
            CompDsp::Targets n;
            n.oversampling = row.oversampling;
            n.thresholdDb = row.thresholdDb;

            LegacyCompV174Dsp legacy;
            old.push_back (measure (legacy, o));

            CompDsp saved;
            revision0.push_back (measure (saved, n));

            n.dspRevision = 1;
            CompDsp fresh;
            revision1.push_back (measure (fresh, n));
        }

        for (auto* values : { &old, &revision0, &revision1 })
            std::sort (values->begin(), values->end());

        const auto o = old[runs / 2], r0 = revision0[runs / 2], r1 = revision1[runs / 2];
        std::printf ("comp p6 cpu (median of %d, 48 kHz, 128 samples, stereo), %s: v1.7.4 %.3f %%; revision 0 %.3f %% (%+.0f %%); "
                     "revision 1 %.3f %% (%+.0f %%)\n",
                     runs, row.name, o, r0, 100.0 * (r0 / o - 1.0), r1, 100.0 * (r1 / o - 1.0));
    }

    SUCCEED();
}
