#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <fancy/dsp/LinearCrossover.h>
#include <fancy/dsp/LinearCrossover2.h>
#include <fancy/dsp/UniformConvolver.h>

#include "AllocationCount.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

// Phase 6 step 4 (P6-CORE-3, docs/phase6-design/core.md sections 2.3 and 5): the shared convolver
// and LinearCrossover2. Limits from docs/research/phase6/core-step4-model.py (about -138 dB
// against direct convolution, so -120 dB leaves 18 dB).

namespace
{
constexpr int partition = 512, depth = 8;

std::vector<float> noise (int length, unsigned seed, float level = 0.5f)
{
    std::mt19937 random (seed);
    std::uniform_real_distribution<float> value (-level, level);
    std::vector<float> x ((size_t) length);

    for (auto& v : x)
        v = value (random);

    return x;
}

std::vector<double> decaying (int length, unsigned seed)
{
    std::mt19937 random (seed);
    std::normal_distribution<double> value;
    std::vector<double> h ((size_t) length);

    for (int n = 0; n < length; ++n)
        h[(size_t) n] = value (random) * std::exp (-(double) n / 800.0);

    return h;
}

// A short kernel in the middle of a long one: only partitions 3 and 4 hold anything.
std::vector<double> centredShort()
{
    std::vector<double> h ((size_t) (depth * partition - 1), 0.0);

    for (int m = -52; m <= 52; ++m)
        h[(size_t) (2047 + m)] = 0.3 * (0.5 + 0.5 * std::cos (std::acos (-1.0) * m / 53.0));

    return h;
}

// y[n] = (h * x)[n - partition], in double.
std::vector<double> direct (const std::vector<float>& x, const std::vector<double>& h)
{
    std::vector<double> y (x.size(), 0.0);

    for (size_t n = (size_t) partition; n < x.size(); ++n)
    {
        auto sum = 0.0;
        const auto m = n - (size_t) partition;

        for (size_t k = 0; k < h.size() && k <= m; ++k)
            if (h[k] != 0.0)
                sum += h[k] * (double) x[m - k];

        y[n] = sum;
    }

    return y;
}

double errorDb (const std::vector<float>& y, const std::vector<double>& reference, size_t from)
{
    auto error = 0.0, power = 0.0;

    for (size_t n = from; n < y.size(); ++n)
    {
        const auto d = (double) y[n] - reference[n];
        error += d * d;
        power += reference[n] * reference[n];
    }

    return 10.0 * std::log10 (std::max (error, 1.0e-300) / power);
}

// Block sizes for a render: a fixed size, or (0) random sizes from 1 to 1000.
std::vector<int> blockPattern (int blockSize, int total, unsigned seed)
{
    std::vector<int> sizes;
    std::mt19937 random (seed);
    std::uniform_int_distribution<int> size (1, 1000);

    for (int done = 0; done < total;)
    {
        const auto n = std::min (total - done, blockSize > 0 ? blockSize : size (random));
        sizes.push_back (n);
        done += n;
    }

    return sizes;
}

// One input, kernels published before the render and at each of `swaps` (sample index, kernel).
struct Swap
{
    int at;
    const std::vector<double>* kernel;
};

std::vector<float> render (const std::vector<float>& x, const std::vector<double>& first, const std::vector<Swap>& swaps,
                           int blockSize, bool countAllocations = false)
{
    fancy::dsp::UniformConvolver convolver;
    convolver.prepare (partition, 1, 1, depth, 1);
    const fancy::dsp::UniformConvolver::Pair pair { 0, 0 };
    convolver.setRouting (0, &pair, 1);

    const auto publish = [&] (const std::vector<double>& h)
    {
        const auto slot = convolver.beginDesign();
        REQUIRE (slot >= 0);
        convolver.setKernel (slot, 0, h.data(), (int) h.size());
        convolver.publish (slot, 0);
    };

    publish (first);

    std::vector<float> y (x.size(), 0.0f);
    auto done = 0;
    size_t nextSwap = 0;

    for (const auto size : blockPattern (blockSize, (int) x.size(), 11))
    {
        // A swap lands exactly at its sample, whatever the block size.
        auto n = size;

        while (n > 0)
        {
            if (nextSwap < swaps.size() && swaps[nextSwap].at == done)
                publish (*swaps[nextSwap++].kernel);

            auto step = n;

            if (nextSwap < swaps.size())
                step = std::min (step, swaps[nextSwap].at - done);

            const float* in[] = { x.data() + done };
            float* out[] = { y.data() + done };

            if (countAllocations)
                fancy::test::beginAllocationCount();

            convolver.process (in, out, step);

            if (countAllocations)
                CHECK (fancy::test::endAllocationCount() == 0);

            done += step;
            n -= step;
        }
    }

    return y;
}
} // namespace

