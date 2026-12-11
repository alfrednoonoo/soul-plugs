// Phase 6 round 2 for Soul TS (docs/phase6-design/ts.md): revision 2 (P6-TS-1's 25 ms hold,
// P6-TS-6's Dry in phase with the oversampled Clip, P6-TS-S1's negative Sustain), Attack focus
// (TS-S2) and the Soft clip curve (TS-S3). LegacyTsV175Dsp is TsDsp as released in v1.7.5, for
// revisions 0 and 1. Figures from the note's model, as these tests measure them: ts-model.py.
#include "TsDsp.h"
#include "TsProcessor.h"
#include "LegacyTsV175Dsp.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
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
    explicit Stereo (const std::vector<double>& mono) : left (mono.size()), right (mono.size())
    {
        for (size_t i = 0; i < mono.size(); ++i)
            left[i] = right[i] = (float) mono[i];
    }
    int size() const { return (int) left.size(); }
};

// Hits over a bass line and some noise, the right channel different, with a silent stretch.
Stereo programme (int numSamples, unsigned seed)
{
    std::mt19937 random (seed);
    std::uniform_real_distribution<double> noise (-1.0, 1.0);
    Stereo s (numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto t = (double) i / rate;
        const auto since = (double) (i % 9000) / rate;
        const auto level = std::pow (10.0, (-30.0 + 24.0 * (double) (((i / 9000) * 5) % 7) / 6.0) / 20.0);
        const auto hit = level * (std::exp (-since / 0.004) * noise (random) + std::exp (-since / 0.12) * std::sin (2.0 * pi * 60.0 * since));
        const auto bass = 0.05 * std::sin (2.0 * pi * 41.0 * t);
        const auto silent = t > 1.2 && t < 1.3;

        s.left[(size_t) i] = silent ? 0.0f : (float) (hit + bass + 0.001 * noise (random));
        s.right[(size_t) i] = silent ? 0.0f : (float) (0.8 * hit - 0.5 * bass + 0.02 * std::sin (2.0 * pi * 2700.0 * t));
    }

    return s;
}

template <typename Targets>
void configure (Targets& t, int variant)
{
    t.attackDb = 6.0;
    t.sustainDb = -6.0;

    switch (variant)
    {
        case 1: t.contour = 0; t.link = false; t.pump = 0.4; break;
        case 2: t.contour = 2; t.sustainDb = 8.0; t.lengthMs = 60.0; t.deadbandDb = 0.0; break;
        case 3: t.detector = 2; t.channels = 1; t.highpassOn = true; t.highpassHz = 120.0; break;
        case 4: t.detector = 3; t.channels = 2; t.link = false; break;
        case 5: t.detector = 1; t.lookahead = 2; break;
        case 6: t.clip = true; t.oversampling = 1; t.attackDb = 12.0; t.dryGain = 0.5; t.lookahead = 1; break;
        case 7: t.clip = true; t.oversampling = 2; t.listen = true; break;
        case 8: t.clip = true; t.oversampling = 0; t.lowpassOn = true; t.lowpassHz = 3000.0; t.sensitivity = 1.0; break;
        case 9: t.sustainDb = 0.0; t.pump = 1.0; t.speedMs = 30.0; t.outputGain = 0.7; break;
        default: break;
    }
}

// Renders in uneven blocks; the targets may move half-way.
template <typename Dsp, typename Targets>
Stereo render (Targets targets, Stereo signal, int numChannels = 2, const Stereo* key = nullptr, const Targets* later = nullptr)
{
    Dsp dsp;
    dsp.setTargets (targets);
    dsp.prepare (rate);

    constexpr int sizes[] { 333, 1, 64, 517, 7, 256, 1024 };
    typename Dsp::HistoryColumn columns[64];

    for (int start = 0, turn = 0; start < signal.size(); ++turn)
    {
        if (later != nullptr && start >= signal.size() / 2)
            targets = *later;

        const auto count = std::min (sizes[turn % 7], signal.size() - start);
        float* main[] { signal.left.data() + start, signal.right.data() + start };
        const float* keys[] { nullptr, nullptr };

        if (key != nullptr)
        {
            keys[0] = key->left.data() + start;
            keys[1] = key->right.data() + start;
        }

        dsp.setTargets (targets);
        dsp.process (main, numChannels, key != nullptr ? keys : nullptr, key != nullptr ? 2 : 0, count);

        while (dsp.popHistory (columns, 64) > 0) {}

        start += count;
    }

    return signal;
}

