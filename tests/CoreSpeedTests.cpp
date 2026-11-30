// Phase 6 step 2: fancy-core's shared speed-ups (P6-CORE-2, 4, 5, 10) against the v1.7.4 code,
// sample for sample. The plugins' own legacy renders use these same headers, so they can't
// catch a change here: these tests compare with frozen copies instead.

#include <catch2/catch_test_macros.hpp>

#include <fancy/dsp/MinPhaseCrossover.h>
#include <fancy/dsp/Smoother.h>
#include <fancy/dsp/TruePeakLimiter.h>
#include <fancy/dsp/WetDynamics.h>

#include "LegacyMinPhaseCrossoverV174.h"
#include "LegacyTruePeakLimiterV174.h"

#include <array>
#include <cmath>
#include <random>
#include <vector>

namespace
{
// Smoother::next as v1.7.4 had it.
struct OldSmoother
{
    double coefficient = 1.0, current = 0.0, target = 0.0;

    double next()
    {
        if (current != target)
        {
            current += (target - current) * coefficient;

            if (std::abs (target - current) < 1.0e-9)
                current = target;
        }

        return current;
    }
};

// WetDucker::process and WetGate::process as v1.7.4 had them.
struct OldDucker
{
    double attack = 1.0, release = 1.0, peakRelease = 1.0, envelope = 0.0, peak = 0.0;

    void prepare (double rate)
    {
        attack = fancy::dsp::wetCoefficient (10.0, rate);
        release = fancy::dsp::wetCoefficient (300.0, rate);
        peakRelease = fancy::dsp::wetCoefficient (50.0, rate);
    }

    double process (double level, double amount)
    {
        using D = fancy::dsp::WetDucker;
        peak = level > peak ? level : peak + (level - peak) * peakRelease;

        if (amount <= 0.0 && envelope <= 0.0)
            return 1.0;

        const auto db = 20.0 * std::log10 (std::max (peak, 1.0e-9));
        const auto wanted = D::depthDb * amount * std::clamp ((db - D::noneDb) / (D::fullDb - D::noneDb), 0.0, 1.0);
        envelope += (wanted - envelope) * (wanted > envelope ? attack : release);

        if (envelope < 1.0e-6)
            envelope = 0.0;

        return std::pow (10.0, -envelope / 20.0);
    }
};

struct OldGate
{
    double rate = 48000.0, openStep = 1.0, gain = 1.0;
    int holdCount = 0;

    void prepare (double newRate)
    {
        rate = newRate;
        openStep = 1.0 / std::max (1.0, 0.001 * rate);
    }

    double process (double level, bool on, double thresholdDb, double holdMs, double decayMs)
    {
        if (! on && gain >= 1.0)
            return 1.0;

        const auto holdSamples = (int) (std::clamp (holdMs, 10.0, 500.0) * 0.001 * rate);
        const auto closeStep = 1.0 / std::max (1.0, std::clamp (decayMs, 5.0, 500.0) * 0.001 * rate);
        const auto open = ! on || 20.0 * std::log10 (std::max (level, 1.0e-9)) > thresholdDb;

        if (open)
        {
            holdCount = holdSamples;
            gain = std::min (1.0, gain + openStep);
        }
        else if (holdCount > 0)
        {
            --holdCount;
            gain = std::min (1.0, gain + openStep);
        }
        else
        {
            gain = std::max (0.0, gain - closeStep);
        }

        return gain;
    }
};

// Noise with loud bursts and quiet stretches, so the limiter both works and rests.
std::vector<double> testSignal (int length, unsigned seed)
{
    std::mt19937 random (seed);
    std::uniform_real_distribution<double> unit (-1.0, 1.0);
    std::vector<double> signal ((size_t) length);
    double level = 0.5;

    for (int i = 0; i < length; ++i)
    {
        if (i % 700 == 0)
            level = std::array<double, 6> { 0.0, 0.01, 0.3, 0.9, 1.6, 3.0 }[(size_t) (random() % 6)];

        signal[(size_t) i] = level * (0.6 * std::sin (0.07 * i) + 0.4 * unit (random));
    }

    return signal;
}

template <typename Limiter>
typename Limiter::Settings limiterSettings (int variant)
{
    using Shape = typename Limiter::Shape;
    typename Limiter::Settings s;

    switch (variant % 8)
    {
        case 0: break;   // Comp's and MultiComp's
        case 1: s.window = 48; s.maxWindow = 240; s.minWindow = 1; s.shape = Shape::smooth;
                s.alignedSamplePeak = true; s.interpolatorTaps = 32; s.interpolatorPhases = 7; break;
        case 2: s.window = 100; s.maxWindow = 240; s.minWindow = 1; s.shape = Shape::punchy;
                s.autoRelease = true; s.linearRelease = true; s.link = 0.5; break;
        case 3: s.link = 0.0; s.truePeak = false; break;
        case 4: s.window = 5; s.maxWindow = 64; s.minWindow = 1; s.interpolatorTaps = 16; s.interpolatorPhases = 1;
                s.autoRelease = true; s.releaseMs = 10.0; break;
        case 5: s.link = 0.3; s.interpolatorPhases = 2; s.shape = Shape::smooth; break;
        case 6: s.interpolatorTaps = 32; s.interpolatorPhases = 5; s.alignedSamplePeak = true; s.linearRelease = true; break;
        case 7: s.window = 200; s.maxWindow = 200; s.minWindow = 1; s.truePeak = false; s.link = 0.75; s.autoRelease = true; break;
    }

    return s;
}
} // namespace

