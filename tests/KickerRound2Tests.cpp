// Phase 6 round 2: Soul Kicker's revision 2 (KICKER-S1, KICKER-1, KICKER-S3, KICKER-S4) and the
// appended Lookahead (KICKER-S2) and Boost length (KICKER-S5), docs/phase6-design/kicker.md. The
// figures come from docs/phase6-design/kicker-model.py, with revision 2 as its variant E plus the
// 25 ms window. LegacyKickerV175Dsp is the engine as released in v1.7.5 (revisions 0 and 1).

#include "KickerDsp.h"
#include "KickerProcessor.h"
#include "LegacyKickerV175Dsp.h"
#include "SubGenerator.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <fancy/dsp/Biquad.h>
#include <fancy/dsp/Svf.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double rate = 48000.0;
constexpr double pi = std::numbers::pi;
constexpr double q4a = 0.54119610014619698, q4b = 1.3065629648763766;

using Signal = std::vector<double>;

double db (double power) { return 10.0 * std::log10 (std::max (power, 1.0e-30)); }

double energy (const Signal& x, size_t from, size_t count)
{
    auto sum = 0.0;

    for (size_t i = from; i < std::min (x.size(), from + count); ++i)
        sum += x[i] * x[i];

    return sum;
}

double rmsDb (const Signal& x, size_t from, size_t to) { return db (energy (x, from, to - from) / (double) (to - from)); }

size_t at (double seconds) { return (size_t) (seconds * rate); }

// The model's lp4: the generator's 4th-order Butterworth low-pass.
Signal lowPass4 (const Signal& x, double hz)
{
    fancy::dsp::SvfCoefficients a, b;
    a.set (hz, q4a, rate);
    b.set (hz, q4b, rate);
    fancy::dsp::Svf s1, s2;
    Signal y (x.size());

    for (size_t i = 0; i < x.size(); ++i)
        y[i] = s2.tick (b, s1.tick (a, x[i]).low).low;

    return y;
}

// An 8th-order Butterworth high-pass, for what a fade puts above the sub.
Signal highPass8 (Signal x, double hz)
{
    for (const auto q : { 0.50979557910415916, 0.60134488693504529, 0.89997622313641570, 2.5629154477415055 })
    {
        fancy::dsp::SvfCoefficients c;
        c.set (hz, q, rate);
        fancy::dsp::Svf s;

        for (auto& v : x)
            v = s.tick (c, v).high;
    }

    return x;
}

Signal highPass15 (const Signal& x)
{
    fancy::dsp::Biquad h;
    h.setButterworthHighPass (15.0, rate);
    Signal y (x.size());

    for (size_t i = 0; i < x.size(); ++i)
        y[i] = h.process (x[i]);

    return y;
}

// Auto gain's reference kick (measureGainDb): 50 + 70 e^(-t/30 ms) Hz, 0.5 e^(-t/150 ms),
// restarting at phase 0 every `period` seconds. With `ideal`, the ideal sub: half the kick's own
// phase at its level, through the Sub low-pass (120 Hz) and the 15 Hz high-pass.
Signal referenceKick (int hits, double period, Signal* ideal = nullptr)
{
    const auto n = (size_t) (hits * period * rate);
    Signal x (n), half (n);
    auto phase = 0.0, sourcePhase = 0.0;

    for (size_t i = 0; i < n; ++i)
    {
        const auto t = std::fmod ((double) i / rate, period);

        if (t < 1.0 / rate)
            phase = sourcePhase = 0.0;

        const auto hz = 50.0 + 70.0 * std::exp (-t / 0.03);
        phase += 2.0 * pi * hz / rate;
        sourcePhase += 2.0 * pi * hz / rate;
        x[i] = 0.5 * std::exp (-t / 0.15) * std::sin (phase);
        half[i] = 0.5 * std::exp (-t / 0.15) * std::sin (sourcePhase / 2.0);
    }

    if (ideal != nullptr)
        *ideal = highPass15 (lowPass4 (half, 120.0));

    return x;
}

