// Phase 6 round 2 for Soul MultiComp (docs/phase6-design/multicomp.md): revision 3's hold per band
// (P6-MULTICOMP-S1) and feed-forward term in Feedback detect (S4), the per-band default times (S5),
// Crest (S6), Adaptive (S7) and Optical (S8), and S3's CPU measurement.

#include "MultiCompDsp.h"
#include "MultiCompProcessor.h"
#include "CompCpuReference.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double pi = std::numbers::pi;
constexpr double rate = 48000.0;

using Signal = std::function<double (int)>;

// Runs the engine on a mono signal in 128-sample blocks, calling `block` after each.
template <typename Block>
std::vector<float> run (MultiCompDsp& dsp, const Signal& signal, int numSamples, Block&& block)
{
    std::vector<float> left ((size_t) numSamples), right ((size_t) numSamples);

    for (int i = 0; i < numSamples; ++i)
        left[(size_t) i] = right[(size_t) i] = (float) signal (i);

    for (int start = 0; start < numSamples; start += 128)
    {
        const auto count = std::min (128, numSamples - start);
        float* channels[] { left.data() + start, right.data() + start };
        dsp.process (channels, 2, nullptr, 0, count);
        block (start + count);
    }

    return left;
}

std::vector<float> run (MultiCompDsp& dsp, const Signal& signal, int numSamples)
{
    return run (dsp, signal, numSamples, [] (int) {});
}

std::unique_ptr<MultiCompDsp> prepared (const MultiCompDsp::Targets& targets)
{
    auto dsp = std::make_unique<MultiCompDsp>();
    dsp->prepare (rate);
    dsp->setSynchronousDesign (true);
    dsp->snapToTargets (targets);
    dsp->updateLinearDesign (targets);
    return dsp;
}

// Wet only, the band settings each test sets.
MultiCompDsp::Targets plain (int numBands)
{
    MultiCompDsp::Targets t;
    t.numBands = numBands;
    t.wetGain = 1.0;
    t.dryGain = 0.0;
    t.dspRevision = MultiCompDsp::latestDspRevision;

    for (auto& band : t.bands)
        band.thresholdDb = 0.0;

    return t;
}

Signal sine (double hz, double amplitude)
{
    return [hz, amplitude] (int i) { return amplitude * std::sin (2.0 * pi * hz * i / rate); };
}

// A sine's amplitude for an RMS level in dBFS.
double amplitudeFor (double rmsDb)
{
    return std::sqrt (2.0) * std::pow (10.0, rmsDb / 20.0);
}

double rmsDb (const std::vector<float>& x, int from, int to)
{
    double sum = 0.0;

    for (int i = from; i < to; ++i)
        sum += (double) x[(size_t) i] * x[(size_t) i];

    return 10.0 * std::log10 (sum / (to - from));
}

// THD of a sine of frequency f0 over [from, to), harmonics 2 to 10, in dB.
double thdDb (const std::vector<float>& x, double f0, int from, int to)
{
    const auto power = [&] (double f)
    {
        double re = 0.0, im = 0.0;

        for (int i = from; i < to; ++i)
        {
            const auto w = 0.5 - 0.5 * std::cos (2.0 * pi * (i - from) / (to - from - 1));
            re += w * x[(size_t) i] * std::cos (2.0 * pi * f * i / rate);
            im += w * x[(size_t) i] * std::sin (2.0 * pi * f * i / rate);
        }

        return re * re + im * im;
    };

    double harmonics = 0.0;

    for (int k = 2; k <= 10; ++k)
        harmonics += power (k * f0);

    return 10.0 * std::log10 (std::max (harmonics, 1.0e-300) / power (f0));
}
} // namespace

// S1 -----------------------------------------------------------------------------------------

TEST_CASE ("MultiComp round 2 S1: each band holds half its lower crossover's period", "[multicomp][p6r2]")
{
    // Model (part 1): 16.1, 4.2, 0.4 and 0.1 ms at the default crossovers.
    const double crossovers[] { 120.0, 1200.0, 6000.0 };
    CHECK (MultiCompDsp::holdMsFor (0, crossovers) == Catch::Approx (16.13).margin (0.01));
    CHECK (MultiCompDsp::holdMsFor (1, crossovers) == Catch::Approx (4.17).margin (0.01));
    CHECK (MultiCompDsp::holdMsFor (2, crossovers) == Catch::Approx (0.417).margin (0.001));
    CHECK (MultiCompDsp::holdMsFor (3, crossovers) < 0.1);   // band 4's release starts under 0.1 ms later
}

