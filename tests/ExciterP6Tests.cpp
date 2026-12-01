// Phase 6 for Soul Exciter (docs/research/phase6/exciter.md, section 6): P6-EXCITER-2 (mono buses
// once) and P6-EXCITER-4 (small savings), bit-exact for every project, and revision 1's
// P6-EXCITER-1 (the top band rests while Harmonics sits at 0 and Band 2 is off).
// LegacyExciterV174Dsp is ExciterDsp as released in v1.7.4.

#include "ExciterDsp.h"
#include "LegacyExciterV174Dsp.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <fancy/Decibels.h>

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
constexpr double pi = std::numbers::pi;

// The settings of one step of a render. Each variant moves a different set of them.
ExciterDsp::Targets targetsAt (int variant, int step)
{
    ExciterDsp::Targets t;
    t.frequencyHz = step % 2 == 0 ? 3000.0 : 6500.0;
    t.boostGain = fancy::dbToGain (step % 3 == 0 ? 6.0 : 18.0);
    t.harmonics = 0.3 + 0.1 * (step % 5);
    t.mixBackGain = 0.8;
    t.character = step % 2 == 0 ? 0.2 : 0.9;
    t.oversampling = step % 4;
    t.bypass = step == 9;
    t.listen = step == 5;

    switch (variant)
    {
        case 0: break;                                   // the top band alone
        case 1: t.harmonics = 0.0; break;                // the default: Harmonics 0
        case 2:                                          // Harmonics to 0 and back, Band 2, Punch
            t.harmonics = step % 3 == 1 ? 0.0 : 0.5;
            t.harmonics2 = step >= 6 ? 0.6 : 0.0;
            t.frequency2Hz = step % 2 == 0 ? 400.0 : 900.0;
            t.punch = step % 4 == 0 ? 0.0 : 0.8;
            break;
        case 3:                                          // High cut, Width, Punch at Harmonics 0
            t.harmonics = step < 4 ? 0.4 : 0.0;
            t.punch = 0.6;
            t.highCutOn = step % 3 != 0;
            t.highCutHz = step % 2 == 0 ? 8000.0 : 12000.0;
            t.width = step % 2 == 0 ? 0.3 : 1.4;
            break;
        default:                                         // every Wave 2 setting at once
            t.harmonics2 = 0.5;
            t.punch = 1.0;
            t.highCutOn = true;
            t.highCutHz = 9000.0;
            t.width = 0.0;
            break;
    }

    return t;
}

LegacyExciterV174Dsp::Targets legacyTargets (const ExciterDsp::Targets& t)
{
    LegacyExciterV174Dsp::Targets l;
    l.frequencyHz = t.frequencyHz;
    l.boostGain = t.boostGain;
    l.harmonics = t.harmonics;
    l.mixBackGain = t.mixBackGain;
    l.character = t.character;
    l.outputGain = t.outputGain;
    l.oversampling = t.oversampling;
    l.bypass = t.bypass;
    l.listen = t.listen;
    l.frequency2Hz = t.frequency2Hz;
    l.harmonics2 = t.harmonics2;
    l.punch = t.punch;
    l.highCutOn = t.highCutOn;
    l.highCutHz = t.highCutHz;
    l.width = t.width;
    return l;
}