TEST_CASE ("P6-CORE-2: Smoother moves as before, and lands where it used to stick", "[core][smoother]")
{
    std::mt19937 random (11);
    std::uniform_real_distribution<double> value (-30000.0, 30000.0), ms (1.0, 200.0);

    for (int run = 0; run < 60; ++run)
    {
        const auto rate = std::array<double, 3> { 44100.0, 48000.0, 384000.0 }[(size_t) (run % 3)];
        const auto start = run < 4 ? 0.0 : value (random);
        const auto target = run < 2 ? 20000.0 : (run < 4 ? 10000.0 : value (random));
        const auto time = run < 2 ? 20.0 : (run < 4 ? 30.0 : ms (random));

        fancy::dsp::Smoother smoother;
        smoother.setTime (time, rate);
        smoother.snapTo (start);
        smoother.setTarget (target);

        OldSmoother old;
        old.coefficient = 1.0 - std::exp (-1.0 / (time * 0.001 * rate));
        old.current = start;
        old.target = target;

        INFO ("run " << run << ": " << start << " to " << target << " at " << time << " ms, " << rate << " Hz");

        // While the old one moves, the new one is the same to the bit.
        auto steps = 0, differences = 0;
        auto stuck = false;

        while (old.current != old.target && ! stuck && steps < 20000000)
        {
            const auto before = old.current;
            const auto expected = old.next();
            stuck = expected == before;
            const auto got = smoother.next();

            if (! stuck && got != expected)
                ++differences;

            ++steps;
        }

        CHECK (differences == 0);

        // Where it stuck, the new one has landed. The old one stops where a step rounds to
        // nothing: under one double spacing over the coefficient from the target (1.7e-9 for
        // 0 to 20000 at 20 ms and 48 kHz; more for long times at high rates).
        CHECK (smoother.isSettled());
        CHECK (smoother.getCurrent() == target);
        const auto largest = std::max (std::abs (target), std::abs (old.current));
        CHECK (std::abs (old.current - target) <= (std::nextafter (largest, 1.0e300) - largest) / old.coefficient);
    }

    // The model's cases stick today and settle now.
    for (const auto rate : { 48000.0, 384000.0 })
    {
        fancy::dsp::Smoother smoother;
        smoother.setTime (20.0, rate);
        smoother.snapTo (0.0);
        smoother.setTarget (20000.0);
        smoother.skip (100000000);
        CHECK (smoother.isSettled());
    }

    // skip (n) is n calls to next().
    fancy::dsp::Smoother a, b;
    a.setTime (20.0, 48000.0);
    b.setTime (20.0, 48000.0);
    a.snapTo (100.0);
    b.snapTo (100.0);
    a.setTarget (3000.0);
    b.setTarget (3000.0);
    a.skip (777);

    for (int i = 0; i < 777; ++i)
        b.next();

    CHECK (a.getCurrent() == b.getCurrent());
    CHECK (a.isSmoothing());
}

TEST_CASE ("P6-CORE-4: MinPhaseCrossover is the v1.7.4 crossover to the bit", "[core][crossover]")
{
    std::mt19937 random (4);
    const auto length = 6000;
    const auto left = testSignal (length, 1), right = testSignal (length, 2);
    std::vector<float> leftF (left.begin(), left.end()), rightF (right.begin(), right.end());

    for (int run = 0; run < 24; ++run)
    {
        const auto rate = run % 2 == 0 ? 48000.0 : 96000.0;
        const auto bands = 2 + run % 7;
        const auto compensate = run % 3 != 0;
        const auto mask = (unsigned) random() & 0x7fu;
        INFO ("run " << run << ", " << bands << " bands, mask " << mask);

        fancy::dsp::MinPhaseCrossover crossover;
        fancy::legacy174::MinPhaseCrossoverV174 legacy;

        crossover.prepare (rate, compensate);
        legacy.prepare (rate, compensate);
        crossover.setSlopes (mask);
        legacy.setSlopes (mask);
        crossover.setBandCount (bands);
        legacy.setBandCount (bands);

        const auto setFrequencies = [&] (bool snap)
        {
            std::vector<double> hz ((size_t) bands - 1);

            for (auto& f : hz)
                f = 30.0 * std::pow (2.0, std::uniform_real_distribution<double> (0.0, 9.0) (random));

            fancy::dsp::sanitiseCrossovers (hz.data(), bands - 1);
            crossover.setFrequencies (hz.data(), bands - 1);
            legacy.setFrequencies (hz.data(), bands - 1);

            if (snap)
            {
                crossover.snap();
                legacy.snap();
            }
        };

        setFrequencies (true);

        const auto block = 256;
        std::vector<double> newBands ((size_t) (2 * bands * block)), oldBands (newBands.size());

        for (int start = 0; start + block <= length; start += block)
        {
            // Moving crossovers too, mid-file.
            if (start == 2048)
                setFrequencies (false);

            crossover.process (leftF.data() + start, rightF.data() + start, newBands.data(), block, block);
            legacy.process (leftF.data() + start, rightF.data() + start, oldBands.data(), block, block);
            REQUIRE (newBands == oldBands);
        }
    }
}