TEST_CASE ("MultiComp round 2 S1: a low sine over band 1's threshold isn't distorted", "[multicomp][p6r2]")
{
    // 12 dB over, 2:1, Attack 10 ms, Release 120 ms, RMS 5 ms, Auto release and plain. Model: -46.8
    // to -66.2 dB today, under -120 with the hold.
    const auto hz = GENERATE (40.0, 50.0, 80.0);
    const auto autoRelease = GENERATE (true, false);
    CAPTURE (hz, autoRelease);

    const auto thd = [&] (int revision)
    {
        auto t = plain (4);
        t.dspRevision = revision;
        const double tops[] { 120.0, 1200.0, 6000.0, 20000.0 };

        for (size_t b = 0; b < 4; ++b)
            t.bands[b].topHz = tops[b];

        auto& band = t.bands[0];
        band.thresholdDb = -30.0;
        band.ratio = 2.0;
        band.attackMs = 10.0;
        band.releaseMs = 120.0;
        band.rmsMs = 5.0;
        band.autoRelease = autoRelease;

        auto dsp = prepared (t);
        const auto y = run (*dsp, sine (hz, amplitudeFor (-18.0)), (int) (3.0 * rate));
        return thdDb (y, hz, (int) (2.0 * rate), (int) (3.0 * rate));
    };

    const auto today = thd (2), revised = thd (3);
    CAPTURE (today, revised);
    CHECK (today > -90.0);
    CHECK (revised < -100.0);
}

TEST_CASE ("MultiComp round 2 S1: the Multiband Limiter's settings don't distort a 40 Hz sine", "[multicomp][p6r2]")
{
    // The preset's band settings (Threshold -6 dB, inf:1, Knee 0, Attack 0, Release 80, RMS 0) and
    // its output limiter, on a sine peaking at -1 dBFS. Round 2's review measured -23 dB today.
    const auto thd = [] (int revision)
    {
        auto t = plain (4);
        t.dspRevision = revision;
        t.limitOutput = true;
        const double tops[] { 120.0, 1200.0, 6000.0, 20000.0 };

        for (size_t b = 0; b < 4; ++b)
            t.bands[b].topHz = tops[b];

        for (auto& band : t.bands)
        {
            band.thresholdDb = -6.0;
            band.ratio = MultiCompDsp::infiniteRatio;
            band.kneeDb = 0.0;
            band.attackMs = 0.0;
            band.releaseMs = 80.0;
            band.rmsMs = 0.0;
        }

        auto dsp = prepared (t);
        const auto y = run (*dsp, sine (40.0, std::pow (10.0, -1.0 / 20.0)), (int) (3.0 * rate));
        return thdDb (y, 40.0, (int) (2.0 * rate), (int) (3.0 * rate));
    };

    const auto today = thd (2), revised = thd (3);
    CAPTURE (today, revised);
    CHECK (today > -60.0);
    CHECK (revised < -100.0);
}

// S4 -----------------------------------------------------------------------------------------

namespace
{
// One band (no crossover), Threshold -40 dB, Knee 0, a 1 kHz sine at rmsIn dBFS: the output level.
double steadyOutputDb (int revision, double ratio, bool feedback, double rmsIn)
{
    auto t = plain (1);
    t.dspRevision = revision;
    auto& band = t.bands[0];
    band.thresholdDb = -40.0;
    band.ratio = ratio;
    band.kneeDb = 0.0;
    band.feedback = feedback;
    band.attackMs = 5.0;
    band.releaseMs = 100.0;

    auto dsp = prepared (t);
    const auto y = run (*dsp, sine (1000.0, amplitudeFor (rmsIn)), (int) (2.0 * rate));
    return rmsDb (y, (int) (1.5 * rate), (int) (2.0 * rate));
}
} // namespace

TEST_CASE ("MultiComp round 2 S4: Feedback detect reaches the ratio shown", "[multicomp][p6r2]")
{
    const auto ratio = GENERATE (1.5, 2.0, 4.0, 10.0, 20.0);
    CAPTURE (ratio);

    const auto measured = [ratio] (int revision)
    {
        const auto low = steadyOutputDb (revision, ratio, true, -20.0), high = steadyOutputDb (revision, ratio, true, -10.0);
        return 10.0 / (high - low);
    };

    const auto today = measured (2), revised = measured (3);
    CAPTURE (today, revised);
    CHECK (std::abs (revised / ratio - 1.0) < 0.02);

    if (ratio >= 2.0)
        CHECK (today < 0.85 * ratio);   // today's loop settles at S / (1 + S): 4:1 reads 1.75:1
}

