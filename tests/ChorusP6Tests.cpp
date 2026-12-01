// Phase 6 for Soul Chorus (docs/research/phase6/chorus.md, section 6): P6-CHORUS-2 (Ducking's
// threshold as a level test, no pow at no duck), bit-exact for every project, and revision 1's
// P6-CHORUS-3 (Low cut, High cut and Keep bass mono rest while off). LegacyChorusV174Dsp is
// ChorusDsp as released in v1.7.4.

#include "ChorusDsp.h"
#include "ChorusProcessor.h"
#include "LegacyChorusV174Dsp.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double rate = 48000.0;
constexpr double pi = std::numbers::pi;

LegacyChorusV174Dsp::Targets toLegacy (const ChorusDsp::Targets& n)
{
    LegacyChorusV174Dsp::Targets o;
    o.mode = n.mode; o.rateHz = n.rateHz; o.sync = n.sync; o.syncBeats = n.syncBeats; o.bpm = n.bpm;
    o.playing = n.playing; o.ppq = n.ppq; o.depth = n.depth; o.delayMs = n.delayMs; o.feedback = n.feedback;
    o.voices = n.voices; o.spread = n.spread; o.width = n.width; o.lowCutOn = n.lowCutOn; o.highCutOn = n.highCutOn;
    o.lowCutHz = n.lowCutHz; o.highCutHz = n.highCutHz; o.age = n.age; o.bassMono = n.bassMono; o.shape = n.shape;
    o.monoInput = n.monoInput; o.lfoPhaseDeg = n.lfoPhaseDeg; o.ducking = n.ducking; o.wetGain = n.wetGain;
    o.dryGain = n.dryGain; o.outputGain = n.outputGain; o.listen = n.listen; o.bypass = n.bypass;
    return o;
}

ChorusDsp::Targets stepTargets (int variant, int step)
{
    ChorusDsp::Targets t;
    t.mode = (step + variant) % 5;
    t.feedback = step % 2 == 0 ? 0.0 : 0.4;
    t.voices = 2 + step % 4;

    switch (variant)
    {
        case 1: t.ducking = step % 3 == 0 ? 0.0 : 0.8; break;
        case 2:                                       // the filters off and on
            t.lowCutOn = step % 2 == 0;
            t.highCutOn = step % 3 != 0;
            t.bassMono = step % 4 < 2;
            t.ducking = 0.5;
            break;
        case 3: t.lowCutOn = t.highCutOn = t.bassMono = false; t.age = 0.0; t.monoInput = true; break;
        default: break;
    }

    return t;
}

// Noise bursts, quiet passages between, so Ducking opens and closes.
std::vector<float> programme (int numSamples, unsigned seed)
{
    std::mt19937 random (seed);
    std::uniform_real_distribution<float> noise (-0.6f, 0.6f);
    std::vector<float> x ((size_t) numSamples);

    for (int i = 0; i < numSamples; ++i)
        x[(size_t) i] = ((i / 7000) % 3 == 2 ? 0.01f : 1.0f) * noise (random);

    return x;
}

template <typename Dsp, typename Convert>
std::vector<float> render (int variant, bool moving, int revision, Convert&& convert, int numSamples = 96000)
{
    auto first = stepTargets (variant, 0);
    first.dspRevision = revision;

    Dsp dsp;
    dsp.prepare (rate);
    dsp.snapToTargets (convert (first));

    auto left = programme (numSamples, 1), right = programme (numSamples, 2);
    std::mt19937 random (7);
    std::uniform_int_distribution<int> sizes (1, 500);

    for (int start = 0, step = 0; start < numSamples;)
    {
        if (moving && start >= (step + 1) * 12000)
        {
            auto t = stepTargets (variant, ++step);
            t.dspRevision = revision;
            dsp.setTargets (convert (t));
        }

        const auto count = std::min (sizes (random), numSamples - start);
        float* channels[] { left.data() + start, right.data() + start };
        dsp.process (channels, 2, count);
        start += count;
    }

    left.insert (left.end(), right.begin(), right.end());
    return left;
}

const auto same = [] (const ChorusDsp::Targets& t) { return t; };
} // namespace

TEST_CASE ("Chorus P6: every project renders as v1.7.4, to the bit", "[chorus][p6]")
{
    const auto variant = GENERATE (0, 1, 2, 3);
    INFO ("variant " << variant);

    REQUIRE (render<ChorusDsp> (variant, true, 0, same) == render<LegacyChorusV174Dsp> (variant, true, 0, toLegacy));
}

TEST_CASE ("Chorus P6-CHORUS-3: at revision 1, filters held on or off render as v1.7.4", "[chorus][p6]")
{
    // Variant 0 keeps the defaults (all three on); variant 3 keeps them off. Nothing restarts.
    const auto variant = GENERATE (0, 3);
    INFO ("variant " << variant);

    REQUIRE (render<ChorusDsp> (variant, false, ChorusDsp::latestDspRevision, same) == render<LegacyChorusV174Dsp> (variant, false, 0, toLegacy));
}

