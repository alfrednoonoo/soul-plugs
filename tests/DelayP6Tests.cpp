// Phase 6 for Soul Delay (docs/research/phase6/delay.md, section 6): P6-DELAY-2 (the loop's
// shaping shared with the output's when they're the same value), bit-exact for every project, and
// revision 1's P6-DELAY-1 (Mod rate and Random glide) and P6-DELAY-6 (Character Amount and Duck's
// threshold glide). LegacyDelayV174Dsp is DelayDsp as released in v1.7.4.

#include "DelayDsp.h"
#include "LegacyDelayV174Dsp.h"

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

struct Stereo
{
    std::vector<float> left, right;
    explicit Stereo (int numSamples) : left ((size_t) numSamples, 0.0f), right ((size_t) numSamples, 0.0f) {}
    int size() const { return (int) left.size(); }
};

LegacyDelayV174Dsp::Targets toLegacy (const DelayDsp::Targets& now)
{
    LegacyDelayV174Dsp::Targets old;

    for (size_t t = 0; t < now.taps.size(); ++t)
    {
        const auto& n = now.taps[t];
        auto& o = old.taps[t];
        o.used = n.used; o.on = n.on; o.solo = n.solo; o.noteMode = n.noteMode; o.pingPong = n.pingPong;
        o.filtersInLoop = n.filtersInLoop; o.saturate = n.saturate; o.lengthMs = n.lengthMs; o.noteLength = n.noteLength;
        o.feedback = n.feedback; o.lowpassHz = n.lowpassHz; o.highpassHz = n.highpassHz; o.bits = n.bits;
        o.width = n.width; o.volumeGain = n.volumeGain; o.pan = n.pan;
        o.character = n.character; o.characterAmount = n.characterAmount; o.modRateHz = n.modRateHz;
        o.modDepthCents = n.modDepthCents; o.modRandom = n.modRandom; o.diffusion = n.diffusion;
        o.modShape = n.modShape; o.modStereoDegrees = n.modStereoDegrees;
        o.reverse = n.reverse; o.pitchSemitones = n.pitchSemitones;
    }

    old.bpm = now.bpm; old.wetGain = now.wetGain; old.dryGain = now.dryGain; old.outputGain = now.outputGain;
    old.smoothTime = now.smoothTime; old.bypass = now.bypass;
    old.duckAmountDb = now.duckAmountDb; old.duckThresholdDb = now.duckThresholdDb; old.duckReleaseMs = now.duckReleaseMs;
    old.swing = now.swing; old.fastTanh = now.fastTanh; old.freeze = now.freeze;
    old.hostPlaying = now.hostPlaying; old.hostPpq = now.hostPpq;
    return old;
}

// Two taps; each variant turns on a different set of features. Saturate is on in several, with
// Filters inside the loop (the default), the case P6-DELAY-2 shares.
DelayDsp::Targets variantTargets (int variant)
{
    DelayDsp::Targets t;
    t.taps[0].used = true;
    t.taps[0].feedback = 0.6;
    t.taps[0].lowpassHz = 6000.0;
    t.taps[0].modDepthCents = 12.0;
    t.taps[1].used = true;
    t.taps[1].noteMode = false;
    t.taps[1].lengthMs = 230.0;
    t.taps[1].feedback = 0.4;
    t.taps[1].pan = -0.5;
    t.dryGain = 0.7;

    switch (variant)
    {
        case 1: t.taps[0].saturate = true; t.taps[0].feedback = 1.05; t.taps[1].saturate = true; t.fastTanh = true; break;
        case 2: t.taps[0].saturate = true; t.taps[0].filtersInLoop = false; t.taps[1].bits = 10.0; t.taps[1].saturate = true; break;
        case 3: t.taps[0].character = DelayDsp::tape; t.taps[0].saturate = true; t.taps[1].character = DelayDsp::bbd; t.duckAmountDb = 12.0; break;
        case 4: t.taps[0].reverse = true; t.taps[0].saturate = true; t.taps[1].pitchSemitones = 7.0; t.taps[1].modRandom = 1.0; break;
        case 5: t.smoothTime = false; t.taps[1].diffusion = 0.5; t.taps[1].modDepthCents = 20.0; t.taps[0].pingPong = true; break;
        default: break;
    }

    return t;
}

// Settings moved while it plays: Mod rate, Random, Character Amount, Duck's threshold, Saturate.
void moveSettings (DelayDsp::Targets& t, int step)
{
    t.taps[0].modRateHz = step % 2 == 0 ? 0.8 : 3.0;
    t.taps[1].modRandom = step % 3 == 0 ? 0.3 : 0.9;
    t.taps[0].characterAmount = step % 2 == 0 ? 0.2 : 0.9;
    t.duckThresholdDb = step % 2 == 0 ? -30.0 : -12.0;
    t.taps[1].saturate = step % 4 >= 2;
}

