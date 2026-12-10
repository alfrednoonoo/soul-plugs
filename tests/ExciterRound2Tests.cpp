// Phase 6 round 2 for Soul Exciter (docs/phase6-design/exciter.md): revision 2's P6-EXCITER-S1 (the
// linear part skips the post high-pass, so no notch at Freq), and Density (S2) and Harmonics only
// (S3) in every revision. Figures from docs/phase6-design/exciter-model.py, with the linear part
// taken about the bias (the As built says why).

#include "ExciterDsp.h"
#include "ExciterProcessor.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <fancy/Decibels.h>
#include <fancy/dsp/Biquad.h>
#include <fancy/dsp/Svf.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double pi = std::numbers::pi;
constexpr double rate = 48000.0;

double toDb (double ratio)
{
    return 20.0 * std::log10 (std::max (ratio, 1.0e-30));
}

// Drum Snap at a revision: Freq 2 kHz, Clip Boost 9 dB, Harmonics 50 %, Mix Back -6 dB, 4x.
ExciterDsp::Targets drumSnap (int revision)
{
    ExciterDsp::Targets t;
    t.frequencyHz = 2000.0;
    t.boostGain = fancy::dbToGain (9.0);
    t.harmonics = 0.5;
    t.mixBackGain = fancy::dbToGain (-6.0);
    t.character = 0.5;
    t.oversampling = ExciterDsp::x4;
    t.dspRevision = revision;
    return t;
}

// Renders the same signal on both channels in 256-sample blocks and returns the left. change, if
// given, moves the targets at each block's first sample.
std::vector<float> render (ExciterDsp::Targets t, const std::vector<float>& input, int* latency = nullptr,
                           const std::function<void (ExciterDsp::Targets&, int)>& change = {})
{
    ExciterDsp dsp;
    dsp.prepare (rate);
    dsp.snapToTargets (t);

    auto left = input, right = input;
    const auto numSamples = (int) input.size();

    for (int start = 0; start < numSamples; start += 256)
    {
        const auto count = std::min (256, numSamples - start);

        if (change)
            change (t, start);

        dsp.setTargets (t);
        float* channels[] { left.data() + start, right.data() + start };
        dsp.process (channels, 2, count);
    }

    if (latency != nullptr)
        *latency = dsp.getLatencySamples();

    return left;
}

std::vector<float> tone (double hz, double peak, double seconds)
{
    std::vector<float> x ((size_t) (seconds * rate));

    for (size_t i = 0; i < x.size(); ++i)
        x[i] = (float) (peak * std::sin (2.0 * pi * hz * (double) i / rate));

    return x;
}

// A Hann-windowed DFT at one frequency: the amplitude of a sine there.
double amplitude (const std::vector<float>& x, double hz, int from, int count)
{
    double re = 0.0, im = 0.0, weight = 0.0;

    for (int i = 0; i < count; ++i)
    {
        const auto w = 0.5 - 0.5 * std::cos (2.0 * pi * i / (count - 1));
        const auto phase = 2.0 * pi * hz * i / rate;
        re += (double) x[(size_t) (from + i)] * w * std::cos (phase);
        im -= (double) x[(size_t) (from + i)] * w * std::sin (phase);
        weight += w;
    }

    return 2.0 * std::sqrt (re * re + im * im) / weight;
}

// The deepest dip of the low-level response (output against input), 1/12 octave apart.
double deepestDipDb (const ExciterDsp::Targets& t, double fromHz, double toHz, double& at)
{
    constexpr int window = 4096;
    auto deepest = 100.0;

    for (auto hz = fromHz; hz <= toHz * 1.0001; hz *= std::pow (2.0, 1.0 / 12.0))
    {
        const auto in = tone (hz, 0.01, 0.2);
        const auto out = render (t, in);
        const auto from = (int) in.size() - window;
        const auto db = toDb (amplitude (out, hz, from, window) / amplitude (in, hz, from, window));

        if (db < deepest)
        {
            deepest = db;
            at = hz;
        }
    }

    return deepest;
}

