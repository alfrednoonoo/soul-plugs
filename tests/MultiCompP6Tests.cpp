// Phase 6 for Soul MultiComp (docs/research/phase6/multicomp.md, section 6): P6-MULTICOMP-1, 5 and
// 11 and MultiComp's share of P6-COMP-2, bit-exact speed-ups, and revision 1's P6-MULTICOMP-9
// (feedback detection before the band's Gain and make-up). LegacyMultiCompV174Dsp is
// MultiCompDsp as released in v1.7.4.
#include "LegacyMultiCompV174Dsp.h"
#include "MultiCompDsp.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <utility>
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

// Tones and noise under a level swing of about 40 dB, so every band's level crosses its knee
// again and again.
Stereo programme (int numSamples, unsigned seed)
{
    std::mt19937 random (seed);
    std::uniform_real_distribution<double> noise (-1.0, 1.0);
    Stereo signal (numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto envelope = 0.01 + 0.9 * std::pow (0.5 + 0.5 * std::sin (2.0 * pi * 2.0 * i / rate), 3.0);
        const auto tone = std::sin (2.0 * pi * 90.0 * i / rate) + 0.5 * std::sin (2.0 * pi * 900.0 * i / rate)
                        + 0.3 * std::sin (2.0 * pi * 7000.0 * i / rate);

        signal.left[(size_t) i] = (float) (envelope * (0.6 * tone + 0.2 * noise (random)));
        signal.right[(size_t) i] = (float) (envelope * (0.4 * tone + 0.3 * noise (random)));
    }

    return signal;
}

// Settings that reach every path, the same on v1.7.4's engine and today's.
template <typename Targets>
void configure (Targets& t, int crossover, int variant)
{
    t.numBands = 4;
    t.crossover = (decltype (t.crossover)) crossover;
    t.wetGain = 0.9;
    t.dryGain = 0.2;

    const double tops[] { 150.0, 1200.0, 6000.0, 20000.0 };

    for (size_t b = 0; b < 4; ++b)
    {
        auto& band = t.bands[b];
        band.topHz = tops[b];
        band.thresholdDb = -18.0 - 4.0 * (double) b;
        band.ratio = 3.0;
        band.kneeDb = b == 2 ? 0.0 : 6.0;
        band.attackMs = 3.0;
        band.releaseMs = 80.0;
    }

    switch (variant)
    {
        case 1: t.bands[1].feedback = true; t.bands[1].gainDb = 4.0; t.bands[2].autoMakeup = true; t.bands[2].feedback = true; break;
        case 2: t.bands[0].channel = 1; t.bands[1].channel = 2; t.bands[2].channel = 3; t.bands[3].channel = 4; break;
        case 3: t.bands[1].upward = true; t.bands[3].ratio = 0.6; t.depth = 0.7; t.time = 1.5; break;
        case 4: t.detector = 3; t.bands[2].sidechain = true; t.limitOutput = true; break;
        case 5:
            t.bands[0].lookaheadMs = 4.0;
            t.bands[2].lookaheadMs = 1.5;
            t.bands[1].detectorHpHz = 300.0;
            t.bands[3].detectorLpHz = 9000.0;
            t.bands[2].detectorTilt = 3.0;
            break;
        case 6: t.numBands = 7; t.bands[3].topHz = 9000.0; t.bands[4].topHz = 12000.0; t.bands[5].topHz = 15000.0; t.bands[1].solo = true; break;
        case 7: t.bands[0].ratio = 100.0; t.bands[1].kneeDb = 24.0; t.bands[2].active = false; t.bands[3].mute = true; t.attack90 = true; break;
        case 8: // Stereo and Mid only (MULTICOMP-5's mono path), with Feedback, the detector EQ and lookahead
            t.bands[1].channel = 3;
            t.bands[1].feedback = true;
            t.bands[1].gainDb = 3.0;
            t.bands[3].channel = 3;
            t.bands[2].detectorHpHz = 2000.0;
            t.bands[2].detectorTilt = -2.0;
            t.bands[0].lookaheadMs = 2.0;
            t.limitOutput = true;
            break;
        case 9: // a stereo sidechain's detector, through the detector EQ
            t.detector = 3;
            t.bands[0].detectorLpHz = 120.0;
            t.bands[1].detectorTilt = 4.0;
            t.bands[2].detectorHpHz = 3000.0;
            break;
        default: break;
    }
}