TEST_CASE ("UniformConvolver: matches direct convolution below -120 dB, the same bits at every block size", "[convolver][p6]")
{
    const auto x = noise (30 * partition, 1);
    const auto dense = decaying (depth * partition - 100, 2);
    const auto shortKernel = centredShort();

    for (const auto* h : { &dense, &shortKernel })
    {
        const auto reference = direct (x, *h);
        const auto whole = render (x, *h, {}, 8192);
        const auto db = errorDb (whole, reference, (size_t) partition);
        CAPTURE (h == &dense, db);
        CHECK (db < -120.0);

        for (const auto blockSize : { 1, 7, 128, 500, 512, 4096, 0 })
        {
            CAPTURE (blockSize);
            CHECK (render (x, *h, {}, blockSize) == whole);
        }
    }
}

TEST_CASE ("UniformConvolver: a kernel swap crossfades over one partition, the same bits at every block size", "[convolver][p6]")
{
    const auto x = noise (40 * partition, 3);
    const auto a = decaying (depth * partition - 1, 4);
    const auto b = centredShort();
    const auto c = decaying (3 * partition, 5);

    // Published at 5000 (taken at 5120) and at 12 * 512 exactly (taken at 13 * 512).
    const std::vector<Swap> swaps { { 5000, &b }, { 12 * partition, &c } };
    const auto whole = render (x, a, swaps, 8192);

    for (const auto blockSize : { 1, 7, 128, 512, 4096, 0 })
    {
        CAPTURE (blockSize);
        CHECK (render (x, a, swaps, blockSize) == whole);
    }

    const auto ya = direct (x, a), yb = direct (x, b), yc = direct (x, c);
    std::vector<double> reference (x.size());

    const auto fade = [] (double from, double to, int i)
    {
        const auto amount = ((double) i + 0.5) / (double) partition;
        return from + amount * (to - from);
    };

    for (int n = 0; n < (int) x.size(); ++n)
    {
        if (n < 10 * partition)
            reference[(size_t) n] = ya[(size_t) n];
        else if (n < 11 * partition)
            reference[(size_t) n] = fade (ya[(size_t) n], yb[(size_t) n], n - 10 * partition);
        else if (n < 13 * partition)
            reference[(size_t) n] = yb[(size_t) n];
        else if (n < 14 * partition)
            reference[(size_t) n] = fade (yb[(size_t) n], yc[(size_t) n], n - 13 * partition);
        else
            reference[(size_t) n] = yc[(size_t) n];
    }

    const auto db = errorDb (whole, reference, (size_t) partition);
    CAPTURE (db);
    CHECK (db < -120.0);
}

TEST_CASE ("UniformConvolver: process doesn't allocate, through kernel swaps", "[convolver][p6]")
{
    const auto x = noise (20 * partition, 6);
    const auto a = decaying (depth * partition - 1, 7);
    const auto b = centredShort();
    render (x, a, { { 3000, &b }, { 7000, &a } }, 128, true);
    render (x, a, { { 3000, &b } }, 0, true);
}

namespace
{
// Both crossovers fed the same: stereo with a key, crossovers changed at `changeAt`.
struct CrossoverRender
{
    std::vector<std::vector<double>> bands, keyBands; // (band * 2 + channel)
};

template <typename Crossover>
CrossoverRender renderCrossover (Crossover& crossover, int bandCount, const std::vector<double>& first,
                                 const std::vector<double>& second, int changeAt, int length, int blockSize,
                                 unsigned wanted = ~0u, bool withKey = true)
{
    crossover.prepare (48000.0);
    crossover.setBandCount (bandCount);
    crossover.setWantedBands (wanted);
    crossover.design (first.data(), bandCount);

    const auto left = noise (length, 21), right = noise (length, 22), keyLeft = noise (length, 23), keyRight = noise (length, 24);
    CrossoverRender result;
    result.bands.assign ((size_t) (2 * bandCount), std::vector<double> ((size_t) length, 0.0));
    result.keyBands = result.bands;

    std::vector<double> bands ((size_t) (2 * bandCount * blockSize)), keyBands (bands.size());

    for (int done = 0; done < length;)
    {
        if (done == changeAt)
            crossover.design (second.data(), bandCount);

        auto n = std::min (blockSize, length - done);

        if (done < changeAt)
            n = std::min (n, changeAt - done);

        crossover.process (left.data() + done, right.data() + done, keyLeft.data() + done, keyRight.data() + done,
                           bands.data(), withKey ? keyBands.data() : nullptr, blockSize, n);

        for (int b = 0; b < 2 * bandCount; ++b)
        {
            for (int i = 0; i < n; ++i)
            {
                result.bands[(size_t) b][(size_t) (done + i)] = bands[(size_t) (b * blockSize + i)];
                result.keyBands[(size_t) b][(size_t) (done + i)] = keyBands[(size_t) (b * blockSize + i)];
            }
        }

        done += n;
    }

    return result;
}

// The worst band's difference, relative to the input's power (0.5 / sqrt 3 rms).
double worstBandDb (const CrossoverRender& a, const CrossoverRender& b, int bandCount, unsigned wanted, bool key)
{
    const auto inputPower = 0.25 / 3.0;
    auto worst = -400.0;

    for (int band = 0; band < bandCount; ++band)
    {
        if (((wanted >> band) & 1u) == 0)
            continue;

        for (int channel = 0; channel < 2; ++channel)
        {
            const auto& x = (key ? a.keyBands : a.bands)[(size_t) (band * 2 + channel)];
            const auto& y = (key ? b.keyBands : b.bands)[(size_t) (band * 2 + channel)];
            auto error = 0.0;

            for (size_t n = 0; n < x.size(); ++n)
                error += (x[n] - y[n]) * (x[n] - y[n]);

            worst = std::max (worst, 10.0 * std::log10 (std::max (error / (double) x.size(), 1.0e-300) / inputPower));
        }
    }

    return worst;
}
} // namespace