TsDsp::Targets revision2()
{
    TsDsp::Targets t;
    t.dspRevision = 2;
    return t;
}

double windowDb (const std::vector<float>& x, int from, int count)
{
    auto sum = 0.0;

    for (int i = from; i < from + count; ++i)
        sum += (double) x[(size_t) i] * (double) x[(size_t) i];

    return 10.0 * std::log10 (std::max (sum / count, 1.0e-30));
}

// The review's tom: 110 Hz, 60 dB down in 0.8 s, from 100 ms.
constexpr int hitAt = 4800;

std::vector<double> tom (int numSamples)
{
    std::vector<double> x ((size_t) numSamples, 0.0);

    for (int i = hitAt; i < numSamples; ++i)
    {
        const auto t = (double) (i - hitAt) / rate;
        x[(size_t) i] = (double) (float) (0.5 * std::sin (2.0 * pi * 110.0 * t) * std::pow (10.0, -60.0 * t / 0.8 / 20.0));
    }

    return x;
}
} // namespace

// ---- Revisions 0 and 1 keep v1.7.5's code.

TEST_CASE ("TS round 2: revisions 0 and 1 render as v1.7.5, to the bit, with the new parameters at their defaults", "[ts][round2]")
{
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5, 6, 7, 8, 9);
    const auto revision = GENERATE (0, 1);
    const auto numChannels = GENERATE (2, 1);
    const auto moved = GENERATE (false, true);

    TsDsp::Targets now;
    LegacyTsV175Dsp::Targets old;
    configure (now, variant);
    configure (old, variant);
    now.dspRevision = old.dspRevision = revision;

    // Half-way, Attack, Sustain and Link move.
    const auto moveOn = [] (auto t)
    {
        t.attackDb = -t.attackDb;
        t.sustainDb = t.sustainDb == 0.0 ? 4.0 : 0.0;
        t.link = ! t.link;
        return t;
    };

    const auto nowLater = moveOn (now);
    const auto oldLater = moveOn (old);

    const auto input = programme ((int) (1.5 * rate), 5);
    const auto key = programme ((int) (1.5 * rate), 9);
    const auto a = render<TsDsp> (now, input, numChannels, &key, moved ? &nowLater : nullptr);
    const auto b = render<LegacyTsV175Dsp> (old, input, numChannels, &key, moved ? &oldLater : nullptr);

    INFO ("variant " << variant << ", revision " << revision << ", " << numChannels << " channel(s)" << (moved ? ", moved half-way" : ""));
    REQUIRE (std::memcmp (a.left.data(), b.left.data(), a.left.size() * sizeof (float)) == 0);
    REQUIRE (std::memcmp (a.right.data(), b.right.data(), a.right.size() * sizeof (float)) == 0);
}

// ---- P6-TS-1: the 25 ms hold.

