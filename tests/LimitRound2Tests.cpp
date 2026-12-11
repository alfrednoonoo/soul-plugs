// Phase 6 round 2 for Soul Limit (docs/phase6-design/limit.md): revision 2's latched Auto release
// weight (LIMIT-S1) and 12 ms hold (S3), the Safe style (S5), the clipper's shape (S6) and coupled
// bands (LIMIT-10). The limiter tests run TruePeakLimiter with LimitDsp's own settings, as the
// design model (docs/phase6-design/limit-model.py) does: Clean, Lookahead 2 ms, Release 80 ms,
// sample peaks, 48 kHz.

#include "LimitDsp.h"
#include "LimitProcessor.h"
#include "CompCpuReference.h"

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
constexpr double pi = std::numbers::pi;
constexpr double rate = 48000.0;

LimitDsp::Targets modelTargets (int revision)
{
    LimitDsp::Targets t;
    t.truePeak = false;
    t.oversampling = LimitDsp::osOff;
    t.dspRevision = revision;
    return t;
}

// The limiter's output and the gain it applied to each (delayed) sample, in the limiter's scale.
struct Limited
{
    std::vector<double> output, gain;
    int latency = 0;
};

Limited limit (const LimitDsp::Targets& targets, const std::vector<double>& input)
{
    fancy::dsp::TruePeakLimiter limiter;
    limiter.prepare (rate, LimitDsp::limiterSettings (targets, rate, 1, rate));

    Limited result;
    result.latency = limiter.getLatencySamples();

    for (const auto x : input)
    {
        auto left = x, right = x;
        limiter.process (left, right, 1.0);
        result.output.push_back (left);
        result.gain.push_back (limiter.getLastGain (0));
    }

    return result;
}

double rmsDb (const std::vector<double>& y, int from)
{
    double sum = 0.0;

    for (size_t i = (size_t) from; i < y.size(); ++i)
        sum += y[i] * y[i];

    return 10.0 * std::log10 (sum / (double) (y.size() - (size_t) from));
}

// THD of a sine of f0 over the last second, harmonics 2 to 9, with a periodic Hann window (whole
// cycles, so the fundamental leaks nothing into them).
double thdDb (const std::vector<double>& y, double f0)
{
    const auto n = (int) rate, from = (int) y.size() - n;

    const auto power = [&] (double f)
    {
        double re = 0.0, im = 0.0;

        for (int i = 0; i < n; ++i)
        {
            const auto w = 0.5 - 0.5 * std::cos (2.0 * pi * i / n);
            const auto x = w * y[(size_t) (from + i)];
            re += x * std::cos (2.0 * pi * f * i / rate);
            im += x * std::sin (2.0 * pi * f * i / rate);
        }

        return re * re + im * im;
    };

    double harmonics = 0.0;

    for (int k = 2; k <= 9; ++k)
        harmonics += power (k * f0);

    return 10.0 * std::log10 (std::max (harmonics, 1.0e-300) / power (f0));
}

// The model's dense mix (limit-model.py's dense_mix, with this generator's noise), pushed 12 dB.
std::vector<double> denseMix (int numSamples)
{
    std::mt19937 random (7);
    std::normal_distribution<double> noise (0.0, 0.1);
    const auto coefficient = 1.0 - std::exp (-2.0 * pi * 10000.0 / rate);
    const auto push = std::pow (10.0, 12.0 / 20.0);
    double s0 = 0.0, s1 = 0.0;
    std::vector<double> mix;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto t = i / rate;
        const auto white = noise (random) * ((i / 2205) % 3 == 0 ? 1.0 : 0.3);
        s0 += (white - s0) * coefficient;
        s1 += (s0 - s1) * coefficient;
        mix.push_back (push * (0.2 * std::sin (2.0 * pi * 55.0 * t) + 0.15 * std::sin (2.0 * pi * 1250.0 * t) + 0.1 * std::sin (2.0 * pi * 7300.0 * t) + 2.0 * s1));
    }

    return mix;
}
} // namespace

// S1 and S3 ------------------------------------------------------------------------------------

