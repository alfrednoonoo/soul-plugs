// Phase 6 for Soul DS and DS-Mini's engine (docs/research/phase6/ds.md, section 6): P6-DS-1 to 6,
// the same sound for every project, and revision 1's P6-DS-11 (Threshold and Range smoothed).
// LegacyDeEsserV174 is fancy::dsp::DeEsser as released in v1.7.4.
#include <fancy/dsp/DeEsser.h>
#include "LegacyDeEsserV174.h"
#include "DeEsserSignals.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <algorithm>
#include <chrono>
#include <memory>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <limits>
#include <numbers>
#include <utility>
#include <vector>

using namespace deesser_test;
using fancy::dsp::DeEsser;
using fancy::dsp::LegacyDeEsserV174;

namespace
{
constexpr double pi = std::numbers::pi;

// The test voice on the left; on the right a quieter copy 37 samples late, with a 2.7 kHz tone,
// so the two channels differ.
Stereo programme()
{
    const Voice voice (-18.0, -6.0, 2.0);
    auto s = voice.audio;

    for (int i = 0; i < s.size(); ++i)
        s.right[(size_t) i] = (float) (0.8 * (i >= 37 ? voice.audio.left[(size_t) (i - 37)] : 0.0f)
                                       + 0.01 * std::sin (2.0 * pi * 2700.0 * i / rate));

    return s;
}

// A key with louder bursts, its right channel a little quieter.
Stereo keyProgramme()
{
    const Voice voice (-24.0, 0.0, 2.0);
    auto s = voice.audio;

    for (auto& x : s.right)
        x *= 0.7f;

    return s;
}

// The enum values are the same in both engines.
template <typename Targets>
void configure (Targets& t, int variant)
{
    switch (variant)
    {
        case 1: t.shelf = true; break;
        case 2: t.shelf = true; t.hiss = true; t.relative = false; t.thresholdDb = -50.0; t.rangeDb = -9.0; break;
        case 3: t.wide = true; t.link = false; t.lookahead = DeEsser::lookahead1; break;
        case 4: t.linearPhase = true; t.lookahead = DeEsser::lookahead2; break;
        case 5: t.dual = true; t.slopeStages = 2; break;
        case 6: t.dual = true; t.linearPhase = true; t.shelf = true; break;
        case 7: t.detector = DeEsser::mainMid; t.slopeStages = 4; t.relative = false; t.thresholdDb = -30.0; break;
        case 8: t.detector = DeEsser::sideLR; t.link = false; break;
        case 9: t.detector = DeEsser::sideL; t.reduce = DeEsser::reduceMid; break;
        case 10: t.reduce = DeEsser::reduceSide; t.listen = true; t.lookahead = DeEsser::lookahead5; break;
        case 11: t.detector = DeEsser::mainL; t.wide = true; t.dual = true; t.link = false; break;
        case 12: t.linearPhase = true; t.link = false; t.dual = true; break;
        default: break;
    }
}

constexpr int numVariants = 13;

// Half-way: Threshold, Range, the band, Link and the Low band move.
template <typename Targets>
void change (Targets& t)
{
    t.thresholdDb += 6.0;
    t.rangeDb -= 4.0;
    t.freqHz = 7500.0;
    t.widthOctaves = 1.5;
    t.link = ! t.link;
    t.dual = ! t.dual;
    t.lowThresholdDb = -26.0;
}

struct Render
{
    Stereo audio;
    std::vector<float> columns, meters;
    int latency = 0;
};

// Through the engine in uneven blocks. numMainSecondHalf, when given, changes the main bus's
// channel count half-way, which a host can't do without preparing again, but which shows the
// right channel and detector catching up exactly (P6-DS-6).
template <typename Dsp, typename Targets>
Render render (Targets targets, int numMain, const Stereo& input, const Stereo* key, int numKey, bool changeHalfWay, int numMainSecondHalf = 0,
               bool scaledTransitions = true)
{
    Dsp dsp;

    if constexpr (requires { dsp.setScaledTransitions (true); })
        dsp.setScaledTransitions (scaledTransitions);

    dsp.setTargets (targets);
    dsp.setSynchronousDesign (true);
    dsp.prepare (rate);
    dsp.setHistoryColumns (3000);

    Render result { input, {}, {}, 0 };
    auto& signal = result.audio;
    constexpr int sizes[] { 333, 1, 64, 517, 7, 256, 1024 };
    auto turn = 0;
    auto changed = false;
    typename Dsp::HistoryColumn columns[64];

    for (int start = 0; start < signal.size(); ++turn)
    {
        const auto secondHalf = start >= signal.size() / 2;

        if (changeHalfWay && ! changed && secondHalf)
        {
            change (targets);
            changed = true;
        }

        const auto count = std::min (sizes[turn % 7], signal.size() - start);
        float* main[] { signal.left.data() + start, signal.right.data() + start };
        const float* keys[] { nullptr, nullptr };

        if (key != nullptr && numKey > 0)
        {
            keys[0] = key->left.data() + start;
            keys[1] = numKey > 1 ? key->right.data() + start : nullptr;
        }

        dsp.setTargets (targets);
        dsp.process (main, secondHalf && numMainSecondHalf > 0 ? numMainSecondHalf : numMain, keys, key != nullptr ? numKey : 0, count);

        for (int n; (n = dsp.popHistory (columns, 64)) > 0;)
            for (int c = 0; c < n; ++c)
                result.columns.insert (result.columns.end(), { columns[c].levelDb, columns[c].reductionDb, columns[c].lowLevelDb, columns[c].lowReductionDb });

        result.meters.insert (result.meters.end(), { dsp.levelMeter.take (0), dsp.levelMeter.take (1), dsp.lowLevelMeter.take (0),
                                                     dsp.lowLevelMeter.take (1), dsp.takeReduction(), dsp.takeLowReduction() });
        start += count;
    }

    result.latency = dsp.getLatencySamples();
    return result;
}

bool sameBits (const std::vector<float>& a, const std::vector<float>& b)
{
    return a.size() == b.size() && (a.empty() || std::memcmp (a.data(), b.data(), a.size() * sizeof (float)) == 0);
}

template <typename Dsp, typename Targets>
Render renderVariant (int variant, int revision, int numMain, int numKey, bool changeHalfWay, int numMainSecondHalf = 0,
                      bool scaledTransitions = true)
{
    Targets t;
    configure (t, variant);

    if constexpr (requires { t.dspRevision; })
        t.dspRevision = revision;

    static const auto input = programme();
    static const auto key = keyProgramme();
    return render<Dsp> (t, numMain, input, &key, numKey, changeHalfWay, numMainSecondHalf, scaledTransitions);
}

void requireIdentical (const Render& now, const Render& old)
{
    REQUIRE (now.columns.size() > 100);
    CHECK (now.latency == old.latency);
    CHECK (sameBits (now.audio.left, old.audio.left));
    CHECK (sameBits (now.audio.right, old.audio.right));
    CHECK (sameBits (now.columns, old.columns));
    CHECK (sameBits (now.meters, old.meters));
}
} // namespace

