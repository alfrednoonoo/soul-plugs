// Phase 6 for Soul Limit (docs/research/phase6/limit.md, section 6): P6-LIMIT-3 and the rest of
// P6-LIMIT-5, bit-exact for every project, and revision 1's P6-LIMIT-1 (pending reduction kept
// across Lookahead and Style changes), P6-LIMIT-4 (dither last) and P6-LIMIT-7 (the ceiling's gain
// delayed by the latency). LegacyLimitV174Dsp is LimitDsp as released in v1.7.4, on the frozen
// v1.7.4 limiter and crossover. LIMIT-1's bounds come from docs/research/phase6/limit-model.py
// (v1.7.4: +0.5 to +3.2 dB before the clamp with Lookahead moving; the fix: +0.000 dB).
#include "LimitDsp.h"
#include "LegacyLimitV174Dsp.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double pi = std::numbers::pi;
constexpr double rate = 48000.0;

struct Stereo
{
    std::vector<float> left, right;
    explicit Stereo (int numSamples) : left ((size_t) numSamples, 0.0f), right ((size_t) numSamples, 0.0f) {}
    int size() const { return (int) left.size(); }
};

// The dense test mix of LimitTests.cpp, at the given rate.
std::vector<double> denseMix (int numSamples, double sampleRate)
{
    std::mt19937 random (7);
    std::normal_distribution<double> noise (0.0, 0.1);
    const auto coefficient = 1.0 - std::exp (-2.0 * pi * 10000.0 / sampleRate);
    double state[2] {};
    std::vector<double> x ((size_t) numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto t = (double) i / sampleRate;
        const auto white = noise (random) * ((i / 2205) % 3 == 0 ? 1.0 : 0.3);
        state[0] += (white - state[0]) * coefficient;
        state[1] += (state[0] - state[1]) * coefficient;
        x[(size_t) i] = 0.2 * std::sin (2.0 * pi * 55.0 * t) + 0.15 * std::sin (2.0 * pi * 1250.0 * t)
                      + 0.1 * std::sin (2.0 * pi * 7300.0 * t) + 2.0 * state[1];
    }

    return x;
}

// Levels from silence to well over the ceiling, so every column, the clipper and the bands move.
Stereo programme (int numSamples)
{
    const auto mix = denseMix (numSamples, rate);
    Stereo s (numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto t = (double) i / rate;
        const auto level = t < 0.1 ? 0.0 : 0.05 + 1.6 * std::pow (0.5 + 0.5 * std::sin (2.0 * pi * 1.3 * t), 2.0);
        s.left[(size_t) i] = (float) (level * mix[(size_t) i]);
        s.right[(size_t) i] = (float) (level * (0.6 * mix[(size_t) i] + 0.2 * std::sin (2.0 * pi * 90.0 * t)));
    }

    return s;
}

template <typename Targets>
void configure (Targets& t, int variant)
{
    t.thresholdDb = -6.0;
    t.ceilingDb = -1.0;

    switch (variant)
    {
        case 1: t.style = 1; t.lookaheadMs = 0.5; t.link = 0.5; t.autoRelease = false; t.linearRelease = true;
                t.dither = 2; t.outputGain = 0.7; t.gainLock = true; t.gainLockRefDb = -3.0; break;
        case 2: t.clip = true; t.clipAmountDb = 6.0; t.dcFilter = true; t.truePeak = false; t.style = 2; t.dither = 3; t.oversampling = 0; break;
        case 3: t.bands = 4; t.crossoverLr48 = true; t.oversampling = 1; t.linearPhase = true; t.clip = true; break;
        case 4: t.bands = 3; t.listen = true; t.oversampling = 0; break;
        case 5: t.oversampling = 3; t.dither = 1; t.outputGain = 1.25; break;
        case 6: t.lookaheadMs = 5.0; t.bands = 2; t.style = 1; break;   // a wait of 0 in the core and the bands
        default: break;
    }
}