// The model's 808: a glide from `startHz` to `hz` over 40 ms, decaying with `decay`.
Signal note808 (double hz = 55.0, double startHz = 70.0, double decay = 0.8, double seconds = 1.2, Signal* amplitude = nullptr)
{
    const auto n = at (seconds);
    Signal x (n);
    auto phase = 0.0;

    if (amplitude != nullptr)
        amplitude->assign (n, 0.0);

    for (size_t i = 0; i < n; ++i)
    {
        const auto t = (double) i / rate;
        phase += 2.0 * pi * (hz + (startHz - hz) * std::exp (-t / 0.04)) / rate;
        const auto a = 0.5 * std::exp (-t / decay);
        x[i] = a * std::sin (phase);

        if (amplitude != nullptr)
            (*amplitude)[i] = a;
    }

    return x;
}

SubGenerator makeGenerator (int revision)
{
    SubGenerator g;
    g.prepare (rate);
    SubGenerator::Settings settings;
    settings.revision = revision;
    g.setSettings (settings);
    g.reset();
    return g;
}

// The model's thd_of: Hann window, the power near f against the power from 1.5 f to 400 Hz.
double distortionDb (const Signal& y, double f, double from, double to)
{
    const auto start = at (from), n = at (to) - at (from);
    Signal w (n);

    for (size_t i = 0; i < n; ++i)
        w[i] = y[start + i] * (0.5 - 0.5 * std::cos (2.0 * pi * (double) i / (double) (n - 1)));

    auto fundamental = 0.0, rest = 0.0;

    for (size_t k = 1; (double) k * rate / (double) n < 400.0; ++k)
    {
        const auto hz = (double) k * rate / (double) n;
        const auto inFundamental = hz > 0.8 * f && hz < 1.2 * f;

        if (! inFundamental && hz <= 1.5 * f)
            continue;

        auto re = 0.0, im = 0.0;
        const auto step = 2.0 * pi * (double) k / (double) n;

        for (size_t i = 0; i < n; ++i)
        {
            re += w[i] * std::cos (step * (double) i);
            im -= w[i] * std::sin (step * (double) i);
        }

        (inFundamental ? fundamental : rest) += re * re + im * im;
    }

    return db (rest / fundamental);
}

// Stereo through a KickerDsp (or the legacy one), in blocks; returns the left channel.
template <typename Dsp, typename Targets>
Signal runDsp (const Targets& targets, const Signal& left, const Signal& right, int blockSize = 256)
{
    Dsp dsp;
    dsp.prepare (rate);
    dsp.snapToTargets (targets);

    std::vector<float> l (left.begin(), left.end()), r (right.begin(), right.end());

    for (int start = 0; start < (int) l.size(); start += blockSize)
    {
        float* channels[] { l.data() + start, r.data() + start };
        dsp.setTargets (targets);
        dsp.process (channels, 2, std::min (blockSize, (int) l.size() - start));
    }

    return Signal (l.begin(), l.end());
}

Signal runDsp (const KickerDsp::Targets& targets, const Signal& input, int blockSize = 256)
{
    return runDsp<KickerDsp> (targets, input, input, blockSize);
}

KickerDsp::Targets subOnly (int revision)
{
    KickerDsp::Targets t;
    t.sub = true;
    t.dryGain = 0.0;
    t.subGain = 1.0;
    t.dspRevision = revision;
    return t;
}

void set (KickerProcessor& processor, const char* id, float value)
{
    auto& parameter = *processor.getApvts().getParameter (id);
    parameter.setValueNotifyingHost (parameter.convertTo0to1 (value));
}
} // namespace

// Revisions 0 and 1 ------------------------------------------------------------------------------

