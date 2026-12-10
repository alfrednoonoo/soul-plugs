// Phase 6 round 2 for Soul Delay (docs/phase6-design/delay.md): revision 2's smooth random drift
// in Motion (P6-DELAY-S1), Flutter (P6-DELAY-8) and Nudge repeats off the grid (P6-DELAY-S2). The
// numbers were run first through a model of this engine's own noise (the As built in the note).

#include "DelayDsp.h"
#include "DelayProcessor.h"

#include <juce_dsp/juce_dsp.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <numbers>
#include <random>
#include <set>
#include <vector>

namespace
{
constexpr double rate = 48000.0;

// One tap in ms mode, wet only, at the given revision.
DelayDsp::Targets oneTap (double ms, int revision)
{
    DelayDsp::Targets targets;
    targets.taps[0].used = true;
    targets.taps[0].noteMode = false;
    targets.taps[0].lengthMs = ms;
    targets.dryGain = 0.0;
    targets.dspRevision = revision;
    return targets;
}

// Runs the engine one sample at a time on silence and hands each sample's index to `read`.
template <typename Read>
void runSamples (DelayDsp& dsp, int numSamples, Read&& read)
{
    float left = 0.0f, right = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        left = right = 0.0f;
        float* channels[] { &left, &right };
        dsp.process (channels, 2, 1);
        read (i);
    }
}

// Motion's pitch in cents for each sample: the read moving back s samples a sample plays at 1 - s.
std::vector<double> motionPitch (double rateHz, double depthCents, double random, int revision, double seconds)
{
    auto targets = oneTap (500.0, revision);
    targets.taps[0].modRateHz = rateHz;
    targets.taps[0].modDepthCents = depthCents;
    targets.taps[0].modRandom = random;

    DelayDsp dsp;
    dsp.prepare (rate);
    dsp.snapToTargets (targets);

    const auto numSamples = (int) (seconds * rate);
    std::vector<double> offsets ((size_t) numSamples);
    runSamples (dsp, numSamples, [&] (int i) { offsets[(size_t) i] = dsp.getMotionSamples (0); });

    std::vector<double> pitch;
    pitch.reserve (offsets.size());

    for (size_t i = 1; i < offsets.size(); ++i)
        pitch.push_back (-1200.0 * std::log2 (1.0 - (offsets[i] - offsets[i - 1])));

    return pitch;
}

double peakOf (const std::vector<double>& x)
{
    auto peak = 0.0;

    for (const auto v : x)
        peak = std::max (peak, std::abs (v));

    return peak;
}

double largestStep (const std::vector<double>& x)
{
    auto worst = 0.0;

    for (size_t i = 1; i < x.size(); ++i)
        worst = std::max (worst, std::abs (x[i] - x[i - 1]));

    return worst;
}

std::vector<float> renderTone (const DelayDsp::Targets& targets, double seconds)
{
    DelayDsp dsp;
    dsp.prepare (rate);
    dsp.snapToTargets (targets);

    const auto numSamples = (int) (seconds * rate);
    std::vector<float> left ((size_t) numSamples), right ((size_t) numSamples);

    for (int i = 0; i < numSamples; ++i)
        left[(size_t) i] = right[(size_t) i] = (float) (0.5 * std::sin (2.0 * std::numbers::pi * 440.0 * i / rate));

    for (int start = 0; start < numSamples; start += 256)
    {
        float* channels[] { left.data() + start, right.data() + start };
        dsp.process (channels, 2, std::min (256, numSamples - start));
    }

    left.insert (left.end(), right.begin(), right.end());
    return left;
}
} // namespace

// P6-DELAY-S1 -------------------------------------------------------------------------------

TEST_CASE ("Delay round 2 S1: Random 100 % never jumps in pitch", "[delay][p6r2]")
{
    // Model: today's single one-pole jumps up to 17.7 cents in a sample; revision 2's largest
    // change is 0.006 cents at 0.8 Hz and 0.085 at 10 Hz.
    const auto rateHz = GENERATE (0.8, 10.0);
    CAPTURE (rateHz);

    const auto today = largestStep (motionPitch (rateHz, 10.0, 1.0, 1, 30.0));
    const auto revised = largestStep (motionPitch (rateHz, 10.0, 1.0, 2, 30.0));

    CAPTURE (today, revised);
    CHECK (today > 1.0);
    CHECK (revised < 1.0);
}

