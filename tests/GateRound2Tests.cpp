// Phase 6 round 2: Soul Gate's revision 2 (GATE-S1, S2, S3, GATE-8) and the appended Knee, Hit decay,
// Filter slope and Lookahead length (docs/phase6-design/gate.md). The numbers come from
// docs/phase6-design/gate-model.py.

#include "CompCpuReference.h"
#include "GateDsp.h"
#include "GateProcessor.h"

#include <catch2/catch_approx.hpp>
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

using Signal = std::vector<float>;

// The gate over a main input and, if given, a sidechain key (Detector input on the sidechain), both
// stereo with the same signal on each side, in 256-sample blocks. Returns the left output.
Signal run (GateDsp::Targets t, const Signal& main, const Signal* key = nullptr)
{
    GateDsp dsp;
    dsp.prepare (rate);
    dsp.snapToTargets (t);

    auto left = main, right = main;
    auto keyLeft = key != nullptr ? *key : Signal (main.size(), 0.0f);
    auto keyRight = keyLeft;
    const auto n = (int) main.size();

    for (int start = 0; start < n; start += 256)
    {
        float* channels[] { left.data() + start, right.data() + start };
        const float* side[] { keyLeft.data() + start, keyRight.data() + start };
        dsp.setTargets (t);
        dsp.process (channels, 2, key != nullptr ? side : nullptr, key != nullptr ? 2 : 0, std::min (256, n - start), nullptr);
    }

    return left;
}

GateDsp::Targets keyed (int revision)
{
    GateDsp::Targets t;
    t.detector = GateDsp::sideLR;
    t.dspRevision = revision;
    return t;
}

Signal constant (double seconds, float value)
{
    return Signal ((size_t) std::lround (seconds * rate), value);
}

// A key of 1.0 over each [from, to) in seconds, 0 elsewhere.
Signal bursts (double seconds, std::initializer_list<std::pair<double, double>> spans, float level = 1.0f)
{
    auto key = constant (seconds, 0.0f);

    for (const auto& [from, to] : spans)
        for (auto i = (size_t) std::lround (from * rate); i < (size_t) std::lround (to * rate) && i < key.size(); ++i)
            key[i] = level;

    return key;
}

double rmsDb (const Signal& x, size_t from, size_t to)
{
    auto sum = 0.0;

    for (auto i = from; i < to; ++i)
        sum += (double) x[i] * (double) x[i];

    return 10.0 * std::log10 (std::max (sum / (double) (to - from), 1.0e-30));
}

Signal sine (double hz, double amplitude, double seconds)
{
    Signal x ((size_t) std::lround (seconds * rate));

    for (size_t i = 0; i < x.size(); ++i)
        x[i] = (float) (amplitude * std::sin (2.0 * pi * hz * (double) i / rate));

    return x;
}

// Samples from the first gain under 1 after `after` until the gain is at or under `level`.
double releaseMs (const Signal& gain, size_t after, double level)
{
    auto start = after;

    while (start < gain.size() && gain[start] >= 1.0f)
        ++start;

    auto end = start;

    while (end < gain.size() && gain[end] > level)
        ++end;

    return 1000.0 * (double) (end - start) / rate;
}
} // namespace

// GATE-S1 --------------------------------------------------------------------------------------

TEST_CASE ("Gate round 2 S1: the gate opens in linear gain, so the hit comes through sooner", "[gate][round2]")
{
    // Main 1.0 (so the output is the gain), the key on at 0.1 s; Attack 5 ms, Range -inf. -20 dB is
    // reached 1.04 ms after the opening in the model, 3.67 ms today.
    const auto timeTo20 = [] (int revision)
    {
        auto t = keyed (revision);
        t.attackMs = 5.0;
        const auto key = bursts (0.3, { { 0.1, 0.3 } });
        const auto gain = run (t, constant (0.3, 1.0f), &key);

        const auto onset = (size_t) std::lround (0.1 * rate);
        auto i = onset;

        while (i < gain.size() && gain[i] < 0.1f)
            ++i;

        return 1000.0 * (double) (i - onset) / rate;
    };

    const auto revised = timeTo20 (2), today = timeTo20 (1);
    INFO ("-20 dB after " << revised << " ms in revision 2, " << today << " ms in revision 1");
    CHECK (revised < 1.1);
    CHECK (today > 3.0);
}