// Harmonics 2 to 5 of a 4 kHz tone against the tone, in dB: Freq 2 kHz, Clip Boost 9 dB.
double harmonicsDb (int revision, double density, double peakDb)
{
    ExciterDsp::Targets t;
    t.frequencyHz = 2000.0;
    t.boostGain = fancy::dbToGain (9.0);
    t.harmonics = 1.0;
    t.mixBackGain = 1.0;
    t.character = 0.5;
    t.density = density;
    t.dspRevision = revision;

    const auto peak = std::pow (10.0, peakDb / 20.0);
    const auto in = tone (4000.0, peak, 0.25);
    const auto out = render (t, in);

    constexpr int window = 8192;
    const auto from = (int) in.size() - window;
    auto sum = 0.0;

    for (int k = 2; k <= 5; ++k)
        sum += std::pow (amplitude (out, 4000.0 * k, from, window), 2.0);

    return toDb (std::sqrt (sum) / peak);
}

// The largest step from one sample to the next in [from, to).
double largestStep (const std::vector<float>& x, int from, int to)
{
    auto largest = 0.0;

    for (int i = std::max (1, from); i < to; ++i)
        largest = std::max (largest, std::abs ((double) x[(size_t) i] - (double) x[(size_t) i - 1]));

    return largest;
}
} // namespace

TEST_CASE ("Exciter S1: revision 2 has no notch at Freq on Drum Snap; revision 1 keeps it", "[exciter][p6r2]")
{
    // The model: revision 1 dips -4.0 dB at 2.2 kHz (the curve's slope at Character 50 % is 0.94),
    // revision 2 -1.1 dB at 1.1 kHz.
    double atOld = 0.0, atNew = 0.0;
    const auto old = deepestDipDb (drumSnap (1), 400.0, 8000.0, atOld);
    const auto now = deepestDipDb (drumSnap (2), 400.0, 8000.0, atNew);

    // Revision 1's linear part carries the ADAA's half sample at 192 kHz, which the model leaves
    // out: up to about 0.3 dB at the notch.
    CAPTURE (old, atOld, now, atNew);
    CHECK (old < -3.0);
    CHECK (now > -1.5);
    CHECK (atNew < 1500.0);
}

TEST_CASE ("Exciter S1: revision 2 has no notch at Band 2's Freq 2 either", "[exciter][p6r2]")
{
    // Band 2 alone (Harmonics 0) at 500 Hz under Freq 2 kHz, Clip Boost 0 dB, Harmonics 2 and Mix
    // Back at 100 %. The model: revision 1 -5.7 dB at 534 Hz, revision 2 -1.4 dB at 266 Hz.
    auto t = drumSnap (1);
    t.boostGain = 1.0;
    t.harmonics = 0.0;
    t.harmonics2 = 1.0;
    t.frequency2Hz = 500.0;
    t.mixBackGain = 1.0;

    double atOld = 0.0, atNew = 0.0;
    const auto old = deepestDipDb (t, 150.0, 4000.0, atOld);
    t.dspRevision = 2;
    const auto now = deepestDipDb (t, 150.0, 4000.0, atNew);

    CAPTURE (old, atOld, now, atNew);
    CHECK (old < -4.0);
    CHECK (now > -1.8);
}

TEST_CASE ("Exciter S1: revision 2's top end is the same with Oversampling Off as at 4x", "[exciter][p6r2]")
{
    // A -40 dBFS 20 kHz tone on Drum Snap at Character 100 % (the curve's slope at its bias is 1).
    // Revision 1 at Off loses about 4 dB there to the ADAA's half sample; revision 2's linear part
    // never passes the curve.
    auto t = drumSnap (2);
    t.character = 1.0;

    const auto in = tone (20000.0, 0.01, 0.2);
    constexpr int window = 4096;
    const auto from = (int) in.size() - window;

    const auto levelAt = [&] (int oversampling)
    {
        t.oversampling = oversampling;
        return toDb (amplitude (render (t, in), 20000.0, from, window) / amplitude (in, 20000.0, from, window));
    };

    const auto off = levelAt (ExciterDsp::off), x4 = levelAt (ExciterDsp::x4);
    CAPTURE (off, x4);
    CHECK (std::abs (off - x4) < 0.1);
    CHECK (x4 > 4.0);
}