// Half-way: thresholds, knees, ratios, Gain and Feedback move, and Upward comes on.
template <typename Targets>
void change (Targets& t)
{
    t.bands[0].thresholdDb -= 6.0;
    t.bands[1].kneeDb = 2.0;
    t.bands[2].ratio = 1.5;
    t.bands[3].gainDb = -3.0;
    t.bands[0].feedback = ! t.bands[0].feedback;
    t.bands[0].gainDb = 5.0;
    t.bands[2].upward = ! t.bands[2].upward;
    t.depth = t.depth == 1.0 ? 0.8 : 1.0;
}

template <typename Dsp, typename Targets>
void prepare (Dsp& dsp, const Targets& targets)
{
    dsp.prepare (rate);
    dsp.setSynchronousDesign (true);
    dsp.snapToTargets (targets);
}

// Variable block sizes, with setTargets before each block as the processor does.
template <typename Dsp, typename Targets>
void render (Dsp& dsp, Targets targets, Stereo& signal, Stereo& key, bool changeHalfWay)
{
    constexpr int sizes[] { 333, 1, 128, 517, 7 };
    auto turn = 0;
    auto changed = false;

    for (int start = 0; start < signal.size();)
    {
        if (changeHalfWay && ! changed && start >= signal.size() / 2)
        {
            change (targets);
            changed = true;
        }

        const auto count = std::min (sizes[turn++ % 5], signal.size() - start);
        float* main[] { signal.left.data() + start, signal.right.data() + start };
        const float* keys[] { key.left.data() + start, key.right.data() + start };

        dsp.setTargets (targets);
        dsp.process (main, 2, keys, 2, count);
        start += count;
    }
}

// P6-MULTICOMP-5: the same, with the main bus mono or stereo as monoAt says at each block's
// start, and band 2 turned Left for a stretch when asked.
template <typename Dsp, typename Targets>
void renderBuses (Dsp& dsp, Targets targets, Stereo& signal, Stereo& key, bool (*monoAt) (double), bool leftBandWhile)
{
    constexpr int sizes[] { 333, 1, 128, 517, 7 };
    auto turn = 0;

    for (int start = 0; start < signal.size();)
    {
        const auto where = (double) start / (double) signal.size();
        auto now = targets;

        if (leftBandWhile && where > 0.3 && where < 0.5)
            now.bands[1].channel = 1;

        const auto count = std::min (sizes[turn++ % 5], signal.size() - start);
        float* main[] { signal.left.data() + start, signal.right.data() + start };
        const float* keys[] { key.left.data() + start, key.right.data() + start };

        dsp.setTargets (now);
        dsp.process (main, monoAt (where) ? 1 : 2, keys, 2, count);
        start += count;
    }
}

// The band's per-block peak gain reduction, for the feedback test.
std::vector<float> reductionTrace (const MultiCompDsp::Targets& targets, const Stereo& input, int band)
{
    MultiCompDsp dsp;
    prepare (dsp, targets);

    auto signal = input;
    std::vector<float> trace;

    for (int start = 0; start < signal.size(); start += 256)
    {
        float* main[] { signal.left.data() + start, signal.right.data() + start };
        dsp.setTargets (targets);
        dsp.process (main, 2, nullptr, 0, std::min (256, signal.size() - start));
        trace.push_back (dsp.takeGainReduction (band));
    }

    return trace;
}
} // namespace

TEST_CASE ("MultiComp P6: revision 0 renders exactly as v1.7.4, with every path and settings moving", "[multicomp][p6]")
{
    const auto crossover = GENERATE (0, 1, 2, 3);
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5, 6, 7, 8, 9);
    const auto moving = GENERATE (false, true);

    LegacyMultiCompV174Dsp::Targets old;
    MultiCompDsp::Targets now;
    configure (old, crossover, variant);
    configure (now, crossover, variant);
    now.dspRevision = 0;

    LegacyMultiCompV174Dsp legacy;
    MultiCompDsp current;
    prepare (legacy, old);
    prepare (current, now);

    REQUIRE (current.getLatencySamples() == legacy.getLatencySamples());

    auto a = programme (16000, 41);
    auto b = a;
    auto keyA = programme (16000, 42);
    auto keyB = keyA;

    render (legacy, old, a, keyA, moving);
    render (current, now, b, keyB, moving);

    INFO ("crossover " << crossover << ", variant " << variant << ", moving " << moving);
    REQUIRE (a.left == b.left);
    REQUIRE (a.right == b.right);
}

