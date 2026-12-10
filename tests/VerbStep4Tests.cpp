// Phase 6 step 4 for Soul Verb (docs/phase6-design/core.md section 2.5): revision 1's convolver on
// fancy::dsp::ComplexFft's split transforms (P6-VERB-1) and Freeze's paired capture (P6-VERB-5),
// against direct convolution, against revision 0, and without allocation. Model for the -120 dB
// limit: a float32 L + iR partitioned convolution against exact, -136 dB, so two engines about
// -133 dB.

#include "AllocationCount.h"
#include "Convolver.h"
#include "VerbW3.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

using verb::Convolver;

namespace
{
std::vector<float> noise (int length, unsigned seed, double decaySamples = 0.0)
{
    std::mt19937 generator (seed);
    std::uniform_real_distribution<float> distribution (-1.0f, 1.0f);
    std::vector<float> samples ((size_t) length);

    for (int i = 0; i < length; ++i)
        samples[(size_t) i] = distribution (generator) * (decaySamples > 0.0 ? (float) std::exp (-(double) i / decaySamples) : 1.0f);

    return samples;
}

std::vector<double> direct (const std::vector<float>& input, const std::vector<float>& ir, int length)
{
    std::vector<double> output ((size_t) length, 0.0);

    for (size_t n = 0; n < input.size(); ++n)
        if (input[n] != 0.0f)
            for (size_t k = 0; k < ir.size() && n + k < output.size(); ++k)
                output[n + k] += (double) input[n] * (double) ir[k];

    return output;
}

struct Output
{
    std::vector<float> left, right;
};

// A burst of noise through a convolver of this revision, in blocks, offline.
Output render (int revision, Convolver::Mode mode, int irLength, int blockSize, int maxBlock, bool trueStereo, int length)
{
    const auto irLeft = noise (irLength, 1, irLength / 3.0), irRight = noise (irLength, 2, irLength / 3.0);
    const auto crossLeft = noise (irLength, 5, irLength / 4.0), crossRight = noise (irLength, 6, irLength / 4.0);

    auto inputLeft = noise (1500, 3), inputRight = noise (1500, 4);
    inputLeft.resize ((size_t) length, 0.0f);
    inputRight.resize ((size_t) length, 0.0f);

    Convolver convolver (irLeft.data(), irRight.data(), trueStereo ? crossLeft.data() : nullptr, trueStereo ? crossRight.data() : nullptr,
                         irLength, mode, maxBlock, nullptr, revision);

    Output out { std::vector<float> ((size_t) length, 0.0f), std::vector<float> ((size_t) length, 0.0f) };

    for (int start = 0; start < length; start += blockSize)
    {
        const auto count = std::min (blockSize, length - start);
        convolver.process (inputLeft.data() + start, inputRight.data() + start, out.left.data() + start, out.right.data() + start, count, true);
    }

    CHECK (convolver.getLateBlocks() == 0);
    return out;
}
} // namespace

TEST_CASE ("Verb P6 step 4: revision 1's convolver matches direct convolution", "[verb][p6]")
{
    const auto mode = GENERATE (Convolver::Mode::zeroLatency, Convolver::Mode::lowCpu);
    const auto irLength = GENERATE (100, 129, 3000, 20000, 130000);
    const auto blockSize = GENERATE (7, 1000, 8192);
    const auto maxBlock = GENERATE (8192, 32768);

    const auto length = std::min (irLength + 1500 + 8192, 150000);
    const auto out = render (1, mode, irLength, blockSize, maxBlock, false, length);

    auto inputLeft = noise (1500, 3), inputRight = noise (1500, 4);
    const auto expectedLeft = direct (inputLeft, noise (irLength, 1, irLength / 3.0), length);
    const auto expectedRight = direct (inputRight, noise (irLength, 2, irLength / 3.0), length);
    const auto delay = Convolver::latencyOf (mode);

    auto worst = 0.0;

    for (int i = delay; i < length; ++i)
    {
        worst = std::max (worst, std::abs ((double) out.left[(size_t) i] - expectedLeft[(size_t) (i - delay)]));
        worst = std::max (worst, std::abs ((double) out.right[(size_t) i] - expectedRight[(size_t) (i - delay)]));
    }

    CAPTURE (irLength, blockSize, maxBlock);
    CHECK (worst < 2.0e-2);
}