TEST_CASE ("Limit round 2 S1, S3: a lone peak releases smoothly and comes back in time", "[limit][p6r2]")
{
    // Model (part 1): today back within 1 dB after 376 ms, with a 3.78 dB rise in 1 ms; S1 + S3
    // 204 ms and 0.21 dB.
    const auto n = (int) (2.0 * rate), start = (int) (0.5 * rate), length = (int) (0.002 * rate);
    std::vector<double> input ((size_t) n);

    for (int i = 0; i < n; ++i)
    {
        input[(size_t) i] = 0.1 * std::sin (2.0 * pi * 220.0 * i / rate);

        if (i >= start && i < start + length)
            input[(size_t) i] += std::sqrt (10.0) * (std::sin (2.0 * pi * 1000.0 * (i - start) / rate) >= 0.0 ? 1.0 : -1.0);
    }

    const auto measure = [&] (int revision, double& backMs, double& riseDb)
    {
        const auto result = limit (modelTargets (revision), input);
        std::vector<double> db;

        for (size_t i = (size_t) (start + result.latency); i < result.gain.size(); ++i)
            db.push_back (20.0 * std::log10 (std::max (result.gain[i], 1.0e-9)));

        const auto low = (size_t) (std::min_element (db.begin(), db.end()) - db.begin());
        backMs = -1.0;

        for (auto i = low; i < db.size(); ++i)
            if (db[i] > -1.0)
            {
                backMs = (double) (i - low) / rate * 1000.0;
                break;
            }

        riseDb = 0.0;

        for (size_t i = 48; i < std::min (db.size(), (size_t) rate); ++i)
            riseDb = std::max (riseDb, db[i] - db[i - 48]);
    };

    double todayBack, todayRise, revisedBack, revisedRise;
    measure (1, todayBack, todayRise);
    measure (2, revisedBack, revisedRise);
    CAPTURE (todayBack, todayRise, revisedBack, revisedRise);

    CHECK (todayRise > 3.0);
    CHECK (todayBack > 300.0);
    CHECK (revisedRise < 0.5);
    CHECK (revisedBack > 0.0);
    CHECK (revisedBack < 220.0);
}

TEST_CASE ("Limit round 2 S3: low sines at 10 dB of reduction aren't distorted", "[limit][p6r2]")
{
    // Model: 55 Hz THD -71 dB today with Auto release, -149 with S1 + S3, -127 with Auto off + S3.
    const auto hz = GENERATE (40.0, 55.0, 100.0);
    const auto autoRelease = GENERATE (true, false);
    CAPTURE (hz, autoRelease);

    std::vector<double> input ((size_t) (3.0 * rate));

    for (size_t i = 0; i < input.size(); ++i)
        input[i] = std::sqrt (10.0) * std::sin (2.0 * pi * hz * (double) i / rate);

    auto targets = modelTargets (2);
    targets.autoRelease = autoRelease;
    const auto revised = thdDb (limit (targets, input).output, hz);

    targets.dspRevision = 1;
    const auto today = thdDb (limit (targets, input).output, hz);

    CAPTURE (today, revised);
    CHECK (revised < -100.0);

    // Today's ripple, so the test can tell: at 100 Hz with Auto release on, today is already clean
    // (-98.4 dB in CI), as 100 Hz's 5 ms half-period is within its fast path.
    if (hz < 100.0 || ! autoRelease)
        CHECK (today > -90.0);
}

TEST_CASE ("Limit round 2 S1, S3: the dense mix is as loud as today", "[limit][p6r2]")
{
    // Model: +0.04 to +0.10 dB over three noise seeds (round 2's limit for S1 is 0.2 dB).
    const auto mix = denseMix ((int) (2.0 * rate));
    const auto today = rmsDb (limit (modelTargets (1), mix).output, (int) (0.5 * rate));
    const auto revised = rmsDb (limit (modelTargets (2), mix).output, (int) (0.5 * rate));

    CAPTURE (today, revised);
    CHECK (std::abs (revised - today) < 0.2);
}

// S5 -------------------------------------------------------------------------------------------