TEST_CASE ("MultiComp P6: revision 1 is v1.7.4's sound unless a Feedback band has Gain", "[multicomp][p6]")
{
    const auto crossover = GENERATE (0, 3);
    const auto variant = GENERATE (0, 2, 3, 4, 5, 6, 7);

    LegacyMultiCompV174Dsp::Targets old;
    MultiCompDsp::Targets now;
    configure (old, crossover, variant);
    configure (now, crossover, variant);

    // Feedback with no Gain and no make-up: the same gain either way.
    old.bands[1].feedback = now.bands[1].feedback = true;
    now.dspRevision = 1;

    LegacyMultiCompV174Dsp legacy;
    MultiCompDsp current;
    prepare (legacy, old);
    prepare (current, now);

    auto a = programme (16000, 51);
    auto b = a;
    auto keyA = programme (16000, 52);
    auto keyB = keyA;

    render (legacy, old, a, keyA, false);
    render (current, now, b, keyB, false);

    INFO ("crossover " << crossover << ", variant " << variant);
    REQUIRE (a.left == b.left);
    REQUIRE (a.right == b.right);
}

TEST_CASE ("MultiComp P6-MULTICOMP-9: in revision 1, a Feedback band's compression doesn't depend on its Gain or make-up", "[multicomp][p6]")
{
    const auto input = programme (48000, 61);
    const auto channel = GENERATE (0, 3); // Stereo and Mid

    MultiCompDsp::Targets plain;
    configure (plain, GENERATE (0, 3), 0);
    plain.bands[1].feedback = true;
    plain.bands[1].channel = channel;
    plain.bands[1].thresholdDb = -30.0; // about 6 dB of feedback reduction on the loud parts

    auto boosted = plain;
    boosted.bands[1].gainDb = 6.0;
    boosted.bands[1].autoMakeup = true;

    SECTION ("Revision 1: the same reduction, to the bit")
    {
        plain.dspRevision = boosted.dspRevision = 1;
        const auto a = reductionTrace (plain, input, 1);
        CHECK (*std::max_element (a.begin(), a.end()) > 3.0f);
        CHECK (a == reductionTrace (boosted, input, 1));
    }

    SECTION ("Revision 0 (v1.7.4): Gain feeds back and moves it")
    {
        plain.dspRevision = boosted.dspRevision = 0;
        CHECK (reductionTrace (plain, input, 1) != reductionTrace (boosted, input, 1));
    }
}

TEST_CASE ("MultiComp P6-MULTICOMP-5: a mono bus renders exactly as v1.7.4, in the mono path and out of it", "[multicomp][p6]")
{
    const auto crossover = GENERATE (0, 1, 2, 3);
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5, 7, 8, 9); // 2 has Left, Right and Side bands: the stereo path

    LegacyMultiCompV174Dsp::Targets old;
    MultiCompDsp::Targets now;
    configure (old, crossover, variant);
    configure (now, crossover, variant);

    LegacyMultiCompV174Dsp legacy;
    MultiCompDsp current;
    prepare (legacy, old);
    prepare (current, now);

    auto a = programme (16000, 71);
    auto b = a;
    auto keyA = programme (16000, 72);
    auto keyB = keyA;

    const auto alwaysMono = [] (double) { return true; };
    renderBuses (legacy, old, a, keyA, +alwaysMono, false);
    renderBuses (current, now, b, keyB, +alwaysMono, false);

    INFO ("crossover " << crossover << ", variant " << variant);
    REQUIRE (a.left == b.left);
}

TEST_CASE ("MultiComp P6-MULTICOMP-5: switching between mono and stereo mid-stream renders exactly as v1.7.4", "[multicomp][p6]")
{
    const auto crossover = GENERATE (0, 1, 2, 3);
    const auto variant = GENERATE (0, 5, 8, 9);
    const auto leftBand = GENERATE (false, true); // a Left band leaves the mono path for a while

    LegacyMultiCompV174Dsp::Targets old;
    MultiCompDsp::Targets now;
    configure (old, crossover, variant);
    configure (now, crossover, variant);

    LegacyMultiCompV174Dsp legacy;
    MultiCompDsp current;
    prepare (legacy, old);
    prepare (current, now);

    // A stereo programme whose right differs, so a stale right channel would show at once.
    auto a = programme (24000, 81);
    auto b = a;
    auto keyA = programme (24000, 82);
    auto keyB = keyA;

    const auto pattern = [] (double where) { return where < 0.25 || (where >= 0.55 && where < 0.8); };
    renderBuses (legacy, old, a, keyA, +pattern, leftBand);
    renderBuses (current, now, b, keyB, +pattern, leftBand);

    INFO ("crossover " << crossover << ", variant " << variant << ", Left band " << leftBand);
    REQUIRE (a.left == b.left);

    // The right is written back only while stereo; while mono both left it as the input.
    REQUIRE (a.right == b.right);
}