TEST_CASE ("Chorus P6-CHORUS-3: at revision 1, a filter switched back on starts cleanly", "[chorus][p6]")
{
    // Low cut, High cut and Keep bass mono off for 0.5 s, then on: revision 1's filters start
    // from rest under their 20 ms blend. No sample step beyond v1.7.4's own largest (whose filters
    // ran all along), and within -60 dB of it after 0.3 s.
    const auto numSamples = (int) rate;
    const auto toggle = (int) (0.5 * rate);
    std::vector<float> tone ((size_t) numSamples);

    for (int i = 0; i < numSamples; ++i)
        tone[(size_t) i] = (float) (0.5 * std::sin (2.0 * pi * 220.0 * i / rate) + 0.2 * std::sin (2.0 * pi * 60.0 * i / rate));

    const auto run = [&] (auto& dsp, auto convert, int revision)
    {
        ChorusDsp::Targets t;
        t.lowCutOn = t.highCutOn = t.bassMono = false;
        t.dspRevision = revision;
        dsp.prepare (rate);
        dsp.snapToTargets (convert (t));

        auto left = tone, right = tone;

        for (int start = 0; start < numSamples; start += 128)
        {
            if (start == toggle)
            {
                t.lowCutOn = t.highCutOn = t.bassMono = true;
                dsp.setTargets (convert (t));
            }

            float* channels[] { left.data() + start, right.data() + start };
            dsp.process (channels, 2, std::min (128, numSamples - start));
        }

        return left;
    };

    ChorusDsp now;
    LegacyChorusV174Dsp old;
    const auto a = run (now, same, ChorusDsp::latestDspRevision);
    const auto b = run (old, toLegacy, 0);

    auto stepNow = 0.0, stepOld = 0.0, apart = 0.0;

    for (int i = toggle - 128; i < numSamples; ++i)
    {
        stepNow = std::max (stepNow, std::abs ((double) a[(size_t) i] - (double) a[(size_t) i - 1]));
        stepOld = std::max (stepOld, std::abs ((double) b[(size_t) i] - (double) b[(size_t) i - 1]));

        if (i >= toggle + (int) (0.3 * rate))
            apart = std::max (apart, std::abs ((double) a[(size_t) i] - (double) b[(size_t) i]));
    }

    CAPTURE (stepNow, stepOld, apart);
    CHECK (stepNow <= 1.02 * stepOld);
    CHECK (apart < 1.0e-3 * 0.7);
}

TEST_CASE ("chorus p6 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, runs = 5;
    const auto numSamples = (int) (4.0 * rate);
    const auto input = programme (numSamples, 3);

    const auto measure = [&] <typename Dsp, typename Targets> (const Targets& targets)
    {
        std::vector<double> results;

        for (int r = 0; r < runs; ++r)
        {
            Dsp dsp;
            dsp.prepare (rate);
            dsp.snapToTargets (targets);
            auto left = input, right = input;
            std::chrono::duration<double> spent {};

            for (int start = 0; start + blockSize <= numSamples; start += blockSize)
            {
                float* channels[] { left.data() + start, right.data() + start };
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

    for (const auto filtersOn : { true, false })
    {
        ChorusDsp::Targets t;
        t.ducking = 0.5;
        t.lowCutOn = t.highCutOn = t.bassMono = filtersOn;

        const auto old = measure.template operator()<LegacyChorusV174Dsp> (toLegacy (t));
        const auto saved = measure.template operator()<ChorusDsp> (t);
        t.dspRevision = ChorusDsp::latestDspRevision;
        const auto fresh = measure.template operator()<ChorusDsp> (t);

        std::printf ("chorus p6 cpu (median of 5, 48 kHz, 128 samples, Ducking 50 %%), filters %s: v1.7.4 %.3f %%; revision 0 %.3f %% (%+.0f %%); revision 1 %.3f %% (%+.0f %%)\n",
                     filtersOn ? "on" : "off", old, saved, 100.0 * (saved / old - 1.0), fresh, 100.0 * (fresh / old - 1.0));
    }

    SUCCEED();
}

TEST_CASE ("Chorus P6-CHORUS-1: the tail is the delay plus Feedback's decay to -60 dB", "[chorus][p6]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    ChorusProcessor processor;
    const auto set = [&] (const char* id, float value)
    {
        auto& parameter = *processor.getApvts().getParameter (id);
        parameter.setValueNotifyingHost (parameter.convertTo0to1 (value));
    };

    set ("delay", 7.0f);
    set ("feedback", 0.0f);
    const auto plain = processor.getTailLengthSeconds();

    set ("feedback", -90.0f);
    const auto ringing = processor.getTailLengthSeconds();

    // 12 ms (7 ms and the sweep's 5); at 90 % the repeats take ln 1000 / -ln 0.9 = 65.6 more.
    CHECK (std::abs (plain - 0.012) < 1.0e-9);
    CHECK (std::abs (ringing - 0.012 * (1.0 + std::log (1000.0) / -std::log (0.9))) < 1.0e-6);
}