TEST_CASE ("LinearCrossover2: at full length it matches LinearCrossover below -120 dB, through a design change", "[convolver][p6]")
{
    const auto blockSize = GENERATE (64, 512, 777);
    const std::vector<double> first { 120.0, 1200.0, 6000.0 }, second { 200.0, 2000.0, 8000.0 };
    constexpr int length = 24 * 512;

    // MultiComp: four bands, all wanted, the last by subtraction.
    {
        fancy::dsp::LinearCrossover before;
        fancy::dsp::LinearCrossover2 after;
        after.setScaledTransitions (false);
        const auto a = renderCrossover (before, 4, first, second, 6100, length, blockSize);
        const auto b = renderCrossover (after, 4, first, second, 6100, length, blockSize);
        REQUIRE (before.getLatencySamples() == after.getLatencySamples());
        const auto mainDb = worstBandDb (a, b, 4, ~0u, false), keyDb = worstBandDb (a, b, 4, ~0u, true);
        CAPTURE (blockSize, mainDb, keyDb);
        CHECK (mainDb < -120.0);
        CHECK (keyDb < -120.0);
    }

    // DS: three bands, only the middle one wanted; dual: four bands, 1 and 3 (the last convolved).
    for (const auto& [count, wanted] : { std::pair { 3, 1u << 1 }, std::pair { 4, (1u << 1) | (1u << 3) } })
    {
        fancy::dsp::LinearCrossover before;
        fancy::dsp::LinearCrossover2 after;
        after.setScaledTransitions (false);
        const auto a = renderCrossover (before, count, first, second, 6100, length, blockSize, wanted, false);
        const auto b = renderCrossover (after, count, first, second, 6100, length, blockSize, wanted, false);
        const auto db = worstBandDb (a, b, count, wanted, false);
        CAPTURE (blockSize, count, db);
        CHECK (db < -120.0);
    }
}

TEST_CASE ("LinearCrossover2: scaled transitions (MULTICOMP-S2) keep the latency, band 1 and a perfect sum", "[convolver][p6]")
{
    fancy::dsp::LinearCrossover2 scaled;
    scaled.prepare (48000.0);
    CHECK (scaled.lowPassLength (120.0) == 4095);
    CHECK (scaled.lowPassLength (1200.0) == 515);
    CHECK (scaled.lowPassLength (6000.0) == 105);

    const std::vector<double> crossovers { 120.0, 1200.0, 6000.0 };
    constexpr int length = 24 * 512, blockSize = 128;

    fancy::dsp::LinearCrossover before;
    const auto a = renderCrossover (before, 4, crossovers, crossovers, -1, length, blockSize);
    const auto b = renderCrossover (scaled, 4, crossovers, crossovers, -1, length, blockSize);
    CHECK (scaled.getLatencySamples() == before.getLatencySamples());

    // Band 1's low-pass is full length at 120 Hz either way.
    const auto bandOneDb = worstBandDb (a, b, 1, 1u, false);
    CAPTURE (bandOneDb);
    CHECK (bandOneDb < -120.0);

    // The bands add up to the input, delayed by the latency, once the filter is in.
    const auto left = noise (length, 21);
    const auto latency = scaled.getLatencySamples();
    auto worst = 0.0;

    for (int n = 1024; n < length; ++n)
    {
        auto sum = 0.0;

        for (int band = 0; band < 4; ++band)
            sum += b.bands[(size_t) (band * 2)][(size_t) n];

        worst = std::max (worst, std::abs (sum - (n >= latency ? (double) left[(size_t) (n - latency)] : 0.0)));
    }

    CAPTURE (worst);
    CHECK (worst < 1.0e-6);
}

TEST_CASE ("LinearCrossover2: on a mono bus the right channel's bands are left as they were", "[convolver][p6]")
{
    fancy::dsp::LinearCrossover2 crossover;
    crossover.prepare (48000.0);
    crossover.setBandCount (3);
    const double crossovers[] { 200.0, 3000.0 };
    crossover.design (crossovers, 3);

    constexpr int blockSize = 256;
    const auto left = noise (blockSize, 31);
    std::vector<double> bands ((size_t) (6 * blockSize), 7.0);

    fancy::test::beginAllocationCount();

    for (int i = 0; i < 20; ++i)
        crossover.process (left.data(), nullptr, nullptr, nullptr, bands.data(), nullptr, blockSize, blockSize, true);

    CHECK (fancy::test::endAllocationCount() == 0);

    for (int band = 0; band < 3; ++band)
        for (int i = 0; i < blockSize; ++i)
            CHECK (bands[(size_t) ((band * 2 + 1) * blockSize + i)] == 7.0);
}