// Half-way: Lookahead, Style, Ceiling, Threshold, Output and Link move.
template <typename Targets>
void change (Targets& t)
{
    t.lookaheadMs = t.lookaheadMs > 1.0 ? 0.3 : 4.0;
    t.style = (t.style + 1) % 3;
    t.ceilingDb = -4.0;
    t.thresholdDb -= 6.0;
    t.outputGain *= 0.8;
    t.link = t.link >= 1.0 ? 0.3 : 1.0;
}

struct Render
{
    Stereo audio;
    std::vector<float> columns;   // every history column's four values, in order
    int overs = 0;
};

template <typename Dsp, typename Targets>
Render render (Targets targets, bool changeHalfWay, bool moveLookahead = false)
{
    Dsp dsp;
    dsp.setHistoryColumns (2000);
    dsp.setTargets (targets);
    dsp.prepare (rate);

    Render result { programme ((int) (1.5 * rate)), {}, 0 };
    auto& signal = result.audio;
    constexpr int sizes[] { 333, 1, 64, 517, 7, 256, 1024 };
    auto turn = 0;
    auto changed = false;
    typename Dsp::HistoryColumn columns[64];

    for (int start = 0; start < signal.size();)
    {
        if (changeHalfWay && ! changed && start >= signal.size() / 2)
        {
            change (targets);
            changed = true;
        }

        if (moveLookahead)
            targets.lookaheadMs = 0.1 + 4.9 * (0.5 - 0.5 * std::cos (0.21 * turn));

        const auto count = std::min (sizes[turn++ % 7], signal.size() - start);
        float* channels[] { signal.left.data() + start, signal.right.data() + start };
        dsp.setTargets (targets);
        dsp.process (channels, 2, count);
        start += count;

        for (int n; (n = dsp.popHistory (columns, 64)) > 0;)
            for (int c = 0; c < n; ++c)
                result.columns.insert (result.columns.end(), { columns[c].inputDb, columns[c].outputDb, columns[c].reductionDb, columns[c].clipDb });
    }

    result.overs = dsp.getOvers();
    return result;
}

bool sameBits (const std::vector<float>& a, const std::vector<float>& b)
{
    return a.size() == b.size() && std::memcmp (a.data(), b.data(), a.size() * sizeof (float)) == 0;
}

void requireIdentical (const Render& now, const Render& old)
{
    REQUIRE (now.columns.size() > 100);
    CHECK (sameBits (now.audio.left, old.audio.left));
    CHECK (sameBits (now.audio.right, old.audio.right));
    CHECK (sameBits (now.columns, old.columns));
    CHECK (now.overs == old.overs);
}
} // namespace

TEST_CASE ("Limit P6: revision 0 renders, meters and draws its history as v1.7.4, to the bit", "[limit][p6]")
{
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5, 6);
    const auto changeHalfWay = GENERATE (false, true);

    LimitDsp::Targets n;
    LegacyLimitV174Dsp::Targets o;
    configure (n, variant);
    configure (o, variant);
    n.dspRevision = 0;

    INFO ("variant " << variant << (changeHalfWay ? ", settings moved half-way" : ""));
    requireIdentical (render<LimitDsp> (n, changeHalfWay), render<LegacyLimitV174Dsp> (o, changeHalfWay));
}

TEST_CASE ("Limit P6: revision 0 with Lookahead moving every block is v1.7.4's, to the bit", "[limit][p6]")
{
    const auto variant = GENERATE (0, 3, 6);

    LimitDsp::Targets n;
    LegacyLimitV174Dsp::Targets o;
    configure (n, variant);
    configure (o, variant);

    INFO ("variant " << variant);
    requireIdentical (render<LimitDsp> (n, false, true), render<LegacyLimitV174Dsp> (o, false, true));
}

TEST_CASE ("Limit P6: revision 1 with settings that don't move, Output at 0 dB, is v1.7.4's, to the bit", "[limit][p6]")
{
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5, 6);

    LimitDsp::Targets n;
    LegacyLimitV174Dsp::Targets o;
    configure (n, variant);
    configure (o, variant);

    // P6-LIMIT-4 changes the output with Dither on and Output or Gain lock off 0 dB.
    n.outputGain = o.outputGain = 1.0;
    n.gainLock = o.gainLock = false;
    n.dspRevision = 1;   // revision 2 (Phase 6 round 2) holds and latches Auto release

    INFO ("variant " << variant);
    requireIdentical (render<LimitDsp> (n, false), render<LegacyLimitV174Dsp> (o, false));
}