TEST_CASE ("TS round 2 TS-1: a 25 Hz sine at Attack +12 stays clean", "[ts][round2]")
{
    // Sensitivity 100 %, Dead band 0, the review's worst case: revision 1 follows the waveform.
    // Model: -171 dB with the hold (the peaks restart it); 25 cycles in the last second.
    std::vector<double> sine ((size_t) (2.0 * rate));

    for (size_t i = 0; i < sine.size(); ++i)
        sine[i] = 0.5 * std::sin (2.0 * pi * 25.0 * (double) i / rate);

    const auto thd = [&] (int revision)
    {
        auto t = revision2();
        t.dspRevision = revision;
        t.attackDb = 12.0;
        t.sensitivity = 1.0;
        t.deadbandDb = 0.0;
        const auto out = render<TsDsp> (t, Stereo (sine));

        const auto from = out.size() - (int) rate;
        const auto level = [&] (double hz)
        {
            std::complex<double> sum = 0.0;

            for (int i = 0; i < (int) rate; ++i)
                sum += (double) out.left[(size_t) (from + i)] * std::polar (1.0, -2.0 * pi * hz * i / rate);

            return 2.0 * std::abs (sum) / rate;
        };

        auto rest = 0.0;

        for (int k = 2; k <= 10; ++k)
            rest += std::pow (level (25.0 * k), 2.0);

        return 20.0 * std::log10 (std::max (std::sqrt (rest), 1.0e-12) / level (25.0));
    };

    const auto today = thd (1);
    const auto revised = thd (2);
    INFO ("revision 1 " << today << " dB, revision 2 " << revised << " dB");
    CHECK (today > -60.0);
    CHECK (revised < -80.0);
}

// ---- P6-TS-S1: a negative Sustain never lets the tail rise.

TEST_CASE ("TS round 2 S1: a negative Sustain lets the tom's tail fall, never rise", "[ts][round2]")
{
    // Sustain -12 dB. The output's level over two cycles, compared 20 ms apart from 30 ms after the
    // hit: the tom alone falls 1.40 dB. Model: B -1.40 at every Length, A -0.16, -0.05 and -0.65 at
    // 60, 180 and 300 ms; revision 1 at 60 ms rises +0.99 (the review). With B the tail sits
    // Sustain under the dry one from 150 ms (model -12.00).
    const auto x = tom ((int) (0.8 * rate));
    const auto window = (int) std::lround (2.0 * rate / 110.0);

    for (const auto lengthMs : { 60.0, 180.0, 300.0 })
    {
        auto t = revision2();
        t.sustainDb = -12.0;
        t.lengthMs = lengthMs;
        const auto out = render<TsDsp> (t, Stereo (x));
        const auto dry = Stereo (x);

        auto worst = -100.0, lowest = 100.0, highest = -100.0;

        for (int ms = 30; ms <= 700; ++ms)
        {
            const auto from = hitAt + ms * 48;

            if (from + 960 + window > out.size())
                break;

            worst = std::max (worst, windowDb (out.left, from + 960, window) - windowDb (out.left, from, window));

            if (ms >= 150 && ms <= 600)
            {
                const auto gain = windowDb (out.left, from, window) - windowDb (dry.left, from, window);
                lowest = std::min (lowest, gain);
                highest = std::max (highest, gain);
            }
        }

        INFO ("Length " << lengthMs << " ms: largest 20 ms change " << worst << " dB; gain from 150 ms " << lowest << " to " << highest << " dB");
        CHECK (worst < 0.1);

        if constexpr (TsDsp::negativeSustainHeld)
        {
            CHECK (lowest > -12.3);
            CHECK (highest < -11.7);
        }
    }
}

TEST_CASE ("TS round 2 S1: a sound coming in after a hit, without one, is let go of", "[ts][round2]")
{
    // A pad fading in over 200 ms from 500 ms, after the tom; Sustain -12, Length 180. It reaches its
    // level at 700 ms: within two Lengths it passes untouched (model: 0 dB from 900 ms).
    auto x = tom ((int) (1.2 * rate));

    for (size_t i = 0; i < x.size(); ++i)
    {
        const auto t = (double) i / rate;
        x[i] = (double) (float) (x[i] + 0.1 * std::sin (2.0 * pi * 220.0 * t) * std::clamp ((t - 0.5) / 0.2, 0.0, 1.0));
    }

    auto t = revision2();
    t.sustainDb = -12.0;
    const auto out = render<TsDsp> (t, Stereo (x));

    for (int i = (int) (1.06 * rate); i < out.size(); ++i)
        REQUIRE (out.left[(size_t) i] == (float) x[(size_t) i]);
}

// ---- P6-TS-6: Dry in phase with the oversampled Clip.