TEST_CASE ("DS P6: revision 0 renders, meters and draws its history as v1.7.4, to the bit", "[ds][p6]")
{
    const auto variant = GENERATE (range (0, numVariants));
    const auto changeHalfWay = GENERATE (false, true);
    const auto numMain = GENERATE (2, 1);
    const auto numKey = GENERATE (2, 1, 0);

    INFO ("variant " << variant << (changeHalfWay ? ", settings moved half-way" : "") << ", " << numMain << " main and " << numKey << " sidechain channel(s)");
    requireIdentical (renderVariant<DeEsser, DeEsser::Targets> (variant, 0, numMain, numKey, changeHalfWay),
                      renderVariant<LegacyDeEsserV174, LegacyDeEsserV174::Targets> (variant, 0, numMain, numKey, changeHalfWay));
}

TEST_CASE ("DS P6: revision 1 with settled Threshold and Range is v1.7.4's, to the bit", "[ds][p6]")
{
    // Smoothing (P6-DS-11) changes nothing while Threshold and Range hold still.
    const auto variant = GENERATE (range (0, numVariants));
    const auto numMain = GENERATE (2, 1);
    const auto numKey = GENERATE (2, 1);

    INFO ("variant " << variant << ", " << numMain << " main and " << numKey << " sidechain channel(s)");
    requireIdentical (renderVariant<DeEsser, DeEsser::Targets> (variant, 1, numMain, numKey, false),
                      renderVariant<LegacyDeEsserV174, LegacyDeEsserV174::Targets> (variant, 0, numMain, numKey, false));
}

TEST_CASE ("DS P6-DS-6: a mono bus that turns stereo half-way renders as v1.7.4, to the bit", "[ds][p6]")
{
    // The right detector and channel were left to catch up while mono; they must arrive exactly
    // where v1.7.4's, which ran all along, would be.
    const auto variant = GENERATE (range (0, numVariants));
    const auto numKey = GENERATE (2, 1, 0);
    const auto revision = GENERATE (0, 1);   // revision 2's Linear phase: the step 4 tests below

    INFO ("variant " << variant << ", " << numKey << " sidechain channel(s), revision " << revision);
    requireIdentical (renderVariant<DeEsser, DeEsser::Targets> (variant, revision, 1, numKey, false, 2),
                      renderVariant<LegacyDeEsserV174, LegacyDeEsserV174::Targets> (variant, 0, 1, numKey, false, 2));
}