TEST_CASE ("Kicker round 2: revisions 0 and 1 render as v1.7.5, to the bit", "[kicker][round2]")
{
    const auto revision = GENERATE (0, 1);
    const auto variant = GENERATE (0, 1, 2, 3, 4);
    INFO ("revision " << revision << ", variant " << variant);

    // Kicks at three tempos, an 808 and a little noise, a different mix on each side.
    std::mt19937 random (7);
    std::normal_distribution<double> noise (0.0, 0.003);
    const auto kicks = referenceKick (6, 0.5);
    const auto fast = referenceKick (8, 0.3);
    const auto bass = note808();
    Signal left, right;

    for (const auto* part : { &kicks, &fast, &bass })
        for (size_t i = 0; i < part->size(); ++i)
        {
            left.push_back ((*part)[i] + noise (random));
            right.push_back (0.8 * (*part)[i] + noise (random));
        }

    LegacyKickerDspV175::Targets old;
    old.sub = variant != 0;
    old.monoWet = variant == 0;
    old.softClip = variant == 0 || variant == 3;
    old.subDivisions = variant == 2 ? 4 : 2;
    old.subMono = variant != 3;
    old.subLengthMs = variant == 2 || variant == 4 ? 150.0 : 0.0;
    old.roomCut = variant == 4;
    old.subPolarity = variant == 4;
    old.subGain = 0.7;

    KickerDsp::Targets now;
    now.sub = old.sub;
    now.monoWet = old.monoWet;
    now.softClip = old.softClip;
    now.subDivisions = old.subDivisions;
    now.subMono = old.subMono;
    now.subLengthMs = old.subLengthMs;
    now.roomCut = old.roomCut;
    now.subPolarity = old.subPolarity;
    now.subGain = old.subGain;
    now.dspRevision = revision;

    for (const auto blockSize : { 256, 77 })
    {
        const auto a = runDsp<KickerDsp> (now, left, right, blockSize);
        const auto b = runDsp<LegacyKickerDspV175> (old, left, right, blockSize);
        REQUIRE (a == b);
    }
}

TEST_CASE ("Kicker round 2: Boost at revision 2, Boost length Off, renders as v1.7.5, to the bit", "[kicker][round2]")
{
    const auto kicks = referenceKick (6, 0.5);
    LegacyKickerDspV175::Targets old;
    old.monoWet = true;
    KickerDsp::Targets now;
    now.monoWet = true;
    now.dspRevision = 2;
    now.subLookaheadMs = 10.0; // does nothing in Boost

    REQUIRE (runDsp<KickerDsp> (now, kicks, kicks) == runDsp<LegacyKickerDspV175> (old, kicks, kicks));
}

TEST_CASE ("Kicker round 2: the duck and the deferred clip render as v1.7.5 at revision 1", "[kicker][round2]")
{
    const auto kicks = referenceKick (4, 0.5);
    std::vector<float> duck (kicks.size());

    for (size_t i = 0; i < duck.size(); ++i)
        duck[i] = (float) (0.5 + 0.5 * std::cos (2.0 * pi * 2.0 * (double) i / rate));

    for (const auto sub : { false, true })
    {
        INFO ("sub " << sub);
        LegacyKickerDspV175::Targets old;
        old.sub = sub;
        old.softClip = true;
        old.bypass = false;
        KickerDsp::Targets now;
        now.sub = sub;
        now.softClip = true;
        now.dspRevision = 1;

        LegacyKickerDspV175 a;
        KickerDsp b;
        a.prepare (rate);
        b.prepare (rate);
        a.snapToTargets (old);
        b.snapToTargets (now);

        std::vector<float> la (kicks.begin(), kicks.end()), ra = la, lb = la, rb = la;
        std::vector<float> clipA (256), bypassA (256), clipB (256), bypassB (256), dryL (256), dryR (256);

        for (int start = 0; start < (int) la.size(); start += 256)
        {
            const auto count = std::min (256, (int) la.size() - start);
            float* ca[] { la.data() + start, ra.data() + start };
            float* cb[] { lb.data() + start, rb.data() + start };
            float* dry[] { dryL.data(), dryR.data() };
            const LegacyKickerDspV175::Deferred da { clipA.data(), bypassA.data() };
            const KickerDsp::Deferred dbb { clipB.data(), bypassB.data(), dry };

            a.process (ca, 2, count, duck.data() + start, &da);
            b.process (cb, 2, count, duck.data() + start, &dbb);

            REQUIRE (clipA == clipB);
            REQUIRE (bypassA == bypassB);

            // The engine hands back the input itself, which the processor used to copy.
            for (int i = 0; i < count; ++i)
                REQUIRE (dryL[(size_t) i] == (float) kicks[(size_t) (start + i)]);
        }

        REQUIRE (la == lb);
        REQUIRE (ra == rb);
    }
}

// KICKER-S1 ---------------------------------------------------------------------------------------