// Revision 1 against revision 0 (JUCE's FFT), both modes, true stereo or not, small and large
// blocks, the IR short and long: the worst sample against the peak.
TEST_CASE ("Verb P6 step 4: revision 1's convolver is revision 0's to -120 dB", "[verb][p6]")
{
    const auto mode = GENERATE (Convolver::Mode::zeroLatency, Convolver::Mode::lowCpu);
    const auto irLength = GENERATE (3000, 130000);
    const auto blockSize = GENERATE (7, 1000);
    const auto trueStereo = GENERATE (false, true);
    const auto maxBlock = GENERATE (8192, 32768);

    const auto length = std::min (irLength + 1500 + 8192, 150000);
    const auto now = render (1, mode, irLength, blockSize, maxBlock, trueStereo, length);
    const auto old = render (0, mode, irLength, blockSize, maxBlock, trueStereo, length);

    auto worst = 0.0, peak = 0.0;

    for (int i = 0; i < length; ++i)
    {
        worst = std::max ({ worst, std::abs ((double) now.left[(size_t) i] - (double) old.left[(size_t) i]),
                            std::abs ((double) now.right[(size_t) i] - (double) old.right[(size_t) i]) });
        peak = std::max ({ peak, std::abs ((double) old.left[(size_t) i]), std::abs ((double) old.right[(size_t) i]) });
    }

    const auto db = 20.0 * std::log10 (std::max (worst, 1.0e-30) / peak);
    CAPTURE (irLength, blockSize, maxBlock, trueStereo, db);
    CHECK (db < -120.0);
}

TEST_CASE ("Verb P6 step 4: revision 1's convolver doesn't allocate while it runs", "[verb][p6]")
{
    const auto mode = GENERATE (Convolver::Mode::zeroLatency, Convolver::Mode::lowCpu);
    const auto trueStereo = GENERATE (false, true);

    constexpr int irLength = 130000, blockSize = 512, length = 160000;
    const auto irLeft = noise (irLength, 1, irLength / 3.0), irRight = noise (irLength, 2, irLength / 3.0);
    const auto input = noise (length, 3);

    Convolver convolver (irLeft.data(), irRight.data(), trueStereo ? irRight.data() : nullptr, trueStereo ? irLeft.data() : nullptr,
                         irLength, mode, 32768, nullptr, 1);

    std::vector<float> left ((size_t) blockSize), right ((size_t) blockSize);
    auto allocations = 0;

    // Offline, so the audio thread runs every block the worker hasn't: the largest transforms are
    // counted here too.
    for (int start = 0; start + blockSize <= length; start += blockSize)
    {
        fancy::test::beginAllocationCount();
        convolver.process (input.data() + start, input.data() + start, left.data(), right.data(), blockSize, true);
        allocations += fancy::test::endAllocationCount();
    }

    CHECK (allocations == 0);
}

// P6-VERB-5: the paired capture holds what the old one held (the frozen sound within 0.01 dB, in
// fact to rounding), at 48 and 384 kHz, and doesn't allocate.
TEST_CASE ("Verb P6 step 4: Freeze's paired capture matches the old one, without allocating", "[verb][p6]")
{
    const auto rate = GENERATE (48000.0, 384000.0);

    verb::SpectralFreeze old, paired;
    old.prepare (rate);
    paired.prepare (rate);
    paired.setPairedCapture (true);

    const auto length = paired.getSize() * 3;
    const auto left = noise (length, 7), right = noise (length, 8);

    for (int i = 0; i < length; ++i)
    {
        const auto tone = 0.5 * std::sin (2.0 * 3.141592653589793 * 440.0 * i / rate);
        old.push (0.2 * left[(size_t) i] + tone, 0.1 * right[(size_t) i] - tone);
        paired.push (0.2 * left[(size_t) i] + tone, 0.1 * right[(size_t) i] - tone);
    }

    old.capture();

    fancy::test::beginAllocationCount();
    paired.capture();
    auto allocations = fancy::test::endAllocationCount();

    auto worst = 0.0, peak = 0.0;

    for (int i = 0; i < 4 * paired.getSize(); ++i)
    {
        double ol, orr, pl, pr;
        old.next (ol, orr);

        fancy::test::beginAllocationCount();
        paired.next (pl, pr);
        allocations += fancy::test::endAllocationCount();

        worst = std::max ({ worst, std::abs (pl - ol), std::abs (pr - orr) });
        peak = std::max ({ peak, std::abs (ol), std::abs (orr) });
    }

    const auto db = 20.0 * std::log10 (std::max (worst, 1.0e-30) / peak);
    CAPTURE (rate, db);
    CHECK (peak > 0.01);
    CHECK (db < -90.0);   // 0.01 dB would be -59 dB
    CHECK (allocations == 0);
}