TEST_CASE ("MultiComp P6-MULTICOMP-5: stereo, a reset, then mono renders exactly as v1.7.4", "[multicomp][p6]")
{
    // After a reset the mono path comes back for the LR and Dynamic crossovers (every state is
    // cleared); not for Linear, whose convolver a reset doesn't clear.
    const auto crossover = GENERATE (0, 1, 2, 3);
    const auto variant = GENERATE (0, 8);

    LegacyMultiCompV174Dsp::Targets old;
    MultiCompDsp::Targets now;
    configure (old, crossover, variant);
    configure (now, crossover, variant);

    LegacyMultiCompV174Dsp legacy;
    MultiCompDsp current;
    prepare (legacy, old);
    prepare (current, now);

    auto a = programme (24000, 91);
    auto b = a;
    auto keyA = programme (24000, 92);
    auto keyB = keyA;

    const auto half = a.size() / 2;

    Stereo firstA (half), firstB (half), keyFirst (half);
    std::copy_n (a.left.begin(), half, firstA.left.begin());
    std::copy_n (a.right.begin(), half, firstA.right.begin());
    firstB = firstA;
    std::copy_n (keyA.left.begin(), half, keyFirst.left.begin());
    std::copy_n (keyA.right.begin(), half, keyFirst.right.begin());
    auto keyFirstB = keyFirst;

    const auto alwaysStereo = [] (double) { return false; };
    renderBuses (legacy, old, firstA, keyFirst, +alwaysStereo, false);
    renderBuses (current, now, firstB, keyFirstB, +alwaysStereo, false);
    REQUIRE (firstA.left == firstB.left);

    legacy.reset();
    current.reset();

    const auto alwaysMono = [] (double) { return true; };
    renderBuses (legacy, old, a, keyA, +alwaysMono, false);
    renderBuses (current, now, b, keyB, +alwaysMono, false);

    INFO ("crossover " << crossover << ", variant " << variant);
    REQUIRE (a.left == b.left);
}

// CPU before and after, in the same run: v1.7.4's engine against today's, 4 bands at the
// defaults and with Threshold -20 dB (the item's row), on the same noise as the suite's reference.
TEST_CASE ("multicomp p6 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, blocks = 6000, runs = 5;

    const auto measure = [] (auto& dsp, auto targets, int numMain)
    {
        prepare (dsp, targets);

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
            dsp.process (channels, numMain, nullptr, 0, blockSize);
            spent += std::chrono::steady_clock::now() - start;
        }

        return 100.0 * spent.count() / ((double) (blocks * blockSize) / rate);
    };

    for (const auto& [thresholdDb, numMain] : { std::pair { 0.0, 2 }, std::pair { -20.0, 2 }, std::pair { 0.0, 1 } })
    {
        std::vector<double> old, now;

        for (int run = 0; run < runs; ++run)
        {
            LegacyMultiCompV174Dsp::Targets o;
            MultiCompDsp::Targets n;
            n.dspRevision = MultiCompDsp::latestDspRevision;

            for (size_t b = 0; b < 4; ++b)
                o.bands[b].thresholdDb = n.bands[b].thresholdDb = thresholdDb;

            LegacyMultiCompV174Dsp legacy;
            old.push_back (measure (legacy, o, numMain));

            MultiCompDsp current;
            now.push_back (measure (current, n, numMain));
        }

        std::sort (old.begin(), old.end());
        std::sort (now.begin(), now.end());

        const auto o = old[runs / 2], n = now[runs / 2];
        std::printf ("multicomp p6 cpu (median of %d, 48 kHz, 128 samples, %s bus, 4 bands), Threshold %.0f dB: v1.7.4 %.3f %%; "
                     "today %.3f %% (%+.0f %%)\n",
                     runs, numMain == 1 ? "mono" : "stereo", thresholdDb, o, n, 100.0 * (n / o - 1.0));
    }

    SUCCEED();
}

TEST_CASE ("MultiComp P6 step 4: revision 2 is revision 1 to the bit outside Linear phase", "[multicomp][p6]")
{
    // Revision 2 so far changes only the Linear phase crossover (LinearCrossover2).
    const auto crossover = GENERATE (0, 1, 3);
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5, 6, 7, 8, 9);
    const auto moving = GENERATE (false, true);

    MultiCompDsp::Targets one, two;
    configure (one, crossover, variant);
    configure (two, crossover, variant);
    one.dspRevision = 1;
    two.dspRevision = 2;

    MultiCompDsp first, second;
    prepare (first, one);
    prepare (second, two);

    auto a = programme (16000, 61);
    auto b = a;
    auto keyA = programme (16000, 62);
    auto keyB = keyA;

    render (first, one, a, keyA, moving);
    render (second, two, b, keyB, moving);

    INFO ("crossover " << crossover << ", variant " << variant << ", moving " << moving);
    REQUIRE (a.left == b.left);
    REQUIRE (a.right == b.right);
}