TEST_CASE ("Delay round 2 S1: Random 100 % peaks within 10 % of Depth", "[delay][p6r2]")
{
    // Model with this engine's noise, one minute: peaks 7.36 (0.1 Hz) to 11.07 x 0.81 / 0.82 =
    // 10.94 cents (0.3 to 10 Hz), Depth 10.
    const auto rateHz = GENERATE (0.1, 0.3, 0.8, 3.0, 10.0);
    CAPTURE (rateHz);

    const auto peak = peakOf (motionPitch (rateHz, 10.0, 1.0, 2, 60.0));
    CAPTURE (peak);
    CHECK (peak <= 11.0);
    CHECK (peak > 5.0);
}

TEST_CASE ("Delay round 2 S1: Random 0 renders the sine, to the bit", "[delay][p6r2]")
{
    auto targets = oneTap (120.0, 1);
    targets.taps[0].modDepthCents = 12.0;
    targets.taps[0].modRateHz = 0.6;
    targets.taps[0].modRandom = 0.0;
    targets.taps[0].feedback = 0.5;

    const auto before = renderTone (targets, 3.0);
    targets.dspRevision = 2;
    CHECK (renderTone (targets, 3.0) == before);
}

TEST_CASE ("Delay round 2 S1: Random 30 % at revision 2 differs from revision 1", "[delay][p6r2]")
{
    auto targets = oneTap (120.0, 1);
    targets.taps[0].modDepthCents = 12.0;
    targets.taps[0].modRateHz = 0.6;
    targets.taps[0].modRandom = 0.3;

    const auto before = renderTone (targets, 2.0);
    targets.dspRevision = 2;
    CHECK (renderTone (targets, 2.0) != before);
}

// P6-DELAY-8 --------------------------------------------------------------------------------

TEST_CASE ("Delay round 2 Flutter: its pitch sits between 5 and 15 Hz", "[delay][p6r2]")
{
    // Model: Welch peak 7.5 Hz, 76 % of the energy in 5 to 15 Hz, 2.3 % above 30 Hz, rms 2.83
    // cents (the soft limit and the band-pass's shape take it under 3).
    auto targets = oneTap (300.0, 2);
    targets.taps[0].flutter = 1.0;

    DelayDsp dsp;
    dsp.prepare (rate);
    dsp.snapToTargets (targets);

    // One value per 16-sample step (3 kHz), 90 s.
    constexpr int step = 16;
    const auto stepRate = rate / step;
    const auto steps = (int) (90.0 * stepRate);
    std::vector<double> displacement ((size_t) steps);
    float left[step] {}, right[step] {};

    for (int k = 0; k < steps; ++k)
    {
        std::fill (std::begin (left), std::end (left), 0.0f);
        std::fill (std::begin (right), std::end (right), 0.0f);
        float* channels[] { left, right };
        dsp.process (channels, 2, step);
        displacement[(size_t) k] = dsp.getFlutterSamples (0);
    }

    // The pitch, in cents, from the read's slope.
    std::vector<double> pitch;

    for (size_t k = 1; k < displacement.size(); ++k)
        pitch.push_back (-(displacement[k] - displacement[k - 1]) / step * 1200.0 / std::numbers::ln2);

    double sum = 0.0;

    for (const auto p : pitch)
        sum += p * p;

    const auto rms = std::sqrt (sum / (double) pitch.size());

    // Welch: 2^14-point Hann segments, half overlapping.
    constexpr int order = 14, size = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<double> power (size / 2 + 1, 0.0);
    std::vector<float> buffer (2 * size);

    for (size_t start = 0; start + size <= pitch.size(); start += size / 2)
    {
        std::fill (buffer.begin(), buffer.end(), 0.0f);

        for (int i = 0; i < size; ++i)
            buffer[(size_t) i] = (float) (pitch[start + (size_t) i] * (0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * i / size)));

        fft.performFrequencyOnlyForwardTransform (buffer.data());

        for (int i = 0; i <= size / 2; ++i)
            power[(size_t) i] += (double) buffer[(size_t) i] * (double) buffer[(size_t) i];
    }

    double total = 0.0, inBand = 0.0, above = 0.0, best = 0.0, bestHz = 0.0;

    for (int i = 1; i <= size / 2; ++i)
    {
        const auto hz = i * stepRate / size;
        total += power[(size_t) i];

        if (hz >= 5.0 && hz < 15.0)
            inBand += power[(size_t) i];

        if (hz >= 30.0)
            above += power[(size_t) i];

        if (power[(size_t) i] > best)
        {
            best = power[(size_t) i];
            bestHz = hz;
        }
    }

    CAPTURE (rms, bestHz, inBand / total, above / total);
    CHECK (rms > 2.4);
    CHECK (rms < 3.3);
    CHECK (bestHz >= 5.0);
    CHECK (bestHz <= 15.0);
    CHECK (inBand / total > 0.65);
    CHECK (above / total < 0.05);
}