TEST_CASE ("DS P6-DS-4: a NaN or an infinity in the input counts as silence", "[ds][p6]")
{
    const auto variant = GENERATE (0, 4, 8, 12);
    const auto revision = GENERATE (0, DeEsser::latestDspRevision);

    auto clean = programme();
    auto key = keyProgramme();
    auto poisoned = clean;
    auto poisonedKey = key;

    for (const auto i : { 1000, 30000, 30001 })
    {
        clean.left[(size_t) i] = 0.0f;
        poisoned.left[(size_t) i] = std::numeric_limits<float>::quiet_NaN();
    }

    clean.right[5000] = 0.0f;
    poisoned.right[5000] = std::numeric_limits<float>::infinity();
    key.left[7000] = key.right[7001] = 0.0f;
    poisonedKey.left[7000] = -std::numeric_limits<float>::infinity();
    poisonedKey.right[7001] = std::numeric_limits<float>::quiet_NaN();

    DeEsser::Targets t;
    configure (t, variant);
    t.dspRevision = revision;

    const auto expected = render<DeEsser> (t, 2, clean, &key, 2, false);
    const auto got = render<DeEsser> (t, 2, poisoned, &poisonedKey, 2, false);

    INFO ("variant " << variant << ", revision " << revision);
    CHECK (sameBits (got.audio.left, expected.audio.left));
    CHECK (sameBits (got.audio.right, expected.audio.right));

    for (const auto x : got.audio.left)
        REQUIRE (std::isfinite (x));
}

// P6-DS-11, from docs/research/phase6/ds-model.py: Wide, a steady 6 kHz sine at -12 dBFS on the
// sidechain (absolute), a constant 0.5 on the main input, so the output is 0.5 x the gain.
// Threshold automated from -10 to -40 dB in 1024-sample blocks over 1 s. Model: the gain's largest
// change from one sample to the next is 0.0229 dB at revision 0 and 0.0008 dB at revision 1, and
// both settle on the same gain (-24.42 dB).
TEST_CASE ("DS P6-DS-11: an automated Threshold moves the gain without steps", "[ds][p6]")
{
    const auto measure = [] (int revision)
    {
        constexpr int block = 1024;
        const auto total = (int) (1.5 * rate), sweepEnd = (int) (1.0 * rate);

        DeEsser::Targets t;
        t.wide = true;
        t.relative = false;
        t.detector = DeEsser::sideLR;
        t.thresholdDb = -10.0;
        t.rangeDb = -30.0;
        t.dspRevision = revision;

        DeEsser dsp;
        dsp.setTargets (t);
        dsp.prepare (rate);

        Stereo main (total), key (total);

        for (int i = 0; i < total; ++i)
        {
            main.left[(size_t) i] = main.right[(size_t) i] = 0.5f;
            key.left[(size_t) i] = key.right[(size_t) i] = (float) (0.251188643 * std::sin (2.0 * pi * 6000.0 * i / rate));
        }

        for (int start = 0; start < total; start += block)
        {
            t.thresholdDb = std::max (-40.0, -10.0 - 30.0 * (double) start / (double) sweepEnd);
            float* channels[] { main.left.data() + start, main.right.data() + start };
            const float* keys[] { key.left.data() + start, key.right.data() + start };
            dsp.setTargets (t);
            dsp.process (channels, 2, keys, 2, std::min (block, total - start));
        }

        std::vector<double> gainDb ((size_t) total);

        for (int i = 0; i < total; ++i)
            gainDb[(size_t) i] = 20.0 * std::log10 ((double) main.left[(size_t) i] / 0.5);

        auto largest = 0.0;

        for (int i = (int) (0.05 * rate) + 1; i < sweepEnd + (int) (0.1 * rate); ++i)
            largest = std::max (largest, std::abs (gainDb[(size_t) i] - gainDb[(size_t) i - 1]));

        return std::pair { largest, gainDb.back() };
    };

    const auto [oldStep, oldFinal] = measure (0);
    const auto [newStep, newFinal] = measure (DeEsser::latestDspRevision);

    INFO ("largest step: revision 0 " << oldStep << " dB, revision 1 " << newStep << " dB; settled " << oldFinal << " and " << newFinal << " dB");
    CHECK (oldStep > 0.015);
    CHECK (newStep < 0.003);
    CHECK (std::abs (oldFinal - (-24.42)) < 0.05);
    CHECK (std::abs (newFinal - oldFinal) < 1.0e-4);
}