TEST_CASE ("Kicker round 2 (KICKER-S1): each hit gets its own sub, in pitch and in phase with the kick", "[kicker][round2]")
{
    // Kicks 1 s apart, at 120, 160 and 200 BPM. Model: median 151 cents, worst 535; every hit +;
    // spread 0.00 dB. Revision 1: 557-818 cents, polarity by chance, spread up to 1.4 dB.
    const auto [period, hits] = GENERATE (table<double, int> ({ { 1.0, 3 }, { 0.5, 8 }, { 0.375, 8 }, { 0.3, 8 } }));
    INFO ("period " << period);

    Signal ideal;
    const auto x = referenceKick (hits, period, &ideal);
    auto g = makeGenerator (2);
    Signal y (x.size()), hz (x.size());

    for (size_t i = 0; i < x.size(); ++i)
    {
        y[i] = g.process (x[i]);
        hz[i] = g.getIncrement() * rate;
    }

    std::vector<double> errors;
    auto quietest = 1.0e9, loudest = -1.0e9;

    for (int h = 1; h < hits; ++h)
    {
        const auto start = at ((double) h * period);

        for (int ms = 5; ms <= 40; ++ms)
        {
            const auto i = at ((double) h * period + ms * 0.001);
            const auto want = (50.0 + 70.0 * std::exp (-ms / 30.0)) / 2.0;
            errors.push_back (std::abs (1200.0 * std::log2 (std::max (hz[i], 1.0) / want)));
        }

        // The sub's first 60 ms goes with the ideal sub, not against it.
        auto ab = 0.0, aa = 0.0, bb = 0.0;

        for (size_t i = start; i < start + 2880; ++i)
            ab += y[i] * ideal[i], aa += y[i] * y[i], bb += ideal[i] * ideal[i];

        CHECK (ab / std::sqrt (aa * bb + 1.0e-30) > 0.3);

        // Kick plus sub (at -9 dB) over each hit's first 60 ms.
        Signal mix (2880);

        for (size_t i = 0; i < mix.size(); ++i)
            mix[i] = x[start + i] + y[start + i] * std::pow (10.0, -9.0 / 20.0);

        const auto level = rmsDb (mix, 0, mix.size());
        quietest = std::min (quietest, level);
        loudest = std::max (loudest, level);
    }

    std::sort (errors.begin(), errors.end());
    const auto median = errors[errors.size() / 2];
    INFO ("pitch error median " << median << " cents, worst " << errors.back() << "; spread " << loudest - quietest << " dB");
    CHECK (median < 200.0);
    CHECK (loudest - quietest < 0.05);
    CHECK (g.getOnsetCount() == hits);
}

TEST_CASE ("Kicker round 2 (KICKER-S1): one onset on a held 808, one per kick through hi-hat bleed", "[kicker][round2]")
{
    {
        auto g = makeGenerator (2);

        for (const auto v : note808 (55.0, 70.0, 1.2, 2.0))
            g.process (v);

        CHECK (g.getOnsetCount() == 1);
    }

    // 16ths of hi-hat-like noise at -20 dBFS, above 2 kHz, over the 120 BPM kicks.
    auto x = referenceKick (8, 0.5);
    std::mt19937 random (5);
    std::normal_distribution<double> normal;
    Signal hat (x.size(), 0.0);

    for (int k = 0; k < 32; ++k)
        for (size_t i = 0; i < at (0.03); ++i)
            hat[at (k * 0.125) + i] += 0.1 * normal (random) * std::exp (-(double) i / (0.008 * rate));

    const auto low = lowPass4 (hat, 2000.0);
    auto g = makeGenerator (2);

    for (size_t i = 0; i < x.size(); ++i)
        g.process (x[i] + hat[i] - low[i]);

    CHECK (g.getOnsetCount() == 8);
}