TEST_CASE ("Delay round 2 Flutter: the read never comes ahead of the tap's time", "[delay][p6r2]")
{
    // The displacement, lead included, stays within 0 and twice the lead (0.5 ms). Model: the
    // movement reaches 5 to 6.4 samples either way at 48 kHz against a 24-sample lead.
    const auto sampleRate = GENERATE (44100.0, 96000.0, 192000.0);
    CAPTURE (sampleRate);

    auto targets = oneTap (300.0, 2);
    targets.taps[0].flutter = 1.0;
    targets.taps[1] = targets.taps[0];
    targets.taps[1].lengthMs = 40.0;

    DelayDsp dsp;
    dsp.prepare (sampleRate);
    dsp.snapToTargets (targets);

    const auto lead = DelayDsp::flutterLeadMs * 0.001 * sampleRate;
    const auto blocks = (int) (120.0 * sampleRate / 64.0);
    std::vector<float> left (64), right (64);
    double lowest = 1.0e9, highest = -1.0e9, furthest = 0.0;

    for (int b = 0; b < blocks; ++b)
    {
        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
        float* channels[] { left.data(), right.data() };
        dsp.process (channels, 2, 64);

        for (int tap = 0; tap < 2; ++tap)
        {
            const auto d = dsp.getFlutterSamples (tap);
            lowest = std::min (lowest, d);
            highest = std::max (highest, d);
            furthest = std::max (furthest, std::abs (d - lead));
        }
    }

    CAPTURE (lead, lowest, highest, furthest);
    CHECK (lowest >= 0.0);
    CHECK (highest <= 2.0 * lead);
    CHECK (furthest < 0.5 * lead);   // the soft limit and the leak keep it well inside
}

TEST_CASE ("Delay round 2 Flutter: 0 is the tap as it was, and turning it on changes the repeats", "[delay][p6r2]")
{
    auto targets = oneTap (120.0, 2);
    targets.taps[0].feedback = 0.4;

    const auto off = renderTone (targets, 2.0);
    targets.taps[0].flutter = 0.0;
    CHECK (renderTone (targets, 2.0) == off);

    targets.taps[0].flutter = 0.3;
    CHECK (renderTone (targets, 2.0) != off);
}

// P6-DELAY-S2 -------------------------------------------------------------------------------

namespace
{
DelayDsp::Targets gridTaps (bool offGrid)
{
    // 1/8, 1/4, 3/8 and 1/2 at 120 BPM, and a 30 ms tap.
    DelayDsp::Targets targets;
    const double lengths[] { 250.0, 500.0, 750.0, 1000.0, 30.0 };

    for (size_t t = 0; t < 5; ++t)
    {
        targets.taps[t].used = true;
        targets.taps[t].noteMode = false;
        targets.taps[t].lengthMs = lengths[t];
    }

    targets.offGrid = offGrid;
    targets.dspRevision = 2;
    return targets;
}

std::vector<int> delaysFor (const DelayDsp::Targets& targets, double sampleRate)
{
    DelayDsp dsp;
    dsp.prepare (sampleRate);
    dsp.snapToTargets (targets);

    std::vector<int> delays;

    for (int t = 0; t < 5; ++t)
        delays.push_back (dsp.getDelaySamples (t));

    return delays;
}

int collisions (const std::vector<int>& delays, double sampleRate)
{
    std::map<long long, std::set<int>> hits;
    const auto limit = (long long) (4.0 * sampleRate);

    for (int t = 0; t < (int) delays.size(); ++t)
        for (long long at = delays[(size_t) t]; at <= limit; at += delays[(size_t) t])
            hits[at].insert (t);

    int count = 0;

    for (const auto& [at, taps] : hits)
        count += taps.size() > 1 ? 1 : 0;

    return count;
}
} // namespace

TEST_CASE ("Delay round 2 S2: the model's table at 48 kHz", "[delay][p6r2]")
{
    CHECK (delaysFor (gridTaps (false), rate) == std::vector<int> { 12000, 24000, 36000, 48000, 1440 });
    CHECK (delaysFor (gridTaps (true), rate) == std::vector<int> { 12007, 24001, 35999, 48017, 1439 });

    // Model: 11 shared samples in the first 4 s today, none nudged.
    CHECK (collisions (delaysFor (gridTaps (false), rate), rate) == 11);
    CHECK (collisions (delaysFor (gridTaps (true), rate), rate) == 0);
}