TEST_CASE ("TS round 2 TS-6: Wet and Dry at 0 dB with Clip oversampled add up to 6 dB at every frequency", "[ts][round2]")
{
    // Under the clip's knee, Wet + Dry against Wet alone: +6.02 dB when Dry has the wet's phase.
    // Revision 1 (a plain delay) falls short near the top: -10.5 dB at 18 kHz and 2x (round 1).
    const auto gainDb = [] (int revision, int oversampling, double hz, double dryGain)
    {
        TsDsp::Targets t;
        t.dspRevision = revision;
        t.clip = true;
        t.oversampling = oversampling;
        t.dryGain = dryGain;

        Stereo s ((int) (0.5 * rate));

        for (int i = 0; i < s.size(); ++i)
            s.left[(size_t) i] = s.right[(size_t) i] = (float) (0.1 * std::sin (2.0 * pi * hz * i / rate));

        const auto out = render<TsDsp> (t, s);
        return windowDb (out.left, out.size() / 2, out.size() / 2);
    };

    for (const auto oversampling : { (int) TsDsp::os2, (int) TsDsp::os4 })
    {
        for (const auto hz : { 1000.0, 5000.0, 10000.0, 15000.0, 18000.0, 20000.0 })
        {
            const auto sum = gainDb (2, oversampling, hz, 1.0) - gainDb (2, oversampling, hz, 0.0);
            INFO ("oversampling index " << oversampling << ", " << hz << " Hz: " << sum << " dB");
            CHECK (std::abs (sum - 6.0206) < 0.1);
        }
    }

    CHECK (gainDb (1, TsDsp::os2, 18000.0, 1.0) - gainDb (1, TsDsp::os2, 18000.0, 0.0) < 5.0);
}

// ---- TS-S2: Attack focus.

TEST_CASE ("TS round 2 S2: with Attack at 0, Attack focus changes nothing", "[ts][round2]")
{
    // The gain is rest x (x + (attack - 1) x HP1 (x)); with no attack part that's the gain alone.
    auto t = revision2();
    t.sustainDb = -6.0;
    t.pump = 0.4;
    auto focused = t;
    focused.attackFocusHz = 200.0;

    const auto input = programme ((int) rate, 7);
    const auto plain = render<TsDsp> (t, input);
    const auto withFocus = render<TsDsp> (focused, input);

    REQUIRE (std::memcmp (plain.left.data(), withFocus.left.data(), plain.left.size() * sizeof (float)) == 0);
    REQUIRE (std::memcmp (plain.right.data(), withFocus.right.data(), plain.right.size() * sizeof (float)) == 0);
}

