// Phase 6 for Soul Sature (docs/research/phase6/sature.md, section 6): P6-SATURE-1 (mono buses
// once), P6-SATURE-2 (Spread's cos and sin only while it moves; settled settings checked once a
// chunk) and P6-SATURE-3 (no %), bit-exact for every project. LegacySatureV174Dsp is SatureDsp
// as released in v1.7.4.

#include "LegacySatureV174Dsp.h"
#include "SatureDsp.h"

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
constexpr double pi = std::numbers::pi;

// The settings of one step of a render; each variant moves a different set.
SatureDsp::Targets targetsAt (int variant, int step)
{
    SatureDsp::Targets t;
    t.type = (step + variant) % 6;
    t.driveDb = step % 2 == 0 ? 6.0 : 18.0;
    t.character = step % 3 == 0 ? -0.3 : 0.5;
    t.toneDb = step % 2 == 0 ? 0.0 : 3.0;
    t.oversampling = step % 4;
    t.minimumPhase = step % 5 != 2;
    t.bypass = step == 9;
    t.listen = step == 5;

    switch (variant)
    {
        case 0: break;
        case 1:                                    // the outer bands, Wet and Dry
            t.lowOn = t.highOn = true;
            t.lowHz = 200.0;
            t.highHz = step % 2 == 0 ? 6000.0 : 4000.0;
            t.lowDriveDb = 12.0;
            t.highDriveDb = step % 3 == 0 ? 0.0 : 6.0;
            t.wetGain = 0.7;
            t.dryGain = 0.5;
            break;
        case 2:                                    // Spread moving and held, the cuts, Offset
            t.spread = step < 4 ? 0.25 : (step < 8 ? 0.5 : 0.0);
            t.lowCutOn = step % 2 == 0;
            t.lowCut24 = step % 4 == 0;
            t.lowCutHz = 150.0;
            t.highCutOn = true;
            t.highCutPost = step % 3 != 0;
            t.highCutHz = 9000.0;
            t.offset = step % 2 == 0 ? 0.0 : 0.2;
            break;
        default:                                   // Channels (two channels only), Spread held
            t.channels = step % 3;
            t.spread = 0.4;
            t.autoGain = step % 2 == 0;
            break;
    }

    return t;
}

LegacySatureV174Dsp::Targets legacyTargets (const SatureDsp::Targets& t)
{
    LegacySatureV174Dsp::Targets l;
    l.type = t.type;
    l.driveDb = t.driveDb;
    l.character = t.character;
    l.toneDb = t.toneDb;
    l.lowOn = t.lowOn;
    l.lowHz = t.lowHz;
    l.highOn = t.highOn;
    l.highHz = t.highHz;
    l.autoGain = t.autoGain;
    l.trimGain = t.trimGain;
    l.wetGain = t.wetGain;
    l.dryGain = t.dryGain;
    l.outputGain = t.outputGain;
    l.oversampling = t.oversampling;
    l.minimumPhase = t.minimumPhase;
    l.dcFilter = t.dcFilter;
    l.listen = t.listen;
    l.bypass = t.bypass;
    l.lowDriveDb = t.lowDriveDb;
    l.highDriveDb = t.highDriveDb;
    l.lowMix = t.lowMix;
    l.highMix = t.highMix;
    l.offset = t.offset;
    l.lowCutOn = t.lowCutOn;
    l.lowCut24 = t.lowCut24;
    l.lowCutPost = t.lowCutPost;
    l.lowCutHz = t.lowCutHz;
    l.highCutOn = t.highCutOn;
    l.highCut24 = t.highCut24;
    l.highCutPost = t.highCutPost;
    l.highCutHz = t.highCutHz;
    l.spread = t.spread;
    l.channels = t.channels;
    return l;
}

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
        input[i] = noise (random) * 0.2f + 0.4f * (float) std::sin (2.0 * pi * 220.0 * (double) (i % (size_t) numSamples) / rate);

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

TEST_CASE ("Sature P6: every project renders as v1.7.4, to the bit", "[sature][p6]")
{
    const auto variant = GENERATE (0, 1, 2, 3);
    const auto numChannels = GENERATE (1, 2);
    const auto sampleRate = GENERATE (44100.0, 96000.0);
    INFO ("variant " << variant << ", channels " << numChannels << ", rate " << sampleRate);

    SatureDsp current;
    LegacySatureV174Dsp legacy;
    current.prepare (sampleRate);
    legacy.prepare (sampleRate);
    current.snapToTargets (targetsAt (variant, 2));
    legacy.snapToTargets (legacyTargets (targetsAt (variant, 2)));

    std::mt19937 random (13);
    std::uniform_int_distribution<int> sizes (1, 700);
    std::uniform_real_distribution<float> noise (-0.8f, 0.8f);

    long long compared = 0, differing = 0;

    for (int step = 0; step < 12; ++step)
    {
        const auto targets = targetsAt (variant, step);
        const auto length = (int) (0.12 * sampleRate);

        for (int done = 0; done < length;)
        {
            const auto count = std::min (sizes (random), length - done);
            std::vector<float> a ((size_t) count * 2), b;

            for (size_t i = 0; i < (size_t) count; ++i)
            {
                const auto tone = 0.5f * (float) std::sin (2.0 * pi * 330.0 * (double) (done + (int) i) / sampleRate);
                a[i] = tone + 0.3f * noise (random);
                a[(size_t) count + i] = 0.7f * tone + 0.3f * noise (random);
            }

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

    INFO (differing << " of " << compared << " samples differ");
    CHECK (differing == 0);
}

TEST_CASE ("sature p6 cpu measurement", "[.measure]")
{
    struct Row
    {
        const char* name;
        double spread;
        int numChannels;
    };

    for (const auto& row : { Row { "defaults", 0.0, 2 }, Row { "defaults, mono bus", 0.0, 1 }, Row { "Spread 50 %", 0.5, 2 } })
    {
        SatureDsp::Targets t;
        t.spread = row.spread;

        const auto old = cpuPercent<LegacySatureV174Dsp> (legacyTargets (t), row.numChannels);
        const auto now = cpuPercent<SatureDsp> (t, row.numChannels);

        std::printf ("sature p6 cpu (median of 5, 48 kHz, 128 samples, 4x), %s: v1.7.4 %.3f %%; today %.3f %% (%+.0f %%)\n",
                     row.name, old, now, 100.0 * (now / old - 1.0));
    }

    SUCCEED();
}
