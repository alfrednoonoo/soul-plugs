// Phase 6 for Soul TS (docs/research/phase6/ts.md, section 6): P6-TS-2 to 4, bit-exact for every
// project, revision 1's P6-TS-5 (P6-CORE-8: the detector's cuts rest while off), and P6-TS-6's
// measurement of Wet plus Dry with Clip oversampled. LegacyTsV174Dsp is TsDsp as released in v1.7.4.
#include "TsDsp.h"
#include "LegacyTsV174Dsp.h"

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

// Drum-like hits at several levels over a bass line and a little noise, with a silent stretch; the
// right channel differs.
Stereo programme (int numSamples, unsigned seed)
{
    std::mt19937 random (seed);
    std::uniform_real_distribution<double> noise (-1.0, 1.0);
    Stereo s (numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto t = (double) i / rate;
        const auto hitIndex = i / 9000;
        const auto since = (double) (i % 9000) / rate;
        const auto level = std::pow (10.0, (-30.0 + 24.0 * (double) ((hitIndex * 5) % 7) / 6.0) / 20.0);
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
        case 1: t.contour = 0; t.link = false; t.pump = 0.4; break;                                   // Sharp, unlinked
        case 2: t.contour = 2; t.sustainDb = 8.0; t.lengthMs = 60.0; t.deadbandDb = 0.0; break;        // Smooth
        case 3: t.detector = 2; t.channels = 1; t.highpassOn = true; t.highpassHz = 120.0; break;      // Mid, Mid only
        case 4: t.detector = 3; t.channels = 2; t.link = false; break;                                 // Side, Side only
        case 5: t.detector = 1; t.lookahead = 2; break;                                                // sidechain
        case 6: t.clip = true; t.oversampling = 1; t.attackDb = 12.0; t.dryGain = 0.5; t.lookahead = 1; break;
        case 7: t.clip = true; t.oversampling = 2; t.listen = true; break;
        case 8: t.clip = true; t.oversampling = 0; t.lowpassOn = true; t.lowpassHz = 3000.0; t.sensitivity = 1.0; break;
        case 9: t.sustainDb = 0.0; t.pump = 1.0; t.speedMs = 30.0; t.outputGain = 0.7; break;
        default: break;
    }
}

// Half-way: Attack, Sustain, the cuts, Link and the detector move.
template <typename Targets>
void change (Targets& t)
{
    t.attackDb = -t.attackDb;
    t.sustainDb = t.sustainDb == 0.0 ? 4.0 : 0.0;
    t.highpassOn = ! t.highpassOn;
    t.highpassHz = 200.0;
    t.link = ! t.link;
    t.detector = t.detector == 2 ? 0 : 2;
    t.contour = (t.contour + 1) % 3;
}

struct Render
{
    Stereo audio;
    std::vector<float> columns;
    int latency = 0;
};