TEST_CASE ("Limit P6: revision 1 without Dither moves like v1.7.4 except while Lookahead, Style or Ceiling move", "[limit][p6]")
{
    // Threshold, Output, Gain lock and Link move half-way; Lookahead, Style and Ceiling don't.
    const auto variant = GENERATE (0, 1, 3, 5);

    LimitDsp::Targets n;
    LegacyLimitV174Dsp::Targets o;
    configure (n, variant);
    configure (o, variant);
    n.dither = o.dither = 0;
    n.dspRevision = 1;   // revision 2 (Phase 6 round 2) holds and latches Auto release

    LimitDsp dspNow;
    LegacyLimitV174Dsp dspOld;
    dspNow.setTargets (n);
    dspOld.setTargets (o);
    dspNow.prepare (rate);
    dspOld.prepare (rate);

    auto a = programme ((int) rate), b = a;

    for (int start = 0; start < a.size(); start += 300)
    {
        if (start >= a.size() / 2)
        {
            for (auto* t : { &n.thresholdDb, &o.thresholdDb }) *t = -12.0;
            for (auto* t : { &n.outputGain, &o.outputGain }) *t = 0.5;
            for (auto* t : { &n.link, &o.link }) *t = 0.2;
            n.gainLock = o.gainLock = true;
        }

        const auto count = std::min (300, a.size() - start);
        float* ca[] { a.left.data() + start, a.right.data() + start };
        float* cb[] { b.left.data() + start, b.right.data() + start };
        dspNow.setTargets (n);
        dspOld.setTargets (o);
        dspNow.process (ca, 2, count);
        dspOld.process (cb, 2, count);
    }

    INFO ("variant " << variant);
    CHECK (sameBits (a.left, b.left));
    CHECK (sameBits (a.right, b.right));
}

TEST_CASE ("Limit P6-LIMIT-1: with Lookahead and Style moving, no pending peak reaches the core's clamp", "[limit][p6]")
{
    using Limiter = fancy::dsp::TruePeakLimiter;

    // As LimitDsp drives them: settings every 256 base-rate samples, pushed 12 dB.
    const auto measure = [] (int revision, int style, int factor, bool band, bool jumps, double link)
    {
        LimitDsp::Targets targets;
        targets.style = style;
        targets.link = link;
        targets.dspRevision = revision;

        const auto settingsFor = [&] (double lookaheadMs)
        {
            targets.lookaheadMs = lookaheadMs;
            return band ? LimitDsp::bandSettings (targets, 1, rate)
                        : LimitDsp::limiterSettings (targets, rate * factor, factor, rate);
        };

        std::mt19937 random (3);
        std::uniform_int_distribution<int> pick (0, 4);
        static constexpr double jumpMs[] { 0.1, 1.0, 2.0, 3.1, 5.0 };

        const auto lookaheadAt = [&] (int chunk)
        {
            return jumps ? jumpMs[pick (random)] : 0.1 + 4.9 * (0.5 - 0.5 * std::cos (0.21 * chunk));
        };

        Limiter limiter;
        limiter.prepare (rate * factor, settingsFor (lookaheadAt (0)));

        const auto mix = denseMix ((int) (1.5 * rate * factor), rate * factor);
        const auto push = std::pow (10.0, 12.0 / 20.0);
        const auto chunk = 256 * factor;
        auto worst = 0.0;

        for (int start = 0, k = 0; start < (int) mix.size(); start += chunk, ++k)
        {
            limiter.setSettings (settingsFor (lookaheadAt (k)));

            for (int i = start; i < std::min (start + chunk, (int) mix.size()); ++i)
            {
                double l = mix[(size_t) i] * push, r = -0.8 * mix[(size_t) i] * push;
                double delayed[2];
                limiter.process (l, r, 1.0, delayed);
                worst = std::max ({ worst, std::abs (delayed[0] * limiter.getLastGain (0)), std::abs (delayed[1] * limiter.getLastGain (1)) });
            }
        }

        return 20.0 * std::log10 (worst);
    };

    auto worstOld = -100.0;

    for (const auto jumps : { false, true })
        for (int style = 0; style < 3; ++style)
            for (const auto& [factor, band] : { std::pair { 1, false }, std::pair { 4, false }, std::pair { 1, true } })
                for (const auto link : { 1.0, 0.5 })
                {
                    const auto fixed = measure (1, style, factor, band, jumps, link);
                    const auto old = measure (0, style, factor, band, jumps, link);
                    worstOld = std::max (worstOld, old);

                    INFO ((jumps ? "jumps" : "sweep") << ", style " << style << ", factor " << factor << (band ? ", band limiter" : "")
                                                      << ", link " << link << ": revision 1 " << fixed << " dB, revision 0 " << old << " dB over");
                    CHECK (fixed <= 0.01);
                }

    // The test reaches the fault: v1.7.4's core lets pending peaks through.
    INFO ("revision 0's worst: " << worstOld << " dB over");
    CHECK (worstOld > 1.0);
}