TEST_CASE ("Gate round 2 S1: a retrigger during the release goes on from the gain it has", "[gate][round2]")
{
    // A second burst half-way through a 100 ms release, Attack 5 ms, Hold 0, Range -inf, in Level,
    // Transient and Duck. Without the mapping the gain would jump from about 0.01 to 0.5 in a
    // sample; with it no step is larger than the attack's own steepest, pi / 2 / 240.
    const auto mode = GENERATE (0, 1, 2);   // Level, Transient, Duck

    auto t = keyed (2);
    t.attackMs = 5.0;
    t.holdMs = 0.0;
    t.releaseMs = 100.0;
    t.transient = mode == 1;
    t.duck = mode == 2;

    // Level and Duck: the release starts 25 ms (the held level) after the key stops, at 0.175 s.
    // Transient: it starts once open, 5 ms after each hit.
    const auto key = mode == 1 ? bursts (0.5, { { 0.1, 0.105 }, { 0.16, 0.165 } }) : bursts (0.5, { { 0.1, 0.15 }, { 0.225, 0.3 } });
    const auto gain = run (t, constant (0.5, 1.0f), &key);
    const auto second = (size_t) std::lround ((mode == 1 ? 0.16 : 0.225) * rate);

    INFO ("mode " << mode << ": gain " << gain[second - 1] << " before the second burst");
    CHECK (gain[second - 1] > 0.001f);
    CHECK (gain[second - 1] < 0.5f);

    auto largest = 0.0;

    for (size_t i = 1; i < gain.size(); ++i)
        largest = std::max (largest, std::abs ((double) gain[i] - (double) gain[i - 1]));

    INFO ("the largest step " << largest);
    CHECK (largest < 0.0075);
}

// GATE-S2 --------------------------------------------------------------------------------------

TEST_CASE ("Gate round 2 S2: Noise follows the gate's own gain", "[gate][round2]")
{
    // Three renders with the same noise: the gate always open (the noise itself), the bursts with a
    // silent main (the noise times the open amount), and the bursts on a main of 1.0 (the gain).
    const auto rangeDb = GENERATE (-200.0, -20.0);
    const auto seconds = 0.6;
    const auto key = bursts (seconds, { { 0.1, 0.15 } });

    const auto render = [&] (int revision, bool noise, bool open, float mainLevel)
    {
        auto t = keyed (revision);
        t.rangeDb = rangeDb;
        t.noiseGain = noise ? 1.0 : 0.0;
        const auto always = constant (seconds, 1.0f);
        return run (t, constant (seconds, mainLevel), open ? &always : &key);
    };

    for (const auto revision : { 2, 1 })
    {
        const auto whiteNoise = render (revision, true, true, 0.0f);
        const auto scaled = render (revision, true, false, 0.0f);
        const auto gain = render (revision, false, false, 1.0f);

        auto largestMiss = 0.0;
        auto ahead = 0.0;   // how far the open amount runs ahead of the gain's share

        const auto floor = rangeDb <= GateDsp::rangeFloorDb ? 0.0 : std::pow (10.0, rangeDb / 20.0);

        for (auto i = (size_t) std::lround (0.12 * rate); i < whiteNoise.size(); ++i)
        {
            if (std::abs (whiteNoise[i]) < 0.05f)
                continue;

            const auto amount = (double) scaled[i] / (double) whiteNoise[i];
            const auto share = ((double) gain[i] - floor) / (1.0 - floor);
            largestMiss = std::max (largestMiss, std::abs (amount - share));
            ahead = std::max (ahead, amount - share);
        }

        INFO ("Range " << rangeDb << " dB, revision " << revision << ": largest miss " << largestMiss);

        if (revision == 2)
        {
            CHECK (largestMiss < 1.0e-5);

            // Shut, the noise is exactly 0 at any Range.
            for (auto i = (size_t) std::lround (0.5 * rate); i < scaled.size(); ++i)
                REQUIRE (scaled[i] == 0.0f);
        }
        else
        {
            CHECK (ahead > 0.1);   // today's Noise tails on after the audio
        }
    }
}

// GATE-S3 --------------------------------------------------------------------------------------