template <typename Dsp, typename Targets>
Render render (Targets targets, int numChannels, const Stereo& input, const Stereo* key, int numKey, bool changeHalfWay)
{
    Dsp dsp;
    dsp.setTargets (targets);
    dsp.prepare (rate);
    dsp.setHistoryColumns (3000);

    Render result { input, {}, 0 };
    auto& signal = result.audio;
    constexpr int sizes[] { 333, 1, 64, 517, 7, 256, 1024 };
    auto turn = 0;
    auto changed = false;
    typename Dsp::HistoryColumn columns[64];

    for (int start = 0; start < signal.size(); ++turn)
    {
        if (changeHalfWay && ! changed && start >= signal.size() / 2)
        {
            change (targets);
            changed = true;
        }

        const auto count = std::min (sizes[turn % 7], signal.size() - start);
        float* main[] { signal.left.data() + start, signal.right.data() + start };
        const float* keys[] { nullptr, nullptr };

        if (key != nullptr)
        {
            keys[0] = key->left.data() + start;
            keys[1] = key->right.data() + start;
        }

        dsp.setTargets (targets);
        dsp.process (main, numChannels, key != nullptr ? keys : nullptr, numKey, count);

        for (int n; (n = dsp.popHistory (columns, 64)) > 0;)
            for (int c = 0; c < n; ++c)
                result.columns.insert (result.columns.end(), { columns[c].inputDb, columns[c].outputDb, columns[c].gainDb, columns[c].hit ? 1.0f : 0.0f });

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
Render renderVariant (int variant, int revision, int numChannels, int numKey, bool changeHalfWay)
{
    Targets t;
    configure (t, variant);

    if constexpr (requires { t.dspRevision; })
        t.dspRevision = revision;

    const auto input = programme ((int) (2.0 * rate), 5);
    const auto key = programme ((int) (2.0 * rate), 9);
    return render<Dsp> (t, numChannels, input, numKey > 0 ? &key : nullptr, numKey, changeHalfWay);
}

void requireIdentical (const Render& now, const Render& old, int numChannels)
{
    REQUIRE (now.columns.size() > 100);
    CHECK (now.latency == old.latency);
    CHECK (sameBits (now.audio.left, old.audio.left));

    if (numChannels > 1)
        CHECK (sameBits (now.audio.right, old.audio.right));

    CHECK (sameBits (now.columns, old.columns));
}
} // namespace

TEST_CASE ("TS P6: revision 0 renders and draws its history as v1.7.4, to the bit", "[ts][p6]")
{
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5, 6, 7, 8, 9);
    const auto changeHalfWay = GENERATE (false, true);
    const auto numChannels = GENERATE (2, 1);
    const auto numKey = GENERATE (2, 1);

    INFO ("variant " << variant << (changeHalfWay ? ", settings moved half-way" : "") << ", " << numChannels << " main and " << numKey << " sidechain channel(s)");
    requireIdentical (renderVariant<TsDsp, TsDsp::Targets> (variant, 0, numChannels, numKey, changeHalfWay),
                      renderVariant<LegacyTsV174Dsp, LegacyTsV174Dsp::Targets> (variant, 0, numChannels, numKey, changeHalfWay), numChannels);
}

TEST_CASE ("TS P6: revision 1 with cuts that don't switch on is v1.7.4's, to the bit", "[ts][p6]")
{
    // A cut fully off isn't run (P6-CORE-8), which leaves the output as it was until one comes back.
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5, 6, 7, 8, 9);
    const auto numChannels = GENERATE (2, 1);

    INFO ("variant " << variant << ", " << numChannels << " main channel(s)");
    requireIdentical (renderVariant<TsDsp, TsDsp::Targets> (variant, 1, numChannels, 2, false),
                      renderVariant<LegacyTsV174Dsp, LegacyTsV174Dsp::Targets> (variant, 0, numChannels, 2, false), numChannels);
}

TEST_CASE ("TS P6-TS-5: a detector cut that was fully off starts from rest", "[ts][p6]")
{
    const auto measure = [] (int revision)
    {
        TsDsp::Targets t;
        t.attackDb = 9.0;
        t.sustainDb = -6.0;
        t.dspRevision = revision;

        auto s = programme ((int) rate, 3);
        TsDsp dsp;
        dsp.setTargets (t);
        dsp.prepare (rate);

        for (int start = 0; start < s.size(); start += 128)
        {
            if (start >= s.size() / 2)
            {
                t.highpassOn = true;
                t.highpassHz = 300.0;
            }

            float* main[] { s.left.data() + start, s.right.data() + start };
            dsp.setTargets (t);
            dsp.process (main, 2, nullptr, 0, std::min (128, s.size() - start));
        }

        return s.left;
    };

    const auto now = measure (1);   // revision 1 (round 2's hold changes the first half too)
    const auto old = measure (0);
    const auto half = now.size() / 2;

    CHECK (std::memcmp (now.data(), old.data(), half * sizeof (float)) == 0);
    CHECK (std::memcmp (now.data() + half, old.data() + half, (now.size() - half) * sizeof (float)) != 0);

    for (const auto x : now)
        REQUIRE (std::isfinite (x));
}