TEST_CASE ("Kicker round 2 (KICKER-S1): no clicks through note-offs and re-triggers", "[kicker][round2]")
{
    // KickerSubTests' clicks case at revision 2 (model: the largest step 1.27x the body's).
    Signal x (at (2.0), 0.0);

    const auto addKick = [&x] (double onset, double amplitude, double startHz, double endHz, double glide, double decay, double length)
    {
        auto phase = 0.0;

        for (auto i = at (onset); i < std::min (x.size(), at (onset) + at (length)); ++i)
        {
            const auto t = (double) (i - at (onset)) / rate;
            const auto hz = endHz + (startHz - endHz) * (glide > 0.0 ? std::exp (-t / glide) : 0.0);
            x[i] += (double) (float) (amplitude * std::exp (-t / decay) * std::sin (phase));
            phase += 2.0 * pi * hz / rate;
        }
    };

    addKick (0.05, 0.8, 90.0, 55.0, 0.02, 0.15, 0.8);
    addKick (0.40, 0.8, 90.0, 55.0, 0.02, 0.15, 0.12);
    addKick (0.60, 0.8, 90.0, 55.0, 0.02, 0.15, 0.8);
    addKick (0.68, 0.8, 90.0, 55.0, 0.02, 0.15, 0.8);
    addKick (1.30, 0.3, 70.0, 70.0, 0.0, 0.05, 0.3);

    const auto y = runDsp (subOnly (2), x, 64);

    const auto largestStep = [&y] (size_t from, size_t to)
    {
        auto step = 0.0;

        for (auto i = std::max<size_t> (1, from); i < std::min (to, y.size()); ++i)
            step = std::max (step, std::abs (y[i] - y[i - 1]));

        return step;
    };

    const auto steady = largestStep (at (0.07), at (0.2));
    const auto overall = largestStep (0, y.size());
    INFO ("steady " << steady << ", overall " << overall);
    CHECK (overall <= 1.5 * steady);
}

// KICKER-1 ----------------------------------------------------------------------------------------

TEST_CASE ("Kicker round 2 (KICKER-1): the sub's level doesn't ripple", "[kicker][round2]")
{
    // Model: distortion -126.2 steady, -75.8 on the 808 at 55 Hz, -71.3 at 45 Hz (revision 1:
    // -30.9, -31.4, -28.1); the envelope against the 808's level swings 0.004 dB (0.79); the sub
    // lasts 144 ms after the note to -40 dB (110).
    const auto sub = [] (const Signal& x)
    {
        auto g = makeGenerator (2);
        Signal y (x.size());

        for (size_t i = 0; i < x.size(); ++i)
            y[i] = g.process (x[i]);

        return y;
    };

    CHECK (distortionDb (sub (note808 (55.0, 70.0, 1.0e9)), 27.5, 0.3, 1.1) < -100.0);
    CHECK (distortionDb (sub (note808()), 27.5, 0.3, 1.1) < -70.0);
    CHECK (distortionDb (sub (note808 (45.0, 55.0)), 22.5, 0.3, 1.1) < -70.0);

    Signal amplitude;
    const auto x = note808 (55.0, 70.0, 0.8, 1.2, &amplitude);
    auto g = makeGenerator (2);
    auto low = 1.0e9, high = -1.0e9;

    for (size_t i = 0; i < x.size(); ++i)
    {
        g.process (x[i]);

        if (i >= at (0.3) && i < at (1.1))
        {
            const auto follow = 20.0 * std::log10 (g.getEnvelope() / amplitude[i]);
            low = std::min (low, follow);
            high = std::max (high, follow);
        }
    }

    INFO ("envelope against the 808 " << low << " to " << high << " dB");
    CHECK (high - low < 0.1);

    auto cut = x;
    std::fill (cut.begin() + (long) at (0.6), cut.end(), 0.0);
    const auto y = sub (cut);
    auto reference = 0.0;

    for (auto i = at (0.5); i < at (0.6); ++i)
        reference = std::max (reference, std::abs (y[i]));

    size_t last = at (0.6);

    for (auto i = at (0.6); i < y.size(); ++i)
        if (std::abs (y[i]) > reference * 0.01)
            last = i;

    INFO ("the sub lasts " << (double) (last - at (0.6)) / rate * 1000.0 << " ms after the note");
    CHECK ((double) (last - at (0.6)) / rate < 0.160);
}