TEST_CASE ("TS round 2 S2: Attack focus keeps the boost off the bass under a kick", "[ts][round2]")
{
    // Four kicks over a 70 Hz bass, Attack +12. The kicks drive the detector through the sidechain
    // and only the bass goes through, so the output is the bass with the gain on it: its energy over
    // 200 Hz against the note's. Model: Off -27.7 dB, 120 Hz -36.7, 200 Hz -42.2.
    const auto n = (int) (1.2 * rate);
    std::vector<double> bass ((size_t) n), key ((size_t) n);
    std::uint32_t lcg = 3;
    std::vector<double> noise ((size_t) n);

    for (auto& v : noise)
    {
        lcg = 1664525u * lcg + 1013904223u;
        v = (double) lcg / 4294967296.0 * 2.0 - 1.0;
    }

    for (int i = 0; i < n; ++i)
    {
        bass[(size_t) i] = (double) (float) (0.3 * std::sin (2.0 * pi * 70.0 * i / rate));
        auto kicks = 0.0;

        for (int j = 0; j < 4; ++j)
        {
            const auto start = hitAt + j * (int) (0.12 * rate);

            if (i < start)
                continue;

            const auto tt = (double) (i - start) / rate;
            const auto body = std::sin (2.0 * pi * (55.0 * tt + 60.0 * 0.03 * (1.0 - std::exp (-tt / 0.03)))) * std::exp (-tt / 0.12);
            kicks += 0.25 * (body + noise[(size_t) (i - start)] * std::exp (-tt / 0.0015));
        }

        key[(size_t) i] = (double) (float) (kicks + 0.3 * std::sin (2.0 * pi * 70.0 * i / rate));
    }

    const auto keyStereo = Stereo (key);

    const auto overNote = [&] (double focusHz)
    {
        auto t = revision2();
        t.attackDb = 12.0;
        t.detector = TsDsp::sidechainLR;
        t.attackFocusHz = focusHz;
        const auto out = render<TsDsp> (t, Stereo (bass), 2, &keyStereo);

        constexpr int order = 15, size = 1 << order;
        const auto m = (int) (0.48 * rate);
        std::vector<float> data ((size_t) (2 * size), 0.0f);

        for (int i = 0; i < m; ++i)
            data[(size_t) i] = out.left[(size_t) (hitAt + i)] * (float) (0.5 - 0.5 * std::cos (2.0 * pi * i / (m - 1)));

        juce::dsp::FFT (order).performFrequencyOnlyForwardTransform (data.data());
        auto over = 0.0, note = 0.0;

        for (int k = 0; k <= size / 2; ++k)
        {
            const auto hz = k * rate / size;
            const auto power = (double) data[(size_t) k] * (double) data[(size_t) k];

            if (hz > 200.0)
                over += power;
            else if (hz > 60.0 && hz < 80.0)
                note += power;
        }

        return 10.0 * std::log10 (over / note);
    };

    const auto off = overNote (0.0);
    const auto at120 = overNote (120.0);
    const auto at200 = overNote (200.0);

    INFO ("bass over 200 Hz against the note: Off " << off << ", 120 Hz " << at120 << ", 200 Hz " << at200 << " dB");
    CHECK (off > -32.0);
    CHECK (at120 < off - 6.0);
    CHECK (at200 < -38.0);
}

// ---- TS-S3: the Soft clip curve.

TEST_CASE ("TS round 2 S3: the Soft curve is smooth, flat from +6.0 dBFS and never over 0 dBFS", "[ts][round2]")
{
    // Flat from knee + 3 (1 - knee), 1.9976 (+6.01 dBFS).
    const auto knee = std::pow (10.0, -6.0 / 20.0), top = knee + 3.0 * (1.0 - knee);
    const auto curve = &TsDsp::softerClip;

    CHECK (curve (0.3) == 0.3);
    CHECK (curve (-0.3) == -0.3);
    CHECK (std::abs (curve (top * 1.0001) - 1.0) < 1.0e-12);
    CHECK (curve (4.0) == 1.0);
    CHECK (curve (-4.0) == -1.0);
    CHECK (curve (top * 0.98) < 1.0);

    // Slope 1 at the knee and 0 at the top, and continuous everywhere.
    constexpr double e = 1.0e-6;
    CHECK ((curve (knee + e) - curve (knee - e)) / (2.0 * e) == Catch::Approx (1.0).margin (1.0e-4));
    CHECK ((curve (top + e) - curve (top - e)) / (2.0 * e) == Catch::Approx (0.0).margin (1.0e-4));

    auto previous = curve (0.0);

    for (auto x = 0.001; x < 3.0; x += 0.001)
    {
        const auto y = curve (x);
        REQUIRE (y >= previous);
        REQUIRE (y - previous < 0.0011);
        REQUIRE (y <= 1.0);
        previous = y;
    }

    // Model: a 0 dBFS peak comes out at -1.39 dBFS (Standard -1.16).
    CHECK (20.0 * std::log10 (curve (1.0)) == Catch::Approx (-1.39).margin (0.01));
    CHECK (20.0 * std::log10 (TsDsp::softClip (1.0)) == Catch::Approx (-1.16).margin (0.01));
}

TEST_CASE ("TS round 2 S3: with Clip curve Soft, Clip output never passes 0 dBFS", "[ts][round2]")
{
    for (const auto oversampling : { (int) TsDsp::osOff, (int) TsDsp::os2, (int) TsDsp::os4 })
    {
        auto t = revision2();
        t.attackDb = 12.0;
        t.clip = true;
        t.oversampling = oversampling;
        t.clipCurve = TsDsp::softCurve;

        auto input = programme ((int) rate, 11);

        for (auto* channel : { &input.left, &input.right })
            for (auto& v : *channel)
                v *= 4.0f;

        const auto out = render<TsDsp> (t, input);

        for (int i = 0; i < out.size(); ++i)
            REQUIRE ((std::abs (out.left[(size_t) i]) <= 1.0f && std::abs (out.right[(size_t) i]) <= 1.0f));
    }
}