// P6-TS-6: Wet 0 dB plus Dry 0 dB with Clip on, under the clip knee, at each oversampling setting.
// The dry path is a plain delay of the oversampler's integer latency; a minimum-phase oversampler
// shifts the wet's phase near the top, so the sum may dip there. Recorded, not yet a pass/fail.
TEST_CASE ("ts p6 dry phase measurement", "[.measure]")
{
    for (const auto oversampling : { (int) TsDsp::osOff, (int) TsDsp::os2, (int) TsDsp::os4 })
    {
        std::printf ("ts p6 dry phase, Clip on, oversampling index %d, Wet + Dry at -20 dBFS, gain against +6.02 dB:", oversampling);

        for (const auto hz : { 1000.0, 5000.0, 10000.0, 15000.0, 18000.0, 20000.0, 21000.0 })
        {
            TsDsp::Targets t;
            t.clip = true;
            t.oversampling = oversampling;
            t.dryGain = 1.0;

            TsDsp dsp;
            dsp.setTargets (t);
            dsp.prepare (rate);

            const auto amplitude = 0.1;
            Stereo s ((int) (0.5 * rate));

            for (int i = 0; i < s.size(); ++i)
                s.left[(size_t) i] = s.right[(size_t) i] = (float) (amplitude * std::sin (2.0 * pi * hz * i / rate));

            for (int start = 0; start < s.size(); start += 256)
            {
                float* main[] { s.left.data() + start, s.right.data() + start };
                dsp.setTargets (t);
                dsp.process (main, 2, nullptr, 0, std::min (256, s.size() - start));
            }

            // The amplitude over the last 0.25 s, from its mean square.
            auto sum = 0.0;
            const auto from = s.size() / 2;

            for (int i = from; i < s.size(); ++i)
                sum += (double) s.left[(size_t) i] * (double) s.left[(size_t) i];

            const auto gainDb = 20.0 * std::log10 (std::sqrt (2.0 * sum / (double) (s.size() - from)) / amplitude);
            std::printf (" %.0f Hz %+.2f dB;", hz, gainDb - 20.0 * std::log10 (2.0));
        }

        std::printf ("\n");
    }

    SUCCEED();
}

// CPU before and after, in the same run: v1.7.4's engine against a new instance, Attack +6 and
// Sustain -6 dB on the suite's noise, stereo, on a mono bus, and with the Mid detector.
TEST_CASE ("ts p6 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, blocks = 6000, runs = 5;

    const auto measure = [] (auto& dsp, auto targets, int numChannels)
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
            const auto loud = block % 40 < 4;

            for (int i = 0; i < blockSize; ++i)
            {
                left[i] = noise (random) * (loud ? 1.0f : 0.05f);
                right[i] = noise (random) * (loud ? 1.0f : 0.05f);
            }

            const auto start = std::chrono::steady_clock::now();
            dsp.setTargets (targets);
            dsp.process (channels, numChannels, nullptr, 0, blockSize);
            spent += std::chrono::steady_clock::now() - start;
        }

        return 100.0 * spent.count() / ((double) (blocks * blockSize) / rate);
    };

    struct Row { const char* name; int numChannels; int detector; };

    for (const auto& row : { Row { "stereo", 2, 0 }, Row { "mono", 1, 0 }, Row { "stereo, Mid detector", 2, 2 } })
    {
        std::vector<double> old, now;

        for (int run = 0; run < runs; ++run)
        {
            LegacyTsV174Dsp::Targets o;
            TsDsp::Targets n;
            o.attackDb = n.attackDb = 6.0;
            o.sustainDb = n.sustainDb = -6.0;
            o.detector = n.detector = row.detector;
            n.dspRevision = TsDsp::latestDspRevision;

            LegacyTsV174Dsp a;
            TsDsp b;
            old.push_back (measure (a, o, row.numChannels));
            now.push_back (measure (b, n, row.numChannels));
        }

        std::sort (old.begin(), old.end());
        std::sort (now.begin(), now.end());

        const auto o = old[runs / 2], n = now[runs / 2];
        std::printf ("ts p6 cpu (median of %d, 48 kHz, 128 samples, Attack +6, Sustain -6 dB), %s: v1.7.4 %.3f %%; today %.3f %% (%+.0f %%)\n",
                     runs, row.name, o, n, 100.0 * (n / o - 1.0));
    }

    SUCCEED();
}