// Renders a variant through today's engine at a revision and through v1.7.4's, in random block
// sizes with noise (and, now and then, a NaN), and counts the samples that differ.
long long countDifferences (int variant, int revision, double sampleRate, int numChannels, long long& compared)
{
    ExciterDsp current;
    LegacyExciterV174Dsp legacy;

    current.prepare (sampleRate);
    legacy.prepare (sampleRate);

    auto first = targetsAt (variant, 2);
    first.dspRevision = revision;
    current.snapToTargets (first);
    legacy.snapToTargets (legacyTargets (first));

    std::mt19937 random (11);
    std::uniform_int_distribution<int> sizes (1, 700);
    std::uniform_real_distribution<float> noise (-0.7f, 0.7f);

    long long differing = 0;

    for (int step = 0; step < 12; ++step)
    {
        auto targets = targetsAt (variant, step);
        targets.dspRevision = revision;
        const auto length = (int) (0.15 * sampleRate);

        for (int done = 0; done < length;)
        {
            const auto count = std::min (sizes (random), length - done);
            std::vector<float> a ((size_t) count * 2), b;

            for (auto& v : a)
                v = noise (random);

            if (step == 7 && done == 0)
                a[0] = std::numeric_limits<float>::quiet_NaN();

            b = a;

            float* currentChannels[] { a.data(), a.data() + count };
            float* legacyChannels[] { b.data(), b.data() + count };

            current.setTargets (targets);
            legacy.setTargets (legacyTargets (targets));
            current.process (currentChannels, numChannels, count);
            legacy.process (legacyChannels, numChannels, count);

            CHECK (current.getLatencySamples() == legacy.getLatencySamples());

            for (size_t i = 0; i < a.size(); ++i)
            {
                ++compared;
                differing += a[i] != b[i] ? 1 : 0;
            }

            done += count;
        }
    }

    return differing;
}

// A held render at one setting, for the CPU rows.
template <typename Dsp, typename Targets>
double cpuPercent (const Targets& targets, int numChannels)
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 128, runs = 5;
    const auto numSamples = (int) (4.0 * rate);

    std::mt19937 random (3);
    std::uniform_real_distribution<float> noise (-0.5f, 0.5f);
    std::vector<float> input ((size_t) numSamples * 2);

    for (size_t i = 0; i < input.size(); ++i)
        input[i] = noise (random) * 0.3f + 0.4f * (float) std::sin (2.0 * pi * 2500.0 * (double) (i % (size_t) numSamples) / rate);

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
            dsp.process (channels, numChannels, blockSize);
            spent += std::chrono::steady_clock::now() - begin;
        }

        results.push_back (100.0 * spent.count() / ((double) numSamples / rate));
    }

    std::sort (results.begin(), results.end());
    return results[(size_t) runs / 2];
}
} // namespace

TEST_CASE ("Exciter P6: every project renders as v1.7.4, to the bit", "[exciter][p6]")
{
    const auto variant = GENERATE (0, 1, 2, 3, 4);
    const auto sampleRate = GENERATE (44100.0, 96000.0);
    const auto numChannels = GENERATE (1, 2);
    INFO ("variant " << variant << ", rate " << sampleRate << ", channels " << numChannels);

    long long compared = 0;
    const auto differing = countDifferences (variant, 0, sampleRate, numChannels, compared);

    INFO (differing << " of " << compared << " samples differ");
    CHECK (differing == 0);
}

TEST_CASE ("Exciter P6-EXCITER-1: at revision 1, Harmonics held at 0 or never 0 renders as v1.7.4", "[exciter][p6]")
{
    // Variant 1 keeps Harmonics at 0 throughout (High cut, Width and Listen as they come); variant 0
    // never lets it reach 0; variant 4 keeps Band 2 on. None rests and starts again, so revision
    // 1 is v1.7.4 to the bit.
    const auto variant = GENERATE (0, 1, 4);
    const auto numChannels = GENERATE (1, 2);
    INFO ("variant " << variant << ", channels " << numChannels);

    long long compared = 0;
    const auto differing = countDifferences (variant, ExciterDsp::latestDspRevision, 48000.0, numChannels, compared);

    INFO (differing << " of " << compared << " samples differ");
    CHECK (differing == 0);
}