TEST_CASE ("Limit round 2 S5: Safe holds 25 ms, never releases faster than 200 ms, and keeps a low sine clean", "[limit][p6r2]")
{
    const auto revision = GENERATE (0, 1, 2);   // the same in any revision
    auto targets = modelTargets (revision);
    targets.style = LimitDsp::safe;
    targets.releaseMs = 10.0;

    const auto settings = LimitDsp::limiterSettings (targets, rate, 1, rate);
    CHECK (settings.releaseMs == 200.0);
    CHECK (settings.holdMs == LimitDsp::safeHoldMs);
    CHECK (settings.crestWeight);
    CHECK (settings.shape == fancy::dsp::TruePeakLimiter::Shape::smooth);

    targets.releaseMs = 500.0;
    CHECK (LimitDsp::limiterSettings (targets, rate, 1, rate).releaseMs == 500.0);

    std::vector<double> input ((size_t) (3.0 * rate));

    for (size_t i = 0; i < input.size(); ++i)
        input[i] = std::sqrt (10.0) * std::sin (2.0 * pi * 40.0 * (double) i / rate);

    const auto thd = thdDb (limit (targets, input).output, 40.0);
    CAPTURE (revision, thd);
    CHECK (thd < -100.0);
}

TEST_CASE ("Limit round 2: revision 2 changes only what the note says", "[limit][p6r2]")
{
    const auto settingsFor = [] (int revision, int style)
    {
        auto targets = modelTargets (revision);
        targets.style = style;
        return LimitDsp::limiterSettings (targets, rate, 1, rate);
    };

    for (const auto style : { (int) LimitDsp::clean, (int) LimitDsp::punchy, (int) LimitDsp::dense })
    {
        CHECK (settingsFor (1, style).holdMs == 0.0);
        CHECK_FALSE (settingsFor (1, style).latchedWeight);
        CHECK (settingsFor (2, style).holdMs == LimitDsp::revisedHoldMs);
        CHECK (settingsFor (2, style).latchedWeight);
        CHECK (settingsFor (2, style).crestWeight == LimitDsp::crestAutoRelease);
    }
}

// S6 -------------------------------------------------------------------------------------------

TEST_CASE ("Limit round 2 S6: the clip shape", "[limit][p6r2]")
{
    for (const auto ceiling : { 0.5, 1.0, 2.5 })
    {
        for (int i = -4000; i <= 4000; ++i)
        {
            const auto x = (double) i * 0.001 * ceiling;

            // 0 is today's curve, to the bit.
            CHECK (LimitDsp::softClip (x, ceiling, 0.0) == LimitDsp::softClip (x, ceiling));

            // 100 % never passes the clip level.
            CHECK (std::abs (LimitDsp::softClip (x, ceiling, 1.0)) <= ceiling);
        }

        // Continuous, and never steeper than 1, at every Shape.
        for (const auto shape : { 0.0, 0.1, 0.5, 0.9, 0.99, 1.0 })
        {
            auto worst = 0.0;
            const auto step = 1.0e-4 * ceiling;

            for (auto x = 0.0; x < 3.0 * ceiling; x += step)
                worst = std::max (worst, std::abs (LimitDsp::softClip (x + step, ceiling, shape) - LimitDsp::softClip (x, ceiling, shape)) / step);

            CAPTURE (ceiling, shape, worst);
            CHECK (worst <= 1.0 + 1.0e-6);
        }
    }

    // The model (part 2): THD of a sine 3 dB over, -19.3, -18.3 and -17.5 dB at 0, 50 and 100 %.
    const auto thdAt = [] (double shape)
    {
        constexpr int n = 4800;
        double fundamental[2] {}, harmonics = 0.0;

        for (int k = 1; k < 40; ++k)
        {
            double re = 0.0, im = 0.0;

            for (int i = 0; i < n; ++i)
            {
                const auto y = LimitDsp::softClip (std::pow (10.0, 3.0 / 20.0) * std::sin (2.0 * pi * 10.0 * i / n), 1.0, shape);
                re += y * std::cos (2.0 * pi * 10.0 * k * i / n);
                im += y * std::sin (2.0 * pi * 10.0 * k * i / n);
            }

            if (k == 1)
            {
                fundamental[0] = re;
                fundamental[1] = im;
            }
            else
            {
                harmonics += re * re + im * im;
            }
        }

        return 10.0 * std::log10 (harmonics / (fundamental[0] * fundamental[0] + fundamental[1] * fundamental[1]));
    };

    CHECK (thdAt (0.0) == Catch::Approx (-19.3).margin (0.1));
    CHECK (thdAt (0.5) == Catch::Approx (-18.3).margin (0.1));
    CHECK (thdAt (1.0) == Catch::Approx (-17.5).margin (0.1));
}