TEST_CASE ("Kicker round 2 (KICKER-1): a steady tone's sub keeps its pitch, about 0.7 dB louder", "[kicker][round2]")
{
    // Model: -9.51 dB against revision 1's -10.17 over 0.3-1.1 s; both at 27.5 Hz.
    const auto x = note808 (55.0, 70.0, 1.0e9);
    Signal y1 (x.size()), y2 (x.size());
    auto g1 = makeGenerator (1), g2 = makeGenerator (2);

    for (size_t i = 0; i < x.size(); ++i)
    {
        y1[i] = g1.process (x[i]);
        y2[i] = g2.process (x[i]);
    }

    const auto lift = rmsDb (y2, at (0.3), at (1.1)) - rmsDb (y1, at (0.3), at (1.1));
    INFO ("lift " << lift << " dB");
    CHECK (lift > 0.4);
    CHECK (lift < 0.9);
    CHECK (std::abs (g2.getIncrement() * rate - 27.5) < 0.05);
    CHECK (std::abs (g1.getIncrement() * rate - 27.5) < 0.05);
}

// KICKER-S4 ---------------------------------------------------------------------------------------

TEST_CASE ("Kicker round 2 (KICKER-S4): Sub length's fade puts far less above the sub", "[kicker][round2]")
{
    // Sub length 150 ms on the 808, sub only, from the generator's start: model, above 200 Hz from
    // 25 ms before the fade to 30 ms after it, -24.5 dB at revision 1, -44.3 at revision 2.
    const auto x = note808();
    auto measure = [&x] (int revision)
    {
        auto t = subOnly (revision);
        t.subLengthMs = 150.0;
        const auto y = runDsp (t, x);
        size_t start = 0;

        while (start < y.size() && y[start] == 0.0)
            ++start;

        const auto fade = start + at (0.15);
        const auto above = highPass8 (y, 200.0);
        return db (energy (above, fade - at (0.025), at (0.025) + at (0.02) + at (0.03)));
    };

    const auto before = measure (1), after = measure (2);
    INFO ("above 200 Hz over the fade: revision 1 " << before << " dB, revision 2 " << after);
    CHECK (after < before - 15.0);
}

// KICKER-S3 ---------------------------------------------------------------------------------------

TEST_CASE ("Kicker round 2 (KICKER-S3): Auto gain leaves every factory preset at the input's loudness", "[kicker][round2]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    const auto kWeighted = [] (const Signal& x)
    {
        struct Stage { double b0, b1, b2, a1, a2; };
        constexpr Stage stages[] { { 1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585 },
                                   { 1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621 } };
        auto y = x;

        for (const auto& f : stages)
        {
            double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;

            for (auto& v : y)
            {
                const auto r = f.b0 * v + f.b1 * x1 + f.b2 * x2 - f.a1 * y1 - f.a2 * y2;
                x2 = x1, x1 = v, y2 = y1, y1 = r;
                v = r;
            }
        }

        return y;
    };

    const auto input = referenceKick (8, 0.5);
    const auto inputLoudness = rmsDb (kWeighted (input), at (3.0), at (4.0));
    KickerProcessor names;

    for (const auto& name : names.getPresets().getFactoryNames())
    {
        INFO (name);
        KickerProcessor processor;
        processor.getPresets().load (processor.getPresets().getNames().indexOf (name));
        set (processor, "autoGain", 1.0f);
        processor.setNonRealtime (true);
        REQUIRE (processor.getDspRevision() == 2);

        processor.setRateAndBufferSizeDetails (rate, 256);
        processor.prepareToPlay (rate, 256);
        juce::AudioBuffer<float> buffer (2, 256);
        juce::MidiBuffer midi;
        Signal output;

        for (size_t start = 0; start < input.size(); start += 256)
        {
            const auto count = (int) std::min<size_t> (256, input.size() - start);
            buffer.setSize (2, count, false, false, true);

            for (int i = 0; i < count; ++i)
                buffer.setSample (0, i, (float) input[start + (size_t) i]), buffer.setSample (1, i, (float) input[start + (size_t) i]);

            processor.processBlock (buffer, midi);

            for (int i = 0; i < count; ++i)
                output.push_back (buffer.getSample (0, i));
        }

        const auto left = rmsDb (kWeighted (output), at (3.0), at (4.0)) - inputLoudness;
        INFO ("loudness left after the trim " << left << " LU");
        CHECK (std::abs (left) < 0.1);
    }
}