TEST_CASE ("Exciter S1: the harmonics are revision 1's, less the linear part about the bias", "[exciter][p6r2]")
{
    // At Off, revision 1's added part is the curve's whole output through the post high-pass and
    // the low-pass; revision 2's Harmonics only is the curve's output less slope (bias) times the
    // two-sample average of its input, through the same filters. Rebuilding that linear part here,
    // the two agree within -80 dB of the tones.
    ExciterDsp::Targets t;
    t.frequencyHz = 3000.0;
    t.boostGain = fancy::dbToGain (12.0);
    t.harmonics = 1.0;
    t.mixBackGain = 1.0;
    t.character = 0.5;
    t.oversampling = ExciterDsp::off;
    t.listen = true;
    t.dspRevision = 1;

    auto in = tone (4000.0, 0.25, 0.3);
    const auto second = tone (7100.0, 0.25, 0.3);

    for (size_t i = 0; i < in.size(); ++i)
        in[i] += second[i];

    const auto whole = render (t, in);
    t.dspRevision = 2;
    t.harmonicsOnly = true;
    const auto harmonics = render (t, in);

    constexpr double q = 0.70710678118654752;
    fancy::dsp::SvfCoefficients c;
    c.set (std::exp (std::log (3000.0)), q, rate);
    fancy::dsp::Svf pre, post;
    fancy::dsp::Biquad lowPass;
    lowPass.setButterworthLowPass (0.45 * rate, rate);

    const auto slope = ExciterDsp::shapeSlope (0.375);
    auto previous = 0.0, worst = 0.0;

    for (size_t i = 0; i < in.size(); ++i)
    {
        const auto u = (double) (float) (pre.tick (c, (double) in[i]).high * t.boostGain);
        const auto linear = lowPass.process (post.tick (c, slope * 0.5 * (u + previous)).high);
        previous = u;

        // The first sample's ADAA starts from 0, not the bias; its trace is gone by 50 ms.
        if (i >= (size_t) (0.05 * rate))
            worst = std::max (worst, std::abs ((double) whole[i] - (double) harmonics[i] - linear));
    }

    CAPTURE (worst);
    CHECK (worst < 0.25 * 1.0e-4);
}

TEST_CASE ("Exciter S1: at Harmonics 0, revision 2 is the delayed input, to the bit", "[exciter][p6r2]")
{
    const auto oversampling = GENERATE (0, 2);
    INFO ("oversampling " << oversampling);

    auto t = drumSnap (2);
    t.harmonics = 0.0;
    t.oversampling = oversampling;

    std::mt19937 random (7);
    std::uniform_real_distribution<float> noise (-0.8f, 0.8f);
    std::vector<float> in ((size_t) (0.2 * rate));

    for (auto& v : in)
        v = noise (random);

    int latency = 0;
    const auto out = render (t, in, &latency);

    for (size_t i = (size_t) latency; i < in.size(); ++i)
        REQUIRE (out[i] == in[i - (size_t) latency]);
}

TEST_CASE ("Exciter S3: Harmonics only adds nothing at the tone's own frequency", "[exciter][p6r2]")
{
    // A -60 dBFS 3 kHz tone, Clip Boost 0 dB, Harmonics and Mix Back 100 %: what's added at 3 kHz
    // is the curve's compression, under -100 dB of the tone. Off, the shelf adds several dB.
    const auto revision = GENERATE (0, 1, 2);
    INFO ("revision " << revision);

    ExciterDsp::Targets t;
    t.frequencyHz = 2000.0;
    t.harmonics = 1.0;
    t.mixBackGain = 1.0;
    t.dspRevision = revision;

    const auto in = tone (3000.0, 0.001, 0.3);
    constexpr int window = 8192;
    const auto from = (int) in.size() - window;

    const auto addedAt3k = [&] (bool harmonicsOnly)
    {
        t.harmonicsOnly = harmonicsOnly;
        int latency = 0;
        const auto out = render (t, in, &latency);
        std::vector<float> added (in.size());

        for (size_t i = (size_t) latency; i < in.size(); ++i)
            added[i] = (float) ((double) out[i] - (double) in[i - (size_t) latency]);

        return toDb (amplitude (added, 3000.0, from, window) / 0.001);
    };

    const auto on = addedAt3k (true), off = addedAt3k (false);
    CAPTURE (on, off);
    CHECK (on < -100.0);
    CHECK (off > -6.0);
}