TEST_CASE ("Delay round 2 S2: no tap moves more than 1 ms, and repeats never land together", "[delay][p6r2]")
{
    const auto sampleRate = GENERATE (44100.0, 88200.0, 96000.0, 192000.0);
    CAPTURE (sampleRate);

    const auto grid = delaysFor (gridTaps (false), sampleRate);
    const auto nudged = delaysFor (gridTaps (true), sampleRate);

    for (size_t t = 0; t < grid.size(); ++t)
    {
        CAPTURE (t, grid[t], nudged[t]);
        CHECK (std::abs (nudged[t] - grid[t]) <= (int) (0.001 * sampleRate));
    }

    CHECK (collisions (nudged, sampleRate) == 0);
}

TEST_CASE ("Delay round 2 S2: off is the delay as it was, to the bit", "[delay][p6r2]")
{
    auto targets = oneTap (250.0, 2);
    targets.taps[0].feedback = 0.5;

    const auto off = renderTone (targets, 1.0);
    targets.offGrid = false;
    CHECK (renderTone (targets, 1.0) == off);

    targets.offGrid = true;
    CHECK (renderTone (targets, 1.0) != off);
}

TEST_CASE ("Delay round 2: nearestPrime", "[delay][p6r2]")
{
    CHECK (DelayDsp::nearestPrime (12000, 48) == 12007);
    CHECK (DelayDsp::nearestPrime (1440, 48) == 1439);
    CHECK (DelayDsp::nearestPrime (1, 48) == 2);
    CHECK (DelayDsp::nearestPrime (7, 48) == 7);
    CHECK (DelayDsp::nearestPrime (24, 0) == 24);   // no prime within the limit: unchanged
}

// The plug-in ---------------------------------------------------------------------------------

TEST_CASE ("Delay round 2: Flutter and Nudge are appended, and new instances run revision 2", "[delay][p6r2]")
{
    DelayProcessor processor;
    const auto& parameters = processor.getParameters();
    const auto indexOf = [&] (const juce::String& id)
    {
        for (int i = 0; i < parameters.size(); ++i)
            if (const auto* p = dynamic_cast<const juce::RangedAudioParameter*> (parameters[i]); p != nullptr && p->getParameterID() == id)
                return i;

        return -1;
    };

    CHECK (indexOf ("offGrid") == parameters.size() - 1);
    CHECK (indexOf ("t16flutter") == parameters.size() - 2);
    CHECK (indexOf ("t1flutter") == parameters.size() - 1 - delay::maxTaps);
    CHECK (indexOf ("t1flutter") > indexOf ("t16pitch"));
    CHECK (processor.getDspRevision() == 2);
    CHECK (DelayDsp::latestDspRevision == 2);
}

TEST_CASE ("delay round 2 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, runs = 5;
    const auto numSamples = (int) (4.0 * rate);

    std::mt19937 random (3);
    std::uniform_real_distribution<float> noise (-0.5f, 0.5f);
    std::vector<float> input ((size_t) numSamples);

    for (auto& sample : input)
        sample = noise (random);

    const auto measure = [&] (const DelayDsp::Targets& targets)
    {
        std::vector<double> results;

        for (int r = 0; r < runs; ++r)
        {
            DelayDsp dsp;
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

    // Four Tape Echo taps, Random 100 %.
    DelayDsp::Targets t;

    for (int tap = 0; tap < 4; ++tap)
    {
        auto& spec = t.taps[(size_t) tap];
        spec.used = true;
        spec.noteMode = false;
        spec.lengthMs = 150.0 + 90.0 * tap;
        spec.feedback = 0.45;
        spec.character = DelayDsp::tape;
        spec.modDepthCents = 12.0;
        spec.modRateHz = 0.6;
        spec.modRandom = 1.0;
    }

    t.dspRevision = 1;
    const auto revision1 = measure (t);
    t.dspRevision = 2;
    const auto revision2 = measure (t);

    for (auto& spec : t.taps)
        spec.flutter = 1.0;

    const auto flutter = measure (t);
    t.offGrid = true;
    const auto nudged = measure (t);

    std::printf ("delay round 2 cpu (median of 5, 48 kHz, 128 samples, stereo), 4 Tape taps, Random 100 %%: revision 1 %.3f %%, "
                 "revision 2 %.3f %%, + Flutter 100 %% %.3f %%, + off the grid %.3f %%\n",
                 revision1, revision2, flutter, nudged);
}