TEST_CASE ("P6-CORE-5: TruePeakLimiter is the v1.7.4 limiter to the bit", "[core][limiter]")
{
    const auto length = 24000;
    const auto left = testSignal (length, 7), right = testSignal (length, 8);

    for (int variant = 0; variant < 16; ++variant)
    {
        INFO ("variant " << variant);
        const auto rate = variant < 8 ? 48000.0 : 192000.0;

        fancy::dsp::TruePeakLimiter limiter;
        fancy::legacy174::TruePeakLimiterV174 legacy;
        auto differences = 0;

        limiter.prepare (rate, limiterSettings<fancy::dsp::TruePeakLimiter> (variant));
        legacy.prepare (rate, limiterSettings<fancy::legacy174::TruePeakLimiterV174> (variant));

        for (int i = 0; i < length; ++i)
        {
            // Settings changed mid-stream: window, shape, link and release, without allocating.
            if (i == length / 2)
            {
                limiter.setSettings (limiterSettings<fancy::dsp::TruePeakLimiter> (variant + 3));
                legacy.setSettings (limiterSettings<fancy::legacy174::TruePeakLimiterV174> (variant + 3));
            }

            const auto amount = i < length / 4 ? 1.0 : (i < length / 3 ? 0.0 : 0.7);
            double l1 = left[(size_t) i], r1 = right[(size_t) i], l2 = l1, r2 = r1;
            double d1[2] {}, d2[2] {};

            limiter.process (l1, r1, amount, d1);
            legacy.process (l2, r2, amount, d2);

            if (l1 != l2 || r1 != r2 || d1[0] != d2[0] || d1[1] != d2[1]
                || limiter.getLastGain (0) != legacy.getLastGain (0) || limiter.getLastGain (1) != legacy.getLastGain (1))
            {
                if (differences++ == 0)
                    UNSCOPED_INFO ("first difference at sample " << i << ": " << l1 << " against " << l2);
            }
        }

        CHECK (differences == 0);
    }
}

TEST_CASE ("P6-CORE-10: WetDucker and WetGate are the v1.7.4 ones to the bit", "[core][wet]")
{
    const auto length = 48000;
    const auto signal = testSignal (length, 3);

    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
    {
        fancy::dsp::WetDucker ducker;
        OldDucker oldDucker;
        ducker.prepare (rate);
        oldDucker.prepare (rate);

        for (int i = 0; i < length; ++i)
        {
            const auto amount = i < length / 3 ? 1.0 : (i < length / 2 ? 0.0 : 0.4);
            const auto level = std::abs (signal[(size_t) i]);
            REQUIRE (ducker.process (level, amount) == oldDucker.process (level, amount));
        }

        // Levels at the -50 dB edge, and either side of it, one double apart.
        const auto edge = std::pow (10.0, -50.0 / 20.0);

        for (const auto level : { edge, std::nextafter (edge, 0.0), std::nextafter (edge, 1.0), 0.0, 1.0e-12, 0.5 })
            for (int i = 0; i < 2000; ++i)
                REQUIRE (ducker.process (level, 0.8) == oldDucker.process (level, 0.8));
    }

    for (const auto thresholdDb : { -80.0, -50.0, -36.3, -20.0, -6.02, 0.0, -180.0, -200.0, 20.0 })
    {
        INFO ("threshold " << thresholdDb);
        fancy::dsp::WetGate gate;
        OldGate oldGate;
        gate.prepare (48000.0);
        oldGate.prepare (48000.0);

        const auto edge = std::pow (10.0, thresholdDb / 20.0);
        std::vector<double> levels;

        for (int i = 0; i < 20000; ++i)
            levels.push_back (std::abs (signal[(size_t) i]));

        for (auto level = std::nextafter (edge, 0.0), n = 0.0; n < 8; ++n, level = std::nextafter (level, 1.0e300))
            for (int i = 0; i < 300; ++i)
                levels.push_back (i % 2 == 0 ? level : 0.0);

        for (size_t i = 0; i < levels.size(); ++i)
        {
            const auto on = i < 15000 || i > 16000;
            REQUIRE (gate.process (levels[i], on, thresholdDb, 30.0, 40.0)
                     == oldGate.process (levels[i], on, thresholdDb, 30.0, 40.0));
        }
    }

    // Each threshold's level is the dB test's boundary, to the double.
    for (const auto thresholdDb : { -60.0, -36.3, -0.1, 3.0 })
    {
        const auto level = fancy::dsp::smallestLevelOverDb (thresholdDb);
        CHECK (20.0 * std::log10 (level) > thresholdDb);
        CHECK_FALSE (20.0 * std::log10 (std::nextafter (level, 0.0)) > thresholdDb);
    }
}