// KICKER-S2 ---------------------------------------------------------------------------------------

TEST_CASE ("Kicker round 2 (KICKER-S2): Lookahead 10 ms brings the sub's first 10 ms near the ideal", "[kicker][round2]")
{
    // Model: -2.4 dB (1 s apart) and -4.3 (120 BPM) against the ideal over each hit's first 10 ms,
    // -25.2 and -18.5 without Lookahead.
    const auto [period, hits] = GENERATE (table<double, int> ({ { 1.0, 3 }, { 0.5, 8 } }));
    INFO ("period " << period);

    Signal ideal;
    const auto x = referenceKick (hits, period, &ideal);
    auto t = subOnly (2);
    t.subLookaheadMs = 10.0;
    const auto y = runDsp (t, x);
    const auto lookahead = at (0.01);

    for (int h = 1; h < hits; ++h)
    {
        const auto start = at ((double) h * period);
        const auto first = db (energy (y, start + lookahead, 480) / energy (ideal, start, 480));
        INFO ("hit " << h << ": " << first << " dB");
        CHECK (first > -6.0);
    }
}

TEST_CASE ("Kicker round 2 (KICKER-S2): Lookahead delays the dry path and the bypass exactly", "[kicker][round2]")
{
    const auto x = referenceKick (2, 0.5);
    const auto ms = GENERATE (5.0, 10.0, 20.0);
    const auto bypass = GENERATE (false, true);
    INFO (ms << " ms, bypass " << bypass);

    auto t = subOnly (2);
    t.subGain = 0.0;
    t.dryGain = 1.0;
    t.wetGain = 0.0;
    t.subLookaheadMs = ms;
    t.bypass = bypass;
    const auto y = runDsp (t, x);
    const auto delay = (size_t) std::lround (ms * 0.001 * rate);

    for (size_t i = 0; i < y.size(); ++i)
        REQUIRE (y[i] == (i < delay ? 0.0 : (double) (float) x[i - delay]));
}

TEST_CASE ("Kicker round 2 (KICKER-S2): Lookahead's latency is reported in Sub mode only", "[kicker][round2]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    const auto choice = GENERATE (0, 1, 2, 3);
    const auto sub = GENERATE (false, true);
    INFO ("choice " << choice << ", sub " << sub);

    KickerProcessor processor;
    set (processor, "subLookahead", (float) choice);
    set (processor, "mode", sub ? 1.0f : 0.0f);
    processor.setRateAndBufferSizeDetails (rate, 256);
    processor.prepareToPlay (rate, 256);

    const auto expected = sub ? (int) std::lround (KickerProcessor::lookaheadMs (choice) * 0.001 * rate) : 0;
    CHECK (processor.getLatencySamples() == expected);

    // And after a block, and after switching mode while playing.
    juce::AudioBuffer<float> buffer (2, 256);
    buffer.clear();
    juce::MidiBuffer midi;
    processor.processBlock (buffer, midi);
    CHECK (processor.getLatencySamples() == expected);

    set (processor, "mode", sub ? 0.0f : 1.0f);
    processor.processBlock (buffer, midi);
    CHECK (processor.getLatencySamples() == (sub ? 0 : (int) std::lround (KickerProcessor::lookaheadMs (choice) * 0.001 * rate)));
}