TEST_CASE ("Exciter P6-EXCITER-1: at revision 1, Harmonics rising from 0 starts without a click", "[exciter][p6]")
{
    // A 3 kHz tone at -6 dBFS with Harmonics at 0 for 0.5 s (the top band rests), then 100 %. The
    // top band's added part (the tap) rises under Harmonics' 20 ms fade: its largest step from one
    // sample to the next in the first 0.1 s stays within the settled added part's own (v1.7.4's,
    // which never rested), and after 0.3 s it is v1.7.4's within -80 dB of the tone.
    constexpr double rate = 48000.0;
    const auto oversampling = GENERATE (0, 2);
    INFO ("oversampling " << oversampling);

    const auto numSamples = (int) (1.2 * rate);
    const auto rise = (int) (0.5 * rate);
    std::vector<float> input ((size_t) numSamples);

    for (int i = 0; i < numSamples; ++i)
        input[(size_t) i] = (float) (0.5 * std::sin (2.0 * pi * 3000.0 * i / rate));

    ExciterDsp::Targets t;
    t.harmonics = 0.0;
    t.boostGain = fancy::dbToGain (12.0);
    t.oversampling = oversampling;
    t.dspRevision = ExciterDsp::latestDspRevision;

    ExciterDsp current;
    LegacyExciterV174Dsp legacy;
    current.prepare (rate);
    legacy.prepare (rate);
    current.snapToTargets (t);
    legacy.snapToTargets (legacyTargets (t));

    std::vector<float> tapNow ((size_t) numSamples), tapOld ((size_t) numSamples);
    auto left = input, right = input, leftOld = input, rightOld = input;

    for (int start = 0; start < numSamples; start += 256)
    {
        const auto count = std::min (256, numSamples - start);
        t.harmonics = start >= rise ? 1.0 : 0.0;
        current.setTargets (t);
        legacy.setTargets (legacyTargets (t));

        current.setTopBandTap (tapNow.data() + start);
        legacy.setTopBandTap (tapOld.data() + start);

        float* now[] { left.data() + start, right.data() + start };
        float* old[] { leftOld.data() + start, rightOld.data() + start };
        current.process (now, 2, count);
        legacy.process (old, 2, count);
    }

    auto settledStep = 0.0, tapStep = 0.0, settledDifference = 0.0;

    for (int i = 1; i < numSamples; ++i)
    {
        if (i >= rise - 256 && i < rise + (int) (0.1 * rate))
            tapStep = std::max (tapStep, std::abs ((double) tapNow[(size_t) i] - (double) tapNow[(size_t) i - 1]));

        if (i >= rise + (int) (0.3 * rate))
        {
            settledStep = std::max (settledStep, std::abs ((double) tapOld[(size_t) i] - (double) tapOld[(size_t) i - 1]));
            settledDifference = std::max (settledDifference, std::abs ((double) tapNow[(size_t) i] - (double) tapOld[(size_t) i]));
        }
    }

    // Before the rise the top band adds nothing at all.
    for (int i = 0; i < rise; ++i)
        REQUIRE (tapNow[(size_t) i] == 0.0f);

    CAPTURE (settledStep, tapStep, settledDifference);
    REQUIRE (settledStep > 0.01);
    CHECK (tapStep <= 1.01 * settledStep);
    CHECK (settledDifference < 0.5 * 1.0e-4);
}

TEST_CASE ("exciter p6 cpu measurement", "[.measure]")
{
    struct Row
    {
        const char* name;
        double harmonics;
        int numChannels;
    };

    for (const auto& row : { Row { "defaults (Harmonics 0)", 0.0, 2 }, Row { "Harmonics 50 %", 0.5, 2 }, Row { "Harmonics 50 %, mono bus", 0.5, 1 } })
    {
        ExciterDsp::Targets t;
        t.harmonics = row.harmonics;

        const auto old = cpuPercent<LegacyExciterV174Dsp> (legacyTargets (t), row.numChannels);
        const auto saved = cpuPercent<ExciterDsp> (t, row.numChannels);
        t.dspRevision = ExciterDsp::latestDspRevision;
        const auto fresh = cpuPercent<ExciterDsp> (t, row.numChannels);

        std::printf ("exciter p6 cpu (median of 5, 48 kHz, 128 samples, 4x), %s: v1.7.4 %.3f %%; revision 0 %.3f %% (%+.0f %%); revision 1 %.3f %% (%+.0f %%)\n",
                     row.name, old, saved, 100.0 * (saved / old - 1.0), fresh, 100.0 * (fresh / old - 1.0));
    }

    SUCCEED();
}