// Renders a variant through today's engine at a revision and v1.7.4's in 300-sample blocks, with
// noise, changing the settings at four points when `moving`. Returns the samples that differ.
long long differences (int variant, int revision, bool moving)
{
    auto now = variantTargets (variant);
    now.dspRevision = revision;

    LegacyDelayV174Dsp legacy;
    DelayDsp current;
    legacy.prepare (rate);
    current.prepare (rate);
    legacy.snapToTargets (toLegacy (now));
    current.snapToTargets (now);

    std::mt19937 random (29);
    std::uniform_real_distribution<float> noise (-0.8f, 0.8f);
    Stereo a (96000);

    for (int i = 0; i < 30000; ++i)
        a.left[(size_t) i] = noise (random), a.right[(size_t) i] = noise (random);

    auto b = a;

    for (int start = 0, step = 0; start < a.size(); start += 300)
    {
        if (moving && (start == 18000 || start == 36000 || start == 54000 || start == 75000))
        {
            moveSettings (now, ++step);
            legacy.setTargets (toLegacy (now));
            current.setTargets (now);
        }

        const auto count = std::min (300, a.size() - start);
        float* first[] { a.left.data() + start, a.right.data() + start };
        float* second[] { b.left.data() + start, b.right.data() + start };
        legacy.process (first, 2, count);
        current.process (second, 2, count);
    }

    long long differing = 0;

    for (int i = 0; i < a.size(); ++i)
        differing += (a.left[(size_t) i] != b.left[(size_t) i] ? 1 : 0) + (a.right[(size_t) i] != b.right[(size_t) i] ? 1 : 0);

    return differing;
}

// The largest change from one sample to the next, from `from` on.
double worstStep (const std::vector<float>& x, int from)
{
    auto worst = 0.0;

    for (size_t i = (size_t) std::max (1, from); i < x.size(); ++i)
        worst = std::max (worst, std::abs ((double) x[i] - (double) x[i - 1]));

    return worst;
}

// One 20 ms tap, wet only, on a 1 kHz tone at -6 dBFS; `change` moves its settings at 0.3 s.
template <typename Change>
std::vector<float> renderTone (int revision, Change&& change)
{
    DelayDsp::Targets t;
    t.taps[0].used = true;
    t.taps[0].noteMode = false;
    t.taps[0].lengthMs = 20.0;
    t.dryGain = 0.0;
    t.dspRevision = revision;

    DelayDsp dsp;
    dsp.prepare (rate);
    change (t, false);
    dsp.snapToTargets (t);

    const auto numSamples = (int) (0.8 * rate);
    Stereo s (numSamples);

    for (int i = 0; i < numSamples; ++i)
        s.left[(size_t) i] = s.right[(size_t) i] = (float) (0.5 * std::sin (2.0 * pi * 1000.0 * i / rate));

    for (int start = 0; start < numSamples; start += 64)
    {
        if (start == 14400)
        {
            change (t, true);
            dsp.setTargets (t);
        }

        float* channels[] { s.left.data() + start, s.right.data() + start };
        dsp.process (channels, 2, std::min (64, numSamples - start));
    }

    return s.left;
}
} // namespace

TEST_CASE ("Delay P6: every project renders as v1.7.4, to the bit", "[delay][p6]")
{
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5);
    const auto moving = GENERATE (false, true);
    INFO ("variant " << variant << ", moving " << moving);
    CHECK (differences (variant, 0, moving) == 0);
}

TEST_CASE ("Delay P6: at revision 1, still settings render as v1.7.4, to the bit", "[delay][p6]")
{
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5);
    INFO ("variant " << variant);
    CHECK (differences (variant, DelayDsp::latestDspRevision, false) == 0);
}

TEST_CASE ("Delay P6-DELAY-1: at revision 1, moving Mod rate doesn't click", "[delay][p6]")
{
    // Depth 12 cents, Random 0, Rate jumping from 0.8 to 1.75 Hz: at revision 0 the read centre
    // jumps by about 72 samples, a click; at revision 1 it glides, so no step is much larger than
    // the tone's own (2 pi 1000 / 48000 x 0.5 = 0.0654). Model (docs/research/phase6/delay-model.py):
    // revision 0 15.1 times the tone's step, revision 1 1.07 times.
    const auto change = [] (DelayDsp::Targets& t, bool later)
    {
        t.taps[0].modDepthCents = 12.0;
        t.taps[0].modRandom = 0.0;
        t.taps[0].modRateHz = later ? 1.75 : 0.8;
    };

    const auto toneStep = 2.0 * pi * 1000.0 / rate * 0.5;
    const auto before = worstStep (renderTone (0, change), 4800);
    const auto after = worstStep (renderTone (DelayDsp::latestDspRevision, change), 4800);

    CAPTURE (toneStep, before, after);
    CHECK (before > 5.0 * toneStep);
    CHECK (after < 1.12 * toneStep);
}