TEST_CASE ("Kicker round 2 (KICKER-S2): switching mode with Lookahead set doesn't click", "[kicker][round2]")
{
    // KickerSubTests' mode switch, at revision 2 with Lookahead 10 ms: the delay changes in a 5 ms
    // dip on each side of the switch.
    Signal x (at (1.5), 0.0);

    for (int k = 0; k < 6; ++k)
    {
        auto phase = 0.0;

        for (auto i = at (0.05 + 0.25 * k); i < std::min (x.size(), at (0.05 + 0.25 * k) + at (0.25)); ++i)
        {
            const auto t = (double) (i - at (0.05 + 0.25 * k)) / rate;
            x[i] += (double) (float) (0.6 * std::exp (-t / 0.12) * std::sin (phase));
            phase += 2.0 * pi * (55.0 + 30.0 * std::exp (-t / 0.02)) / rate;
        }
    }

    KickerDsp dsp;
    dsp.prepare (rate);
    KickerDsp::Targets targets;
    targets.dspRevision = 2;
    targets.subLookaheadMs = 10.0;
    dsp.snapToTargets (targets);

    std::vector<float> left (x.begin(), x.end()), right = left;
    auto steadyBoost = 0.0, steadySub = 0.0, atSwitch = 0.0;

    for (int start = 0; start < (int) left.size(); start += 64)
    {
        const auto t = start / rate;
        targets.sub = t >= 0.5 && t < 1.0;
        dsp.setTargets (targets);

        float* channels[] { left.data() + start, right.data() + start };
        const auto count = std::min (64, (int) left.size() - start);
        dsp.process (channels, 2, count);

        for (int i = std::max (1, start); i < start + count; ++i)
        {
            const auto step = (double) std::abs (left[(size_t) i] - left[(size_t) i - 1]);
            const auto ti = i / rate;

            if (ti < 0.45)
                steadyBoost = std::max (steadyBoost, step);
            else if (ti > 0.55 && ti < 0.95)
                steadySub = std::max (steadySub, step);

            if (std::abs (ti - 0.5) < 0.03 || std::abs (ti - 1.0) < 0.03)
                atSwitch = std::max (atSwitch, step);
        }
    }

    INFO ("Boost " << steadyBoost << ", Sub " << steadySub << ", at the switches " << atSwitch);
    CHECK (atSwitch <= 1.5 * std::max (steadyBoost, steadySub));
}

// KICKER-S5 ---------------------------------------------------------------------------------------

TEST_CASE ("Kicker round 2 (KICKER-S5): Boost length 120 ms keeps the punch and ends the boom", "[kicker][round2]")
{
    // The reference kick every 0.5 s; the low end (below 150 Hz) against the input over the second
    // hit's first 100 ms and 150-450 ms after it. Model, Off against 120 ms: default +1.00 / +0.98
    // and a tail of +0.00; Deep Sub +0.90 / +0.88, +0.00; Safe Boom (no clip) +1.83 / +1.76,
    // -3.00 (its Dry). Above 1 kHz, the hit's first 10 ms: 0.17 to 0.70 dB less than Off.
    struct Case { const char* name; double hz, q, wetDb, dryDb; };
    const auto c = GENERATE (Case { "default", 50.0, 2.0, -12.0, 0.0 }, Case { "Deep Sub", 42.0, 3.0, -6.0, 0.0 },
                             Case { "Safe Boom", 50.0, 2.0, 0.0, -3.0 });
    INFO (c.name);

    const auto x = referenceKick (3, 0.5);
    KickerDsp::Targets t;
    t.frequencyHz = c.hz;
    t.q = c.q;
    t.wetGain = std::pow (10.0, c.wetDb / 20.0);
    t.dryGain = std::pow (10.0, c.dryDb / 20.0);
    t.dspRevision = 2;

    const auto off = runDsp (t, x);
    t.boostLengthMs = 120.0;
    const auto on = runDsp (t, x);

    const auto lowIn = lowPass4 (x, 150.0), lowOff = lowPass4 (off, 150.0), lowOn = lowPass4 (on, 150.0);
    const auto headOff = rmsDb (lowOff, at (1.0), at (1.1)) - rmsDb (lowIn, at (1.0), at (1.1));
    const auto headOn = rmsDb (lowOn, at (1.0), at (1.1)) - rmsDb (lowIn, at (1.0), at (1.1));
    const auto tail = rmsDb (lowOn, at (1.15), at (1.45)) - rmsDb (lowIn, at (1.15), at (1.45));
    INFO ("first 100 ms Off " << headOff << ", 120 ms " << headOn << "; tail " << tail << " dB");
    CHECK (std::abs (headOn - headOff) < 0.2);
    CHECK (std::abs (tail - c.dryDb) < 0.5);

    const auto above = [&] (const Signal& y)
    {
        const auto low = lowPass4 (y, 1000.0);
        Signal high (y.size());

        for (size_t i = 0; i < y.size(); ++i)
            high[i] = y[i] - low[i];

        return rmsDb (high, at (1.0), at (1.01));
    };

    CHECK (above (on) <= above (off) + 0.05);
}