TEST_CASE ("Gate round 2 S3: -inf releases as -79 dB does, and ends in exact silence", "[gate][round2]")
{
    // Release 100 ms, from its start to -40 dB: -79 dB 50.4 ms, -inf 50.0 (39.2 today).
    const auto measure = [] (int revision, double rangeDb, Signal* out = nullptr)
    {
        auto t = keyed (revision);
        t.rangeDb = rangeDb;
        t.releaseMs = 100.0;
        const auto key = bursts (0.5, { { 0.05, 0.1 } });
        const auto gain = run (t, constant (0.5, 1.0f), &key);

        if (out != nullptr)
            *out = gain;

        return releaseMs (gain, (size_t) std::lround (0.1 * rate), 0.01);
    };

    Signal shut;
    const auto at79 = measure (2, -79.0), atInf = measure (2, -200.0, &shut), today = measure (1, -200.0);

    INFO ("-79 dB " << at79 << " ms, -inf " << atInf << " ms, -inf in revision 1 " << today << " ms");
    CHECK (std::abs (atInf - at79) < 1.0);
    CHECK (std::abs (atInf - 50.0) < 0.5);
    CHECK (today < 42.0);
    CHECK (shut.back() == 0.0f);
}

// GATE-S5 --------------------------------------------------------------------------------------

TEST_CASE ("Gate round 2 S5: the expander's soft knee", "[gate][round2]")
{
    // The steady gain with the key at a level re Threshold (-20 dB), against the model's curve.
    struct Case { double ratio, kneeDb, overDb, gainDb; };

    for (const auto& c : { Case { 2.0, 10.0, 0.0, -1.25 }, Case { 2.0, 10.0, 2.5, -0.3125 }, Case { 2.0, 10.0, -10.0, -10.0 },
                           Case { 4.0, 10.0, 0.0, -3.75 }, Case { 2.0, 0.0, -2.0, -2.0 }, Case { 2.0, 0.0, 0.0, 0.0 } })
    {
        auto t = keyed (2);
        t.thresholdDb = -20.0;
        t.ratio = c.ratio;
        t.kneeDb = c.kneeDb;

        const auto key = constant (1.0, (float) std::pow (10.0, (-20.0 + c.overDb) / 20.0));
        const auto gain = run (t, constant (1.0, 1.0f), &key);
        const auto gainDb = 20.0 * std::log10 (std::max ((double) gain.back(), 1.0e-12));

        INFO ("ratio " << c.ratio << ", knee " << c.kneeDb << " dB, " << c.overDb << " dB re Threshold: " << gainDb << " dB");
        CHECK (std::abs (gainDb - c.gainDb) < 0.02);
    }
}

TEST_CASE ("Gate round 2 S5: Knee 0 is the hard knee, to the bit", "[gate][round2]")
{
    const auto revision = GENERATE (0, 1, 2);
    auto t = keyed (revision);
    t.ratio = 2.0;
    t.thresholdDb = -30.0;

    const auto key = sine (80.0, 0.05, 0.5);
    const auto plain = run (t, sine (1000.0, 0.3, 0.5), &key);

    t.kneeDb = 0.0;
    t.hitDecay = 0.0;
    t.detectorSlope = 12;
    t.lookaheadLengthMs = GateDsp::lookaheadMs;
    CHECK (run (t, sine (1000.0, 0.3, 0.5), &key) == plain);
}

// GATE-11 and GATE-8 -----------------------------------------------------------------------------

TEST_CASE ("Gate round 2 GATE-11: steeper detector filters", "[gate][round2]")
{
    // Preview plays the detector: a 100 Hz tone under a 400 Hz Highpass is heard at -24.1, -48.2
    // and -96.3 dB.
    struct Case { int slope; double db; };

    for (const auto& c : { Case { 12, -24.1 }, Case { 24, -48.2 }, Case { 48, -96.3 } })
    {
        GateDsp::Targets t;
        t.dspRevision = 2;
        t.preview = true;
        t.highpassHz = 400.0;
        t.detectorSlope = c.slope;

        const auto in = sine (100.0, 0.5, 1.5);
        const auto out = run (t, in);
        const auto heard = rmsDb (out, 48000, 72000) - rmsDb (in, 48000, 72000);

        INFO (c.slope << " dB/oct: heard at " << heard << " dB");

        if (c.slope < 48)
            CHECK (std::abs (heard - c.db) < 0.5);
        else
            CHECK (heard < -90.0);
    }
}