TEST_CASE ("MultiComp round 2 S4: feedback and feed-forward settle at the same level", "[multicomp][p6r2]")
{
    const auto ratio = GENERATE (2.0, 4.0, 10.0);
    const auto back = steadyOutputDb (3, ratio, true, -10.0), forward = steadyOutputDb (3, ratio, false, -10.0);
    CAPTURE (ratio, back, forward);
    CHECK (std::abs (back - forward) < 0.1);
}

// S6 -----------------------------------------------------------------------------------------

TEST_CASE ("MultiComp round 2 S6: Crest lets the band react to hits over its average", "[multicomp][p6r2]")
{
    // RMS size 30 ms, a 2 ms burst 18 dB over a steady tone at the threshold, 2:1. Model (part 2):
    // 0.7 dB on the clicks with Crest Off, 2.0 at 6 dB, 0.9 at 12 dB.
    const auto clickReduction = [] (double crestDb)
    {
        auto t = plain (1);
        auto& band = t.bands[0];
        band.thresholdDb = -30.0;
        band.ratio = 2.0;
        band.kneeDb = 0.0;
        band.rmsMs = 30.0;
        band.attackMs = 1.0;
        band.releaseMs = 100.0;
        band.crestDb = crestDb;

        auto dsp = prepared (t);
        const auto tone = amplitudeFor (-30.0), click = tone * std::pow (10.0, 18.0 / 20.0);
        const auto start = (int) (1.0 * rate), length = (int) (0.002 * rate);
        const Signal signal = [=] (int i) { return (i >= start && i < start + length ? click : tone) * std::sin (2.0 * pi * 1000.0 * i / rate); };

        auto worst = 0.0;
        run (*dsp, signal, (int) (1.1 * rate), [&] (int end)
        {
            const auto reduction = (double) dsp->takeGainReduction (0);

            if (end > start)
                worst = std::max (worst, reduction);
        });

        return worst;
    };

    const auto off = clickReduction (MultiCompDsp::crestOffDb), at12 = clickReduction (12.0), at6 = clickReduction (6.0);
    CAPTURE (off, at12, at6);
    CHECK (at12 > off + 0.1);
    CHECK (at6 > at12 + 0.3);
}

// S7 -----------------------------------------------------------------------------------------

namespace
{
// Two bands split at 600 Hz, each at Threshold -30 dB, 2:1, Knee 0, RMS 20 ms. Band 1 hears a
// 300 Hz tone at lowDb, band 2 a 3 kHz tone 6 dB over: band 2's steady reduction.
double band2Reduction (double adaptive, double lowDb, double band1Adaptive = 0.0)
{
    auto t = plain (2);
    t.bands[0].topHz = 600.0;

    for (auto& band : t.bands)
    {
        band.thresholdDb = -30.0;
        band.ratio = 2.0;
        band.kneeDb = 0.0;
        band.rmsMs = 20.0;
    }

    t.bands[0].adaptive = band1Adaptive;
    t.bands[1].adaptive = adaptive;

    auto dsp = prepared (t);
    const auto low = lowDb > -200.0 ? amplitudeFor (lowDb) : 0.0, high = amplitudeFor (-24.0);
    const Signal signal = [=] (int i) { return low * std::sin (2.0 * pi * 300.0 * i / rate) + high * std::sin (2.0 * pi * 3000.0 * i / rate); };

    auto reduction = 0.0;
    run (*dsp, signal, (int) (2.0 * rate), [&] (int end)
    {
        const auto r = (double) dsp->takeGainReduction (1);

        if (end > (int) (1.5 * rate))
            reduction = std::max (reduction, r);
    });

    return reduction;
}
} // namespace

TEST_CASE ("MultiComp round 2 S7: Adaptive eases a band while the band below compresses", "[multicomp][p6r2]")
{
    // Model (part 3), band 1 9 dB over: band 2 reduces 3.0 dB at 0, 0.8 at 50 %, none at 100 %.
    const auto at0 = band2Reduction (0.0, -21.0), at50 = band2Reduction (0.5, -21.0), at100 = band2Reduction (1.0, -21.0);
    CAPTURE (at0, at50, at100);
    CHECK (at0 == Catch::Approx (3.0).margin (0.2));
    CHECK (at50 == Catch::Approx (0.8).margin (0.2));
    CHECK (at100 < 0.2);

    // Band 1 quiet: 3 dB at every setting.
    CHECK (band2Reduction (1.0, -300.0) == Catch::Approx (3.0).margin (0.2));
}