TEST_CASE ("Limit P6-LIMIT-1: revision 1 still holds Ceiling and true peak with Lookahead moving", "[limit][p6]")
{
    const auto oversampling = GENERATE (0, 2);
    const auto bands = GENERATE (1, 4);

    LimitDsp::Targets targets;
    targets.thresholdDb = -18.0;
    targets.oversampling = oversampling;
    targets.bands = bands;
    targets.dspRevision = LimitDsp::latestDspRevision;

    const auto result = render<LimitDsp> (targets, true, true);
    const auto ceiling = std::pow (10.0, -1.0 / 20.0);
    auto peak = 0.0;

    for (size_t i = 0; i < result.audio.left.size(); ++i)
        peak = std::max ({ peak, (double) std::abs (result.audio.left[i]), (double) std::abs (result.audio.right[i]) });

    INFO ("oversampling index " << oversampling << ", " << bands << " bands: peak " << 20.0 * std::log10 (peak) << " dB, overs " << result.overs);
    CHECK (peak <= ceiling * (1.0 + 1.0e-6));
    CHECK (result.overs == 0);
}

TEST_CASE ("Limit P6-LIMIT-4: dither is last, so the output sits on the 16- or 24-bit grid", "[limit][p6]")
{
    const auto dither = GENERATE (1, 2, 3, 4);   // 16, 16 shaped, 24, 24 shaped
    const auto bits = dither <= 2 ? 16 : 24;
    const auto steps = std::ldexp (1.0, bits - 1);

    const auto offGrid = [steps] (const Render& r)
    {
        auto count = 0;

        for (const auto* channel : { &r.audio.left, &r.audio.right })
            for (const auto x : *channel)
                if (const auto scaled = (double) x * steps; scaled != std::round (scaled))
                    ++count;

        return count;
    };

    LimitDsp::Targets targets;
    targets.thresholdDb = -6.0;
    targets.dither = dither;
    targets.outputGain = std::pow (10.0, -3.0 / 20.0);
    targets.gainLock = true;
    targets.gainLockRefDb = -2.0;

    targets.dspRevision = LimitDsp::latestDspRevision;
    const auto now = render<LimitDsp> (targets, true);

    targets.dspRevision = 0;
    const auto old = render<LimitDsp> (targets, true);

    INFO (bits << "-bit" << (dither % 2 == 0 ? " shaped" : "") << ": off the grid, revision 1 " << offGrid (now) << ", revision 0 " << offGrid (old));
    CHECK (offGrid (now) == 0);
    CHECK (offGrid (old) > 1000);

    if (dither == 1)
    {
        // TPDF of +-1 LSB, then rounding: within 1.5 steps of the undithered output.
        targets.dspRevision = LimitDsp::latestDspRevision;
        targets.dither = 0;
        const auto plain = render<LimitDsp> (targets, true);
        auto worst = 0.0;

        for (size_t i = 0; i < plain.audio.left.size(); ++i)
            worst = std::max (worst, std::abs ((double) now.audio.left[i] - (double) plain.audio.left[i]) * steps);

        CHECK (worst <= 1.5 + 0.01);   // plus the float rounding of the undithered output
    }
}