TEST_CASE ("Exciter S3: turning Harmonics only on and off under a tone makes no click", "[exciter][p6r2]")
{
    // A 3 kHz tone at -12 dBFS on Drum Snap at Harmonics 100 %: on at 0.4 s, off at 0.8 s. The
    // largest step from sample to sample around each switch stays within the settled ones'.
    const auto revision = GENERATE (1, 2);
    INFO ("revision " << revision);

    auto t = drumSnap (revision);
    t.harmonics = 1.0;

    const auto in = tone (3000.0, 0.25, 1.2);
    const auto on = (int) (0.4 * rate), off = (int) (0.8 * rate);
    const auto out = render (t, in, nullptr, [&] (ExciterDsp::Targets& targets, int start) { targets.harmonicsOnly = start >= on && start < off; });

    const auto settled = std::max ({ largestStep (out, (int) (0.2 * rate), on - 256),
                                     largestStep (out, on + (int) (0.1 * rate), off - 256),
                                     largestStep (out, off + (int) (0.1 * rate), (int) out.size()) });
    const auto switching = std::max (largestStep (out, on - 256, on + (int) (0.1 * rate)), largestStep (out, off - 256, off + (int) (0.1 * rate)));

    // In revision 1 the fade into the split and the linear part's fade out run together over the
    // same 10 ms, so a mix between them can step a little further than either settled state (run
    // 48652295413: 2.6 % over). A click would be several times the settled step.
    CAPTURE (settled, switching);
    CHECK (switching <= 1.05 * settled);
}

TEST_CASE ("Exciter S2: at Density 100 % the harmonics stay at one level from -40 to -6 dBFS", "[exciter][p6r2]")
{
    // The model: -15.4 dB at every level from -40 to -6 dBFS at 100 %; at 0 %, -44.1 to -9.2.
    const auto revision = GENERATE (1, 2);
    INFO ("revision " << revision);

    auto lowest = 100.0, highest = -100.0, lowestClassic = 100.0, highestClassic = -100.0;

    for (const auto level : { -40.0, -30.0, -18.0, -12.0, -6.0 })
    {
        const auto dense = harmonicsDb (revision, 1.0, level);
        const auto classic = harmonicsDb (revision, 0.0, level);
        UNSCOPED_INFO (level << " dBFS: Density 100 % " << dense << " dB, 0 % " << classic << " dB");
        lowest = std::min (lowest, dense);
        highest = std::max (highest, dense);
        lowestClassic = std::min (lowestClassic, classic);
        highestClassic = std::max (highestClassic, classic);
    }

    CHECK (highest - lowest < 1.0);
    CHECK (highestClassic - lowestClassic > 25.0);
}

TEST_CASE ("Exciter S2: under Density's floor the harmonics fall with the signal", "[exciter][p6r2]")
{
    // Under -50 dBFS the scale stops growing: the model gives -26.1 dB at -60 dBFS and -36.1 at -70.
    const auto at60 = harmonicsDb (2, 1.0, -60.0), at70 = harmonicsDb (2, 1.0, -70.0);
    CAPTURE (at60, at70);
    CHECK (at60 - at70 > 9.0);
    CHECK (at60 < -20.0);
}

TEST_CASE ("Exciter S2: a hit after near-silence gets the same harmonics at its onset as later", "[exciter][p6r2]")
{
    // White noise at -70 dBFS RMS, then a 4 kHz tone at -12 dBFS peak from 0.1 s; Density 100 %,
    // Harmonics only, Listen. The added part at the tone's frequency over the hit's first 2 ms
    // against 20 to 30 ms: the model gives -17.3 and -16.6 dB with the instant attack (a 1 ms
    // attack would give -1.2 and -15.6: the curve at its limit, cancelling the hit).
    ExciterDsp::Targets t;
    t.frequencyHz = 2000.0;
    t.boostGain = fancy::dbToGain (9.0);
    t.harmonics = 1.0;
    t.mixBackGain = 1.0;
    t.character = 0.5;
    t.density = 1.0;
    t.harmonicsOnly = true;
    t.listen = true;
    t.dspRevision = 2;

    const auto onset = (int) (0.1 * rate);
    std::vector<float> in ((size_t) (0.2 * rate));
    std::mt19937 random (2);
    std::normal_distribution<double> noise (0.0, std::pow (10.0, -70.0 / 20.0));

    for (size_t i = 0; i < in.size(); ++i)
    {
        auto x = noise (random);

        if ((int) i >= onset)
            x += 0.2512 * std::sin (2.0 * pi * 4000.0 * (double) ((int) i - onset) / rate);

        in[i] = (float) x;
    }

    int latency = 0;
    const auto out = render (t, in, &latency);

    const auto relative = [&] (double fromMs, double toMs)
    {
        const auto from = onset + (int) (fromMs * 0.001 * rate);
        const auto count = (int) ((toMs - fromMs) * 0.001 * rate);
        return toDb (amplitude (out, 4000.0, from + latency, count) / amplitude (in, 4000.0, from, count));
    };

    const auto first = relative (0.0, 2.0), later = relative (20.0, 30.0);
    CAPTURE (first, later, latency);
    CHECK (std::abs (first - later) < 1.5);
    CHECK (first < -10.0);
}