// CPU before and after, in the same run: v1.7.4's engine against a new instance on the test voice,
// at the defaults (stereo and a mono bus), with Linear phase, and with two bands in Linear phase.
TEST_CASE ("ds p6 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, runs = 5;
    static const Voice voice (-18.0, -6.0, 4.0);

    const auto measure = [] (auto& dsp, auto targets, int numMain)
    {
        dsp.setTargets (targets);
        dsp.setSynchronousDesign (true);
        dsp.prepare (rate);

        auto signal = voice.audio;
        const float* keys[] { nullptr, nullptr };
        std::chrono::duration<double> spent {};

        for (int start = 0; start + blockSize <= signal.size(); start += blockSize)
        {
            float* channels[] { signal.left.data() + start, signal.right.data() + start };
            const auto begin = std::chrono::steady_clock::now();
            dsp.setTargets (targets);
            dsp.process (channels, numMain, keys, 0, blockSize);
            spent += std::chrono::steady_clock::now() - begin;
        }

        return 100.0 * spent.count() / ((double) signal.size() / rate);
    };

    struct Row { const char* name; int numMain; bool linear, dual; };

    for (const auto& row : { Row { "defaults", 2, false, false }, Row { "defaults, mono bus", 1, false, false },
                             Row { "linear phase", 2, true, false }, Row { "linear phase, two bands", 2, true, true } })
    {
        std::vector<double> old, now;

        for (int run = 0; run < runs; ++run)
        {
            LegacyDeEsserV174::Targets o;
            DeEsser::Targets n;
            o.linearPhase = n.linearPhase = row.linear;
            o.dual = n.dual = row.dual;
            n.dspRevision = DeEsser::latestDspRevision;

            LegacyDeEsserV174 a;
            DeEsser b;
            old.push_back (measure (a, o, row.numMain));
            now.push_back (measure (b, n, row.numMain));
        }

        std::sort (old.begin(), old.end());
        std::sort (now.begin(), now.end());

        const auto o = old[runs / 2], n = now[runs / 2];
        std::printf ("ds p6 cpu (median of %d, 48 kHz, 128 samples, the test voice), %s: v1.7.4 %.3f %%; today %.3f %% (%+.0f %%)\n",
                     runs, row.name, o, n, 100.0 * (n / o - 1.0));
    }

    SUCCEED();
}

// Phase 6 step 4: revision 2 runs the linear split on LinearCrossover2; nothing else changes yet.
namespace
{
bool isLinearVariant (int variant)
{
    return variant == 4 || variant == 6 || variant == 12;
}

// The worst channel's difference, relative to revision 1's output.
double differenceDb (const Render& now, const Render& before)
{
    auto worst = -400.0;

    for (int channel = 0; channel < 2; ++channel)
    {
        const auto& a = channel == 0 ? now.audio.left : now.audio.right;
        const auto& b = channel == 0 ? before.audio.left : before.audio.right;
        auto error = 0.0, power = 0.0;

        for (size_t i = 0; i < a.size(); ++i)
        {
            error += ((double) a[i] - (double) b[i]) * ((double) a[i] - (double) b[i]);
            power += (double) b[i] * (double) b[i];
        }

        worst = std::max (worst, 10.0 * std::log10 (std::max (error, 1.0e-300) / power));
    }

    return worst;
}
} // namespace

TEST_CASE ("DS P6 step 4: revision 2 is revision 1 to the bit outside Linear phase", "[ds][p6]")
{
    const auto variant = GENERATE (range (0, numVariants));
    const auto changeHalfWay = GENERATE (false, true);
    const auto numMain = GENERATE (2, 1);
    const auto numKey = GENERATE (2, 0);

    if (isLinearVariant (variant))
        return;

    INFO ("variant " << variant << (changeHalfWay ? ", settings moved half-way" : "") << ", " << numMain << " main and " << numKey << " sidechain channel(s)");
    requireIdentical (renderVariant<DeEsser, DeEsser::Targets> (variant, 2, numMain, numKey, changeHalfWay),
                      renderVariant<DeEsser, DeEsser::Targets> (variant, 1, numMain, numKey, changeHalfWay));
}