// ---- Parameters.

TEST_CASE ("TS round 2: the appended parameters, their defaults and revision 2", "[ts][round2]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    TsProcessor processor;
    auto& apvts = processor.getApvts();

    REQUIRE (apvts.getParameter ("attackFocus") != nullptr);
    REQUIRE (apvts.getParameter ("clipCurve") != nullptr);

    const auto targets = processor.readTargets();
    CHECK (targets.attackFocusHz == 0.0);
    CHECK (targets.clipCurve == TsDsp::standardCurve);
    CHECK (targets.dspRevision == 2);
    CHECK (TsDsp::latestDspRevision == 2);
    CHECK (apvts.getParameter ("attackFocus")->getCurrentValueAsText() == "Off");

    const auto set = [&] (const char* id, float value)
    {
        auto* parameter = apvts.getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    };

    set ("attackFocus", 200.0f);
    set ("clipCurve", 1.0f);

    const auto changed = processor.readTargets();
    CHECK (changed.attackFocusHz == Catch::Approx (200.0).margin (1.0));
    CHECK (changed.clipCurve == TsDsp::softCurve);

    // Appended, in this order, after Bypass.
    const auto indexOf = [&] (const char* id) { return apvts.getParameter (id)->getParameterIndex(); };
    CHECK (indexOf ("attackFocus") == indexOf ("bypass") + 1);
    CHECK (indexOf ("clipCurve") == indexOf ("bypass") + 2);
}

// ---- CPU: revision 1 against 2 in the same run, and Attack focus.

TEST_CASE ("ts round 2 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, blocks = 6000, runs = 5;
    const auto input = programme (blockSize * 64, 13);

    const auto measure = [&] (TsDsp::Targets t)
    {
        std::vector<double> times;

        for (int run = 0; run < runs; ++run)
        {
            TsDsp dsp;
            dsp.setTargets (t);
            dsp.prepare (rate);
            auto buffer = input;
            const auto begin = std::chrono::steady_clock::now();

            for (int b = 0; b < blocks; ++b)
            {
                const auto start = (b % 64) * blockSize;
                float* main[] { buffer.left.data() + start, buffer.right.data() + start };
                dsp.process (main, 2, nullptr, 0, blockSize);
            }

            times.push_back (std::chrono::duration<double> (std::chrono::steady_clock::now() - begin).count());
        }

        std::sort (times.begin(), times.end());
        return times[runs / 2];
    };

    TsDsp::Targets base;
    base.attackDb = 6.0;
    base.sustainDb = -6.0;

    const auto settings = [&] (int revision, bool clip, double focus, double dryGain)
    {
        auto t = base;
        t.dspRevision = revision;
        t.clip = clip;
        t.attackFocusHz = focus;
        t.dryGain = dryGain;
        return t;
    };

    const struct { const char* name; TsDsp::Targets targets; } cases[] {
        { "revision 1, Attack +6, Sustain -6", settings (1, false, 0.0, 0.0) },
        { "revision 2, Attack +6, Sustain -6", settings (2, false, 0.0, 0.0) },
        { "revision 2, Attack focus 200 Hz", settings (2, false, 200.0, 0.0) },
        { "revision 1, Clip 2x, Dry 0 dB", settings (1, true, 0.0, 1.0) },
        { "revision 2, Clip 2x, Dry 0 dB (Dry oversampled)", settings (2, true, 0.0, 1.0) },
    };

    for (const auto& c : cases)
        std::printf ("ts round 2 cpu, %s: %.1f ms for %d blocks of %d (median of %d)\n", c.name, 1000.0 * measure (c.targets), blocks, blockSize, runs);

    SUCCEED();
}