TEST_CASE ("Limit P6-LIMIT-7: moving Ceiling leaves unlimited material at its level", "[limit][p6]")
{
    // A sine 20 dB under Ceiling, oversampling off (the core and the guard only delay it), Ceiling
    // moved -1 to -6 dB and back. Revision 1's output is the input delayed; v1.7.4's is scaled by
    // c[n] / c[n - latency] while the ceiling glides.
    const auto measure = [] (int revision)
    {
        LimitDsp::Targets targets;
        targets.oversampling = LimitDsp::osOff;
        targets.dspRevision = revision;

        LimitDsp dsp;
        dsp.setTargets (targets);
        dsp.prepare (rate);

        const auto latency = dsp.getLatencySamples();
        const auto amplitude = std::pow (10.0, -21.0 / 20.0);
        Stereo signal ((int) rate);

        for (int i = 0; i < signal.size(); ++i)
            signal.left[(size_t) i] = signal.right[(size_t) i] = (float) (amplitude * std::sin (2.0 * pi * 440.0 * i / rate));

        const auto input = signal;

        for (int start = 0; start < signal.size(); start += 128)
        {
            targets.ceilingDb = start >= (int) (0.3 * rate) && start < (int) (0.65 * rate) ? -6.0 : -1.0;
            float* channels[] { signal.left.data() + start, signal.right.data() + start };
            dsp.setTargets (targets);
            dsp.process (channels, 2, std::min (128, signal.size() - start));
        }

        auto worst = 0.0;

        for (int i = latency; i < signal.size(); ++i)
            if (const auto in = (double) input.left[(size_t) (i - latency)]; std::abs (in) > 0.5 * amplitude)
                worst = std::max (worst, std::abs (20.0 * std::log10 ((double) signal.left[(size_t) i] / in)));

        return worst;
    };

    const auto now = measure (LimitDsp::latestDspRevision);
    const auto old = measure (0);

    INFO ("largest level change: revision 1 " << now << " dB, revision 0 " << old << " dB");
    CHECK (now <= 0.01);
    CHECK (old > 0.3);
}

// CPU before and after, in the same run: v1.7.4's engine against today's at the limit cpu rows'
// settings (12 dB pushed), and with the clipper on (P6-LIMIT-3's display), on the suite's noise.
TEST_CASE ("limit p6 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, blocks = 6000, runs = 5;

    const auto measure = [] (auto& dsp, auto targets)
    {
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
            {
                left[i] = noise (random);
                right[i] = noise (random);
            }

            const auto start = std::chrono::steady_clock::now();
            dsp.setTargets (targets);
            dsp.process (channels, 2, blockSize);
            spent += std::chrono::steady_clock::now() - start;
        }

        return 100.0 * spent.count() / ((double) (blocks * blockSize) / rate);
    };

    struct Row { const char* name; int oversampling; bool clip; };

    for (const auto& row : { Row { "4x + true peak", 2, false }, Row { "oversampling off", 0, false }, Row { "4x, clipper on", 2, true } })
    {
        std::vector<double> old, now;

        for (int run = 0; run < runs; ++run)
        {
            LegacyLimitV174Dsp::Targets o;
            LimitDsp::Targets n;
            o.thresholdDb = n.thresholdDb = -12.0;
            o.oversampling = n.oversampling = row.oversampling;
            o.clip = n.clip = row.clip;
            n.dspRevision = LimitDsp::latestDspRevision;

            LegacyLimitV174Dsp a;
            LimitDsp b;
            old.push_back (measure (a, o));
            now.push_back (measure (b, n));
        }

        std::sort (old.begin(), old.end());
        std::sort (now.begin(), now.end());

        const auto o = old[runs / 2], n = now[runs / 2];
        std::printf ("limit p6 cpu (median of %d, 48 kHz, 128 samples, 12 dB pushed), %s: v1.7.4 %.3f %%; today %.3f %% (%+.0f %%)\n",
                     runs, row.name, o, n, 100.0 * (n / o - 1.0));
    }

    SUCCEED();
}