// LIMIT-10 -------------------------------------------------------------------------------------

TEST_CASE ("Limit round 2 LIMIT-10: water-filling", "[limit][p6r2]")
{
    double gains[4];

    // Under the ceiling together: nothing.
    const double quiet[] { 0.4, 0.3 };
    LimitDsp::coupledGains (quiet, 2, 0.7, gains);
    CHECK (gains[0] == 1.0);
    CHECK (gains[1] == 1.0);

    // 1.2 and 0.8 adding to 2: they may keep 1 together. The level is 0.5, so both are cut to it.
    const double loud[] { 1.2, 0.8 };
    LimitDsp::coupledGains (loud, 2, 2.0, gains);
    CHECK (gains[0] * 1.2 == Catch::Approx (0.5));
    CHECK (gains[1] * 0.8 == Catch::Approx (0.5));

    // A small band is left alone while the big one takes the cut: 1.5 + 0.2 = 1.7, keep 1.
    const double uneven[] { 1.5, 0.2 };
    LimitDsp::coupledGains (uneven, 2, 1.7, gains);
    CHECK (gains[1] == 1.0);
    CHECK (gains[0] * 1.5 == Catch::Approx (0.8));

    // Four bands: the kept total is the allowed one.
    const double four[] { 0.9, 0.1, 0.6, 0.3 };
    LimitDsp::coupledGains (four, 4, 1.6, gains);
    auto kept = 0.0;

    for (int b = 0; b < 4; ++b)
        kept += four[b] * gains[b];

    CHECK (kept == Catch::Approx (1.9 / 1.6));
    CHECK (gains[1] == 1.0);
}

namespace
{
// A kick (band 1, 55 Hz) every 0.5 s and a steady pad (band 2, 880 Hz), together 6 dB over a 0 dB
// ceiling (the model's part 3, plain release), through the whole plug-in at two bands: band 2's
// mean reduction from 0.3 s after each kick to the next (past the release tail), and the output's
// peak.
struct CoupledResult
{
    double padBetweenKicks = 0.0, peak = 0.0;
    std::vector<float> left;
};

CoupledResult kickAndPad (bool coupled, int bands)
{
    LimitDsp::Targets targets;
    targets.ceilingDb = 0.0;
    targets.truePeak = false;
    targets.oversampling = LimitDsp::osOff;
    targets.bands = bands;
    targets.coupled = coupled;
    targets.autoRelease = false;
    targets.dspRevision = LimitDsp::latestDspRevision;

    LimitDsp dsp;
    dsp.setTargets (targets);
    dsp.prepare (rate);
    dsp.snapToTargets (targets);

    const auto n = (int) (3.0 * rate);
    std::vector<float> left ((size_t) n), right ((size_t) n);

    for (int i = 0; i < n; ++i)
    {
        const auto t = i / rate;
        const auto since = std::fmod (t, 0.5);
        const auto kick = since < 0.15 ? 1.2 * std::sin (2.0 * pi * 55.0 * since) * std::exp (-since / 0.05) : 0.0;
        left[(size_t) i] = right[(size_t) i] = (float) (kick + 0.8 * std::sin (2.0 * pi * 880.0 * t));
    }

    CoupledResult result;
    auto sum = 0.0;
    auto count = 0;

    for (int start = 0; start < n; start += 128)
    {
        float* channels[] { left.data() + start, right.data() + start };
        dsp.process (channels, 2, 128);
        const auto reduction = (double) dsp.takeBandReduction (1);
        const auto t = (start + 128) / rate;

        if (t > 1.0 && std::fmod (t, 0.5) > 0.3)
        {
            sum += reduction;
            ++count;
        }
    }

    for (size_t i = (size_t) rate; i < left.size(); ++i)
        result.peak = std::max (result.peak, (double) std::abs (left[i]));

    result.padBetweenKicks = count > 0 ? sum / count : 0.0;
    result.left = std::move (left);
    return result;
}
} // namespace