TEST_CASE ("Delay P6-DELAY-1: at revision 1, moving Random doesn't click", "[delay][p6]")
{
    // Depth 30 cents at 0.5 Hz (a read swing of about 270 samples), Random 0 to 1. Model: revision
    // 0 10.8 times the tone's step, revision 1 1.20 times (the glide's own pitch change).
    const auto change = [] (DelayDsp::Targets& t, bool later)
    {
        t.taps[0].modDepthCents = 30.0;
        t.taps[0].modRateHz = 0.5;
        t.taps[0].modRandom = later ? 1.0 : 0.0;
    };

    const auto toneStep = 2.0 * pi * 1000.0 / rate * 0.5;
    const auto before = worstStep (renderTone (0, change), 4800);
    const auto after = worstStep (renderTone (DelayDsp::latestDspRevision, change), 4800);

    CAPTURE (toneStep, before, after);
    CHECK (before > 5.0 * toneStep);
    CHECK (after < 1.3 * toneStep);
}

TEST_CASE ("Delay P6-DELAY-6: at revision 1, Character Amount and Duck's threshold glide", "[delay][p6]")
{
    // Tape's Amount from 0 to 1 at once, and (separately) Duck at 12 dB with its threshold from
    // 0 to -40 dB on a steady tone: at revision 1 the tape glide steps the output no more than
    // the tone itself does, and the duck's change spreads over the glide.
    const auto tapeChange = [] (DelayDsp::Targets& t, bool later)
    {
        t.taps[0].character = DelayDsp::tape;
        t.taps[0].characterAmount = later ? 1.0 : 0.0;
    };

    const auto duckChange = [] (DelayDsp::Targets& t, bool later)
    {
        t.duckAmountDb = 12.0;
        t.duckThresholdDb = later ? -40.0 : 0.0;
    };

    // Tape: no step beyond the tone's own (2 pi 1000 / 48000 x 0.5 = 0.0654). Revision 0 jumps
    // straight to the darker Amount 1, so its steps are smaller still (run 46564865704: 0.0592 at
    // revision 0, 0.0650 at revision 1, the glide passing through the brighter settings).
    const auto toneStep = 2.0 * pi * 1000.0 / rate * 0.5;
    const auto tapeBefore = worstStep (renderTone (0, tapeChange), 14400);
    const auto tapeAfter = worstStep (renderTone (DelayDsp::latestDspRevision, tapeChange), 14400);
    CAPTURE (toneStep, tapeBefore, tapeAfter);
    CHECK (tapeAfter <= 1.02 * toneStep);

    // The duck: the output's level 2 ms after the change. At revision 0 the gain has already
    // moved most of its way (Duck's own 1 ms attack); at revision 1 the threshold is still
    // gliding, so less of it has.
    const auto levelAt = [] (const std::vector<float>& x, int from)
    {
        auto peak = 0.0;

        for (int i = from; i < from + 96; ++i)
            peak = std::max (peak, std::abs ((double) x[(size_t) i]));

        return peak;
    };

    const auto duckBefore = renderTone (0, duckChange);
    const auto duckAfter = renderTone (DelayDsp::latestDspRevision, duckChange);
    const auto steady = levelAt (duckBefore, 13000);
    const auto early0 = levelAt (duckBefore, 14400 + 96);
    const auto early1 = levelAt (duckAfter, 14400 + 96);
    const auto late0 = levelAt (duckBefore, 30000);
    const auto late1 = levelAt (duckAfter, 30000);

    CAPTURE (steady, early0, early1, late0, late1);
    CHECK (early1 > early0);
    CHECK (std::abs (late1 - late0) < 1.0e-3 * steady);
}

TEST_CASE ("delay p6 cpu measurement", "[.measure]")
{
    // Four saturated taps, Filters inside the loop (the default): P6-DELAY-2's case.
    constexpr int blockSize = 128, runs = 5;
    const auto numSamples = (int) (4.0 * rate);

    DelayDsp::Targets t;

    for (int tap = 0; tap < 4; ++tap)
    {
        t.taps[(size_t) tap].used = true;
        t.taps[(size_t) tap].saturate = true;
        t.taps[(size_t) tap].feedback = 0.7;
        t.taps[(size_t) tap].noteMode = false;
        t.taps[(size_t) tap].lengthMs = 100.0 + 70.0 * tap;
    }

    std::mt19937 random (3);
    std::uniform_real_distribution<float> noise (-0.5f, 0.5f);
    Stereo input (numSamples);

    for (int i = 0; i < numSamples; ++i)
        input.left[(size_t) i] = input.right[(size_t) i] = noise (random);

    const auto measure = [&] <typename Dsp, typename Targets> (const Targets& targets)
    {
        std::vector<double> results;

        for (int r = 0; r < runs; ++r)
        {
            Dsp dsp;
            dsp.prepare (rate);
            dsp.snapToTargets (targets);
            auto s = input;
            std::chrono::duration<double> spent {};

            for (int start = 0; start + blockSize <= numSamples; start += blockSize)
            {
                float* channels[] { s.left.data() + start, s.right.data() + start };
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

    const auto old = measure.template operator()<LegacyDelayV174Dsp> (toLegacy (t));
    const auto now = measure.template operator()<DelayDsp> (t);

    std::printf ("delay p6 cpu (median of 5, 48 kHz, 128 samples, stereo), 4 saturated taps: v1.7.4 %.3f %%; today %.3f %% (%+.0f %%)\n",
                 old, now, 100.0 * (now / old - 1.0));
    SUCCEED();
}