TEST_CASE ("MultiComp round 2 S7: band 1's Adaptive does nothing", "[multicomp][p6r2]")
{
    auto t = plain (2);
    t.bands[0].thresholdDb = t.bands[1].thresholdDb = -30.0;

    const auto render = [&t] (double adaptive)
    {
        auto targets = t;
        targets.bands[0].adaptive = adaptive;
        auto dsp = prepared (targets);
        return run (*dsp, [] (int i) { return 0.3 * std::sin (2.0 * pi * 200.0 * i / rate) + 0.2 * std::sin (2.0 * pi * 2500.0 * i / rate); }, 24000);
    };

    CHECK (render (0.0) == render (1.0));
}

// S8 -----------------------------------------------------------------------------------------

TEST_CASE ("MultiComp round 2 S8: Optical holds the static curve and releases as Comp's Optical", "[multicomp][p6r2]")
{
    // A 1 kHz tone 12 dB over for 1 s at 2:1, then silence. Both settle at 6 dB; afterwards
    // Optical releases as an OpticalFollower given the same step does.
    const auto trace = [] (bool optical)
    {
        auto t = plain (1);
        auto& band = t.bands[0];
        band.thresholdDb = -30.0;
        band.ratio = 2.0;
        band.kneeDb = 0.0;
        band.attackMs = 10.0;
        band.releaseMs = 200.0;
        band.autoRelease = false;
        band.optical = optical;
        t.dspRevision = 2;   // no hold, so the step is the follower's alone

        auto dsp = prepared (t);
        std::vector<double> reductions;
        const auto stop = (int) (1.0 * rate);
        const Signal signal = [=] (int i) { return i < stop ? amplitudeFor (-18.0) * std::sin (2.0 * pi * 1000.0 * i / rate) : 0.0; };

        run (*dsp, signal, (int) (1.6 * rate), [&] (int) { reductions.push_back ((double) dsp->takeGainReduction (0)); });
        return reductions;
    };

    const auto normal = trace (false), optical = trace (true);
    const auto settledBlock = (size_t) (0.95 * rate / 128);
    CHECK (normal[settledBlock] == Catch::Approx (6.0).margin (0.2));
    CHECK (optical[settledBlock] == Catch::Approx (6.0).margin (0.2));

    // The reference: Comp's follower given 6 dB for a second, then 0 (the RMS empties in a few ms).
    fancy::dsp::OpticalFollower reference;
    reference.set (10.0, 200.0, false, 0.0, rate);

    for (int i = 0; i < (int) rate; ++i)
        reference.follow (6.0);

    // Model (scratch mc_r2.py): 0.05 s Normal 4.9, Optical 3.1 (Comp's 2.9); 0.1 s 3.8, 2.5 (2.4);
    // 0.3 s 1.4, 1.6 (1.5), where the two cross.
    for (const auto after : { 0.05, 0.1, 0.3 })
    {
        fancy::dsp::OpticalFollower copy = reference;

        for (int i = 0; i < (int) (after * rate); ++i)
            copy.follow (0.0);

        const auto block = (size_t) ((1.0 + after) * rate / 128);
        CAPTURE (after, normal[block], optical[block], copy.fast + copy.slow);
        CHECK (optical[block] == Catch::Approx (copy.fast + copy.slow).margin (0.4));

        if (after < 0.2)
            CHECK (normal[block] - optical[block] > 1.0);
    }
}

// The plug-in ---------------------------------------------------------------------------------