// Phase 6 step 4, CPU (docs/phase6-design/core.md, section 6): the convolver of revision 0 against
// revision 1, offline (no worker, so every stage's transforms run on the measured thread: the
// work VERB-1 changes, whichever thread does it in a host), 48 kHz, 128-sample blocks, 3 s and
// 10 s IRs, both modes, true stereo or not, in turns within each run; and Freeze's capture,
// separate and paired (VERB-5), at 48 and 384 kHz.
TEST_CASE ("verb step4 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, runs = 5, length = 6 * 48000;
    constexpr double rate = 48000.0;
    static const auto input = noise (length, 3);

    const auto measure = [] (int revision, Convolver::Mode mode, int irLength, bool trueStereo)
    {
        const auto irLeft = noise (irLength, 1, irLength / 3.0), irRight = noise (irLength, 2, irLength / 3.0);
        Convolver convolver (irLeft.data(), irRight.data(), trueStereo ? irRight.data() : nullptr, trueStereo ? irLeft.data() : nullptr,
                             irLength, mode, 8192, nullptr, revision);

        std::vector<float> left ((size_t) blockSize), right ((size_t) blockSize);
        std::chrono::duration<double> spent {};

        for (int start = 0; start + blockSize <= length; start += blockSize)
        {
            const auto begin = std::chrono::steady_clock::now();
            convolver.process (input.data() + start, input.data() + start, left.data(), right.data(), blockSize, true);
            spent += std::chrono::steady_clock::now() - begin;
        }

        return 100.0 * spent.count() / ((double) length / rate);
    };

    struct Row { const char* name; Convolver::Mode mode; int irSeconds; bool trueStereo; };

    for (const auto& row : { Row { "Zero latency, 3 s IR", Convolver::Mode::zeroLatency, 3, false },
                             Row { "Zero latency, 3 s IR, true stereo", Convolver::Mode::zeroLatency, 3, true },
                             Row { "Low CPU, 3 s IR", Convolver::Mode::lowCpu, 3, false },
                             Row { "Zero latency, 10 s IR", Convolver::Mode::zeroLatency, 10, false },
                             Row { "Low CPU, 10 s IR, true stereo", Convolver::Mode::lowCpu, 10, true } })
    {
        std::vector<double> old, now;

        for (int run = 0; run < runs; ++run)
        {
            old.push_back (measure (0, row.mode, row.irSeconds * 48000, row.trueStereo));
            now.push_back (measure (1, row.mode, row.irSeconds * 48000, row.trueStereo));
        }

        std::sort (old.begin(), old.end());
        std::sort (now.begin(), now.end());

        const auto o = old[runs / 2], n = now[runs / 2];
        std::printf ("verb step4 cpu (median of %d, 48 kHz, 128 samples, offline, audio thread and stages together), %s: "
                     "revision 0 %.3f %%; revision 1 %.3f %% (%+.0f %%)\n",
                     runs, row.name, o, n, 100.0 * (n / o - 1.0));
    }

    for (const auto freezeRate : { 48000.0, 384000.0 })
    {
        std::vector<double> old, now;

        for (int run = 0; run < runs; ++run)
        {
            for (const auto pairedCapture : { false, true })
            {
                verb::SpectralFreeze freeze;
                freeze.prepare (freezeRate);
                freeze.setPairedCapture (pairedCapture);

                for (int i = 0; i < freeze.getSize() * 2; ++i)
                    freeze.push (0.2 * input[(size_t) (i % length)], -0.1 * input[(size_t) ((i + 999) % length)]);

                const auto begin = std::chrono::steady_clock::now();
                freeze.capture();
                const std::chrono::duration<double> took = std::chrono::steady_clock::now() - begin;
                (pairedCapture ? now : old).push_back (1.0e6 * took.count());
            }
        }

        std::sort (old.begin(), old.end());
        std::sort (now.begin(), now.end());

        const auto o = old[runs / 2], n = now[runs / 2];
        std::printf ("verb step4 cpu, Freeze capture at %.0f kHz (median of %d): separate %.0f us; paired %.0f us (%+.0f %%)\n",
                     freezeRate / 1000.0, runs, o, n, 100.0 * (n / o - 1.0));
    }

    SUCCEED();
}