TEST_CASE ("Gate round 2 GATE-8: De-bleed doesn't count a wanted tone near the corner as bleed", "[gate][round2]")
{
    // A 480 Hz tone (1.2 x a 400 Hz Highpass), 1.5 dB over Threshold after the filter, De-bleed
    // 100 %. Revision 2's complementary output is quieter than the tone at every slope, so the gate
    // opens; revision 1 heard the input less the filtered as 2.7 dB louder, and stayed shut.
    const auto slope = GENERATE (12, 24, 48);
    const auto heardDb = slope == 12 ? -1.709 : slope == 24 ? -0.908 : -0.229;   // the Highpass at 1.2 x

    const auto render = [&] (int revision)
    {
        GateDsp::Targets t;
        t.dspRevision = revision;
        t.highpassHz = 400.0;
        t.detectorSlope = slope;
        t.rmsMs = 30.0;
        t.deBleed = 1.0;
        t.thresholdDb = 20.0 * std::log10 (0.5 / std::sqrt (2.0)) + heardDb - 1.5;

        const auto in = sine (480.0, 0.5, 1.5);
        return rmsDb (run (t, in), 48000, 72000) - rmsDb (in, 48000, 72000);
    };

    const auto revised = render (2);
    INFO (slope << " dB/oct: revision 2 passes the tone at " << revised << " dB");
    CHECK (std::abs (revised) < 0.1);

    if (slope == 12)
        CHECK (render (1) < -60.0);
}

// GATE-10 --------------------------------------------------------------------------------------

TEST_CASE ("Gate round 2 GATE-10: Hit decay gives louder hits a longer release", "[gate][round2]")
{
    // Hits alternating at -6 and -18 dBFS, Hit decay 100 %, Release 100 ms: once the typical hit has
    // settled the loud ones release 2.01 x and the soft ones 0.46 x, a ratio of 4.37 (model).
    constexpr int hits = 24;
    constexpr double period = 0.62;

    auto t = keyed (2);
    t.releaseMs = 100.0;
    t.hitDecay = 1.0;

    auto key = constant (hits * period, 0.0f);

    for (int hit = 0; hit < hits; ++hit)
    {
        const auto level = hit % 2 == 0 ? 0.5f : 0.125f;

        for (auto i = (size_t) std::lround (hit * period * rate); i < (size_t) std::lround ((hit * period + 0.02) * rate); ++i)
            key[i] = level;
    }

    const auto gain = run (t, constant (hits * period, 1.0f), &key);
    const auto releaseOf = [&] (int hit) { return releaseMs (gain, (size_t) std::lround ((hit * period + 0.02) * rate), 0.01); };

    const auto loud = releaseOf (hits - 2), soft = releaseOf (hits - 1), first = releaseOf (0);
    INFO ("first " << first << " ms, loud " << loud << " ms, soft " << soft << " ms");
    CHECK (std::abs (first - 50.0) < 0.5);   // the first hit is the typical one
    CHECK (loud / soft == Catch::Approx (4.37).margin (0.1));

    // Off, the same render is revision 2's plain release.
    t.hitDecay = 0.0;
    const auto plain = run (t, constant (hits * period, 1.0f), &key);
    CHECK (std::abs (releaseMs (plain, (size_t) std::lround (((hits - 2) * period + 0.02) * rate), 0.01) - 50.0) < 0.5);
}

// GATE-14 --------------------------------------------------------------------------------------

TEST_CASE ("Gate round 2 GATE-14: a 10 ms lookahead", "[gate][round2]")
{
    GateDsp::Targets t;
    t.dspRevision = 2;
    t.lookahead = true;
    t.lookaheadLengthMs = 10.0;

    GateDsp dsp;
    dsp.prepare (rate);
    dsp.snapToTargets (t);
    CHECK (dsp.getLatencySamples() == 480);

    // The length changes through the switch's fade, as Lookahead does.
    t.lookaheadLengthMs = GateDsp::lookaheadMs;
    Signal left (256, 0.0f), right (256, 0.0f);

    for (int block = 0; block < 20; ++block)
    {
        float* channels[] { left.data(), right.data() };
        dsp.setTargets (t);
        dsp.process (channels, 2, nullptr, 0, 256, nullptr);
    }

    CHECK (dsp.getLatencySamples() == 2400);

    // Pre-open is limited to the length: a 20 ms Pre-open at 10 ms is 10 ms, so a 2 ms Velocity
    // window is 2 ms late.
    t.lookaheadLengthMs = 10.0;
    t.midi = true;
    t.velocityFromLevel = true;
    t.velocityWindowMs = 2.0;
    t.preOpenMs = 20.0;
    CHECK (GateDsp::noteLatenessMs (t) == Catch::Approx (2.0));
    t.preOpenMs = 5.0;
    CHECK (GateDsp::noteLatenessMs (t) == 0.0);
}

// Parameters -------------------------------------------------------------------------------------