TEST_CASE ("Limit round 2 LIMIT-10: coupled bands leave the pad alone between kicks", "[limit][p6r2]")
{
    // Model (part 3): 1.12 dB on the pad between kicks today, 0.12 coupled. Here today's is the
    // band's steady 1.06 dB (the pad pushed 3 dB), coupled's under 0.2 dB of release tail.
    const auto today = kickAndPad (false, 2), coupled = kickAndPad (true, 2);
    CAPTURE (today.padBetweenKicks, coupled.padBetweenKicks, today.peak, coupled.peak);

    CHECK (coupled.padBetweenKicks < today.padBetweenKicks - 0.5);
    CHECK (coupled.peak <= 1.0 + 1.0e-6);

    // One band: Coupled does nothing.
    CHECK (kickAndPad (true, 1).left == kickAndPad (false, 1).left);
}

// The plug-in ----------------------------------------------------------------------------------

TEST_CASE ("Limit round 2: Safe, Clip shape and Coupled are appended; new instances run revision 2", "[limit][p6r2]")
{
    LimitProcessor processor;
    const auto& parameters = processor.getParameters();
    const auto indexOf = [&] (const juce::String& id)
    {
        for (int i = 0; i < parameters.size(); ++i)
            if (const auto* p = dynamic_cast<const juce::RangedAudioParameter*> (parameters[i]); p != nullptr && p->getParameterID() == id)
                return i;

        return -1;
    };

    CHECK (indexOf ("coupled") == parameters.size() - 1);
    CHECK (indexOf ("clipShape") == parameters.size() - 2);
    CHECK (indexOf ("clipShape") > indexOf ("bandRelease4"));

    auto* style = dynamic_cast<juce::AudioParameterChoice*> (processor.getApvts().getParameter ("style"));
    REQUIRE (style != nullptr);
    CHECK (style->choices == juce::StringArray { "Clean", "Punchy", "Dense", "Safe" });
    CHECK (style->getIndex() == 0);

    const auto targets = processor.readTargets();
    CHECK (targets.clipShape == 0.0);
    CHECK_FALSE (targets.coupled);
    CHECK (processor.getDspRevision() == 2);
}

TEST_CASE ("limit round 2 cpu measurement", "[.measure]")
{
    // §0.4: five runs, the median, against Comp at its defaults; 12 dB pushed on noise, as the
    // limit cpu rows.
    constexpr int blockSize = 128, blocks = 6000, runs = 5;
    const auto comp = fancytest::compDefaultCpu();

    const auto measure = [] (LimitDsp::Targets targets)
    {
        std::vector<double> results;

        for (int run = 0; run < runs; ++run)
        {
            LimitDsp dsp;
            dsp.setTargets (targets);
            dsp.prepare (rate);

            std::mt19937 random (8);
            std::uniform_real_distribution<float> noise (-0.25f, 0.25f);
            float left[blockSize], right[blockSize];
            float* channels[] { left, right };
            std::chrono::duration<double> spent {};

            for (int block = 0; block < blocks; ++block)
            {
                for (int i = 0; i < blockSize; ++i)
                    left[i] = right[i] = noise (random);

                const auto begin = std::chrono::steady_clock::now();
                dsp.setTargets (targets);
                dsp.process (channels, 2, blockSize);
                spent += std::chrono::steady_clock::now() - begin;
            }

            results.push_back (100.0 * spent.count() / (blocks * blockSize / rate));
        }

        std::sort (results.begin(), results.end());
        return results[(size_t) runs / 2];
    };

    LimitDsp::Targets t;
    t.thresholdDb = -12.0;
    t.dspRevision = 1;
    const auto revision1 = measure (t);
    t.dspRevision = 2;
    const auto revision2 = measure (t);
    t.style = LimitDsp::safe;
    const auto safe = measure (t);
    t.style = LimitDsp::clean;
    t.bands = 3;
    const auto bands = measure (t);
    t.coupled = true;
    const auto coupled = measure (t);

    std::printf ("limit round 2 cpu (median of %d, 48 kHz, 128 samples, 12 dB pushed, 4x): revision 1 %.3f %%, revision 2 %.3f %%, "
                 "Safe %.3f %%, 3 bands %.3f %%, 3 bands coupled %.3f %% (Comp %.3f %%)\n",
                 runs, revision1, revision2, safe, bands, coupled, comp);
}