// With MULTICOMP-S2 off, the engine move alone: LinearCrossover2 against LinearCrossover. S2 itself
// (shorter transitions at high crossovers) is a sound change, judged by the A/B (core.md D5).
TEST_CASE ("DS P6 step 4: revision 2's Linear phase, S2 off, is revision 1's within -100 dB, a mono bus turning stereo too", "[ds][p6]")
{
    const auto variant = GENERATE (4, 6, 12);
    const auto changeHalfWay = GENERATE (false, true);
    const auto numMain = GENERATE (2, 1);
    const auto numKey = GENERATE (2, 0);
    const auto secondHalf = GENERATE (0, 2);   // a mono bus turning stereo half-way

    if (numMain == 2 && secondHalf != 0)
        return;

    const auto now = renderVariant<DeEsser, DeEsser::Targets> (variant, 2, numMain, numKey, changeHalfWay, secondHalf, false);
    const auto before = renderVariant<DeEsser, DeEsser::Targets> (variant, 1, numMain, numKey, changeHalfWay, secondHalf);
    const auto db = differenceDb (now, before);

    INFO ("variant " << variant << (changeHalfWay ? ", settings moved half-way" : "") << ", " << numMain << " main, "
                     << numKey << " sidechain, then " << secondHalf << ": " << db << " dB");
    CHECK (now.latency == before.latency);
    CHECK (db < -100.0);
}

// S2 on (revision 2 as it ships until D5's A/B): the same latency, finite output, and its
// difference from revision 1 printed for the A/B note.
TEST_CASE ("DS P6 step 4: revision 2's Linear phase with S2 keeps the latency", "[ds][p6]")
{
    const auto variant = GENERATE (4, 6, 12);

    const auto now = renderVariant<DeEsser, DeEsser::Targets> (variant, 2, 2, 0, false);
    const auto before = renderVariant<DeEsser, DeEsser::Targets> (variant, 1, 2, 0, false);
    const auto db = differenceDb (now, before);

    std::cout << "DS variant " << variant << ": revision 2 with S2 differs from revision 1 by " << db << " dB" << std::endl;
    CHECK (now.latency == before.latency);
    CHECK (std::isfinite (db));

    for (size_t i = 0; i < now.audio.left.size(); ++i)
        REQUIRE ((std::isfinite (now.audio.left[i]) && std::isfinite (now.audio.right[i])));
}

// Phase 6 step 4, CPU (docs/phase6-design/core.md, section 6): Linear phase on revision 1
// (LinearCrossover) against revision 2 (LinearCrossover2, with MULTICOMP-S2's shorter filters),
// one band and two, in turns within each run, with the worst block.
TEST_CASE ("ds step4 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, runs = 5;
    static const Voice voice (-18.0, -6.0, 4.0);

    struct Timing
    {
        double percent = 0.0, worstMicroseconds = 0.0;
    };

    const auto measure = [] (int revision, bool dual)
    {
        DeEsser::Targets targets;
        targets.linearPhase = true;
        targets.dual = dual;
        targets.dspRevision = revision;

        const auto owned = std::make_unique<DeEsser>();
        auto& dsp = *owned;
        dsp.setTargets (targets);
        dsp.setSynchronousDesign (true);
        dsp.prepare (rate);

        auto signal = voice.audio;
        const float* keys[] { nullptr, nullptr };
        std::chrono::duration<double> spent {}, worst {};

        for (int start = 0; start + blockSize <= signal.size(); start += blockSize)
        {
            float* channels[] { signal.left.data() + start, signal.right.data() + start };
            const auto begin = std::chrono::steady_clock::now();
            dsp.setTargets (targets);
            dsp.process (channels, 2, keys, 0, blockSize);
            const auto took = std::chrono::steady_clock::now() - begin;
            spent += took;
            worst = std::max (worst, std::chrono::duration<double> (took));
        }

        return Timing { 100.0 * spent.count() / ((double) signal.size() / rate), 1.0e6 * worst.count() };
    };

    for (const auto dual : { false, true })
    {
        std::vector<double> old, now, oldWorst, nowWorst;

        for (int run = 0; run < runs; ++run)
        {
            const auto a = measure (1, dual);
            const auto b = measure (2, dual);
            old.push_back (a.percent);
            now.push_back (b.percent);
            oldWorst.push_back (a.worstMicroseconds);
            nowWorst.push_back (b.worstMicroseconds);
        }

        for (auto* v : { &old, &now, &oldWorst, &nowWorst })
            std::sort (v->begin(), v->end());

        const auto o = old[runs / 2], n = now[runs / 2];
        std::printf ("ds step4 cpu (median of %d, 48 kHz, 128 samples, the test voice), linear phase%s: revision 1 %.3f %%; revision 2 %.3f %% (%+.0f %%); "
                     "worst block %.0f us against %.0f us\n",
                     runs, dual ? ", two bands" : "", o, n, 100.0 * (n / o - 1.0), oldWorst[runs / 2], nowWorst[runs / 2]);
    }

    SUCCEED();
}