TEST_CASE ("Gate round 2: the appended parameters, their defaults and revision 2", "[gate][round2]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    GateProcessor processor;
    auto& apvts = processor.getApvts();

    for (const auto* id : { "knee", "hitDecay", "detSlope", "lookLength" })
        REQUIRE (apvts.getParameter (id) != nullptr);

    const auto targets = processor.readTargets();
    CHECK (targets.kneeDb == 0.0);
    CHECK (targets.hitDecay == 0.0);
    CHECK (targets.detectorSlope == 12);
    CHECK (targets.lookaheadLengthMs == GateDsp::lookaheadMs);
    CHECK (targets.dspRevision == 2);
    CHECK (GateDsp::latestDspRevision == 2);

    CHECK_FALSE (apvts.getParameter ("detSlope")->isAutomatable());
    CHECK_FALSE (apvts.getParameter ("lookLength")->isAutomatable());

    processor.setParameter ("detSlope", 2.0f);
    processor.setParameter ("lookLength", 1.0f);
    processor.setParameter ("knee", 6.0f);
    processor.setParameter ("hitDecay", 50.0f);

    const auto changed = processor.readTargets();
    CHECK (changed.detectorSlope == 48);
    CHECK (changed.lookaheadLengthMs == 10.0);
    CHECK (changed.kneeDb == Catch::Approx (6.0));
    CHECK (changed.hitDecay == Catch::Approx (0.5));

    // Appended, in this order, after the last band depth.
    const auto indexOf = [&] (const char* id) { return apvts.getParameter (id)->getParameterIndex(); };
    CHECK (indexOf ("knee") > indexOf ("bandDepth3"));
    CHECK (indexOf ("hitDecay") == indexOf ("knee") + 1);
    CHECK (indexOf ("detSlope") == indexOf ("knee") + 2);
    CHECK (indexOf ("lookLength") == indexOf ("knee") + 3);
}

// CPU ---------------------------------------------------------------------------------------------

TEST_CASE ("gate round 2 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, blocks = 6000, runs = 5;

    const auto measure = [] (GateDsp::Targets targets)
    {
        std::vector<double> values;

        for (int r = 0; r < runs; ++r)
        {
            GateDsp dsp;
            dsp.prepare (rate);
            dsp.snapToTargets (targets);

            std::mt19937 random (8);
            std::uniform_real_distribution<float> noise (-0.25f, 0.25f);
            float left[blockSize], right[blockSize];
            float* channels[] { left, right };
            std::chrono::duration<double> spent {};

            for (int block = 0; block < blocks; ++block)
            {
                const auto loud = block % 50 < 10;

                for (int i = 0; i < blockSize; ++i)
                {
                    left[i] = noise (random) * (loud ? 1.0f : 0.01f);
                    right[i] = noise (random) * (loud ? 1.0f : 0.01f);
                }

                const auto start = std::chrono::steady_clock::now();
                dsp.setTargets (targets);
                dsp.process (channels, 2, nullptr, 0, blockSize, nullptr);
                spent += std::chrono::steady_clock::now() - start;
            }

            values.push_back (100.0 * spent.count() / ((double) (blocks * blockSize) / rate));
        }

        std::sort (values.begin(), values.end());
        return values[2];
    };

    const auto reference = fancytest::compDefaultCpu();
    const auto ratio = [reference] (double value) { return reference > 0.0 ? value / reference : 0.0; };

    GateDsp::Targets base;
    base.thresholdDb = -30.0;
    base.rangeDb = -40.0;

    auto one = base;
    one.dspRevision = 1;

    auto two = base;
    two.dspRevision = 2;

    auto steep = two;
    steep.highpassHz = 120.0;
    steep.lowpassHz = 6000.0;
    steep.detectorSlope = 48;
    steep.deBleed = 0.5;

    auto extras = two;
    extras.ratio = 2.0;
    extras.kneeDb = 10.0;
    extras.hitDecay = 1.0;

    const auto a = measure (one), b = measure (two), c = measure (steep), d = measure (extras);

    std::printf ("gate round 2 cpu (median of 5, 48 kHz, 128 samples, stereo): Comp default %.3f %%; revision 1 %.3f %% (%.3f x Comp); "
                 "revision 2 %.3f %% (%.3f x Comp); 48 dB/oct, both cuts, De-bleed %.3f %% (%.3f x Comp); "
                 "expander with Knee and Hit decay %.3f %% (%.3f x Comp)\n",
                 reference, a, ratio (a), b, ratio (b), c, ratio (c), d, ratio (d));
}