TEST_CASE ("MultiComp round 2: the defaults and the appended parameters", "[multicomp][p6r2]")
{
    MultiCompProcessor processor;
    auto& apvts = processor.getApvts();
    const auto defaultOf = [&apvts] (const juce::String& id)
    {
        auto* p = apvts.getParameter (id);
        return p->convertFrom0to1 (p->getDefaultValue());
    };

    // S5.
    const float attacks[] { 20.0f, 10.0f, 5.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f };
    const float releases[] { 200.0f, 120.0f, 100.0f, 60.0f, 60.0f, 60.0f, 60.0f, 60.0f };

    for (int band = 0; band < multicomp::maxBands; ++band)
    {
        CAPTURE (band);
        CHECK (defaultOf (MultiCompProcessor::id (band, "att")) == Catch::Approx (attacks[band]).margin (0.05));
        CHECK (defaultOf (MultiCompProcessor::id (band, "rel")) == Catch::Approx (releases[band]).margin (0.05));
    }

    // S6 to S8, appended: Off, 0 and Normal.
    const auto& parameters = processor.getParameters();
    const auto idAt = [&parameters] (int i) { return dynamic_cast<const juce::RangedAudioParameter*> (parameters[i])->getParameterID(); };
    const auto first = parameters.size() - 3 * multicomp::maxBands;

    for (int band = 0; band < multicomp::maxBands; ++band)
    {
        CHECK (idAt (first + 3 * band) == MultiCompProcessor::id (band, "crest"));
        CHECK (idAt (first + 3 * band + 1) == MultiCompProcessor::id (band, "adapt"));
        CHECK (idAt (first + 3 * band + 2) == MultiCompProcessor::id (band, "opto"));
        CHECK (defaultOf (MultiCompProcessor::id (band, "crest")) == (float) MultiCompDsp::crestOffDb);
        CHECK (defaultOf (MultiCompProcessor::id (band, "adapt")) == 0.0f);
        CHECK (defaultOf (MultiCompProcessor::id (band, "opto")) == 0.0f);
    }

    CHECK (processor.getDspRevision() == 3);
}

TEST_CASE ("multicomp round 2 cpu measurement", "[.measure]")
{
    // S3: Dynamic phase against LR 24 at 4 and 8 bands, §0.4 (five runs, the median, against Comp).
    constexpr int blockSize = 128, runs = 5;
    const auto numSamples = (int) (4.0 * rate);
    const auto comp = fancytest::compDefaultCpu();

    std::mt19937 random (4);
    std::uniform_real_distribution<float> noise (-0.5f, 0.5f);
    std::vector<float> input ((size_t) numSamples);

    for (auto& sample : input)
        sample = noise (random);

    const auto measure = [&] (const MultiCompDsp::Targets& targets)
    {
        std::vector<double> results;

        for (int r = 0; r < runs; ++r)
        {
            auto dsp = prepared (targets);
            auto left = input, right = input;
            std::chrono::duration<double> spent {};

            for (int start = 0; start + blockSize <= numSamples; start += blockSize)
            {
                float* channels[] { left.data() + start, right.data() + start };
                const auto begin = std::chrono::steady_clock::now();
                dsp->setTargets (targets);
                dsp->process (channels, 2, nullptr, 0, blockSize);
                spent += std::chrono::steady_clock::now() - begin;
            }

            results.push_back (100.0 * spent.count() / ((double) numSamples / rate));
        }

        std::sort (results.begin(), results.end());
        return results[(size_t) runs / 2];
    };

    const auto ratio = [comp] (double value) { return comp > 0.0 ? value / comp : 0.0; };

    for (const auto numBands : { 4, 8 })
    {
        MultiCompDsp::Targets t;
        t.numBands = numBands;
        t.dspRevision = MultiCompDsp::latestDspRevision;

        for (auto& band : t.bands)
            band.thresholdDb = -20.0;

        t.crossover = multicomp::CrossoverType::lr24;
        const auto lr24 = measure (t);
        t.crossover = multicomp::CrossoverType::dynamic;
        const auto dynamic = measure (t);

        std::printf ("multicomp round 2 cpu (S3), %d bands at -20 dB: LR 24 %.3f %% (%.2f x Comp), Dynamic phase %.3f %% (%.2f x Comp), %.2f x LR 24\n",
                     numBands, lr24, ratio (lr24), dynamic, ratio (dynamic), dynamic / lr24);
    }

    // Round 2's own costs, 4 bands LR 24: revision 2 against 3, every band in Feedback (S4), Crest
    // 12 dB, Adaptive 50 % and Optical.
    MultiCompDsp::Targets t;

    for (auto& band : t.bands)
        band.thresholdDb = -20.0;

    t.dspRevision = 2;
    const auto revision2 = measure (t);
    t.dspRevision = 3;
    const auto revision3 = measure (t);

    for (auto& band : t.bands)
        band.feedback = true;

    const auto feedback = measure (t);

    for (auto& band : t.bands)
    {
        band.feedback = false;
        band.crestDb = 12.0;
        band.adaptive = 0.5;
        band.optical = true;
    }

    const auto everything = measure (t);

    std::printf ("multicomp round 2 cpu, 4 bands LR 24 at -20 dB: revision 2 %.3f %%, revision 3 %.3f %%, all Feedback %.3f %%, "
                 "Crest + Adaptive + Optical %.3f %% (Comp %.3f %%)\n",
                 revision2, revision3, feedback, everything, comp);
}