TEST_CASE ("Exciter S2: the THD read-out doesn't move with Density", "[exciter][p6r2]")
{
    auto t = drumSnap (2);
    const auto classic = ExciterProcessor::analyse (t);
    t.density = 1.0;
    const auto dense = ExciterProcessor::analyse (t);

    CAPTURE (classic.thdPercent, dense.thdPercent);
    REQUIRE (classic.thdPercent > 0.1f);
    CHECK (std::abs (dense.thdPercent / classic.thdPercent - 1.0f) < 0.1f);
}

TEST_CASE ("Exciter D3: in revision 1, Density keeps today's notch", "[exciter][p6r2]")
{
    // Density barely on engages the split; revision 1's linear part passes both high-passes, so
    // Drum Snap still dips as today (about -4 dB), not as revision 2 (-1.1).
    auto t = drumSnap (1);
    t.density = 0.01;

    double at = 0.0;
    const auto dip = deepestDipDb (t, 1000.0, 5000.0, at);
    CAPTURE (dip, at);
    CHECK (dip < -3.5);
}

TEST_CASE ("Exciter D3: in revision 1, Density moving in and out under a tone makes no click", "[exciter][p6r2]")
{
    // Density to 50 % at 0.4 s and back to 0 at 0.8 s: the split fades in and out over 10 ms against
    // today's path, and Density glides over 20 ms.
    auto t = drumSnap (1);
    t.harmonics = 1.0;

    const auto in = tone (3000.0, 0.25, 1.4);
    const auto on = (int) (0.4 * rate), off = (int) (0.8 * rate);
    const auto out = render (t, in, nullptr, [&] (ExciterDsp::Targets& targets, int start) { targets.density = start >= on && start < off ? 0.5 : 0.0; });

    const auto settled = std::max ({ largestStep (out, (int) (0.2 * rate), on - 256),
                                     largestStep (out, on + (int) (0.1 * rate), off - 256),
                                     largestStep (out, off + (int) (0.1 * rate), (int) out.size()) });
    const auto switching = std::max (largestStep (out, on - 256, on + (int) (0.1 * rate)), largestStep (out, off - 256, off + (int) (0.1 * rate)));

    CAPTURE (settled, switching);
    CHECK (switching <= 1.05 * settled);

    for (const auto v : out)
        REQUIRE (std::isfinite (v));
}

TEST_CASE ("exciter round2 cpu measurement", "[.measure]")
{
    struct Row
    {
        const char* name;
        int revision;
        double density;
        bool harmonicsOnly;
    };

    const auto measure = [] (const ExciterDsp::Targets& targets)
    {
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
            ExciterDsp dsp;
            dsp.prepare (rate);
            dsp.snapToTargets (targets);

            auto data = input;
            std::chrono::duration<double> spent {};

            for (int start = 0; start + blockSize <= numSamples; start += blockSize)
            {
                float* channels[] { data.data() + start, data.data() + numSamples + start };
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

    ExciterDsp::Targets base;
    base.harmonics = 0.5;
    base.dspRevision = 1;
    const auto reference = measure (base);

    for (const auto& row : { Row { "revision 2", 2, 0.0, false }, Row { "revision 2, Density 100 %", 2, 1.0, false },
                             Row { "revision 2, Harmonics only", 2, 0.0, true }, Row { "revision 1, Density 100 %", 1, 1.0, false } })
    {
        auto t = base;
        t.dspRevision = row.revision;
        t.density = row.density;
        t.harmonicsOnly = row.harmonicsOnly;
        const auto spent = measure (t);

        std::printf ("exciter round2 cpu (median of 5, 48 kHz, 128 samples, 4x, Harmonics 50 %%), %s: %.3f %% against revision 1's %.3f %% (%+.1f %%)\n",
                     row.name, spent, reference, 100.0 * (spent / reference - 1.0));
    }

    SUCCEED();
}
