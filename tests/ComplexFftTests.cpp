#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <fancy/dsp/ComplexFft.h>
#include <fancy/dsp/RealFft.h>
#include <fancy/dsp/SpectralMath.h>

#include "AllocationCount.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>
#include <random>
#include <vector>

// fancy::dsp::ComplexFft (docs/eq.md and docs/verb.md, "Ratios to Comp"): its own SSE FFT on
// Windows, juce::dsp::FFT (vDSP) on the Mac.

namespace
{
using Complex = juce::dsp::Complex<float>;

// A double-precision reference: recursive radix 2, unscaled both ways.
void referenceFft (std::vector<std::complex<double>>& x, bool inverse)
{
    const auto n = x.size();

    if (n < 2)
        return;

    std::vector<std::complex<double>> even (n / 2), odd (n / 2);

    for (size_t i = 0; i < n / 2; ++i)
    {
        even[i] = x[2 * i];
        odd[i] = x[2 * i + 1];
    }

    referenceFft (even, inverse);
    referenceFft (odd, inverse);

    const auto sign = inverse ? 1.0 : -1.0;

    for (size_t k = 0; k < n / 2; ++k)
    {
        const auto w = std::polar (1.0, sign * 2.0 * std::numbers::pi * (double) k / (double) n) * odd[k];
        x[k] = even[k] + w;
        x[k + n / 2] = even[k] - w;
    }
}

std::vector<Complex> randomSignal (int size, unsigned seed)
{
    std::mt19937 random (seed);
    std::uniform_real_distribution<float> value (-1.0f, 1.0f);
    std::vector<Complex> x ((size_t) size);

    for (auto& z : x)
        z = { value (random), value (random) };

    return x;
}
} // namespace

TEST_CASE ("ComplexFft: forward and inverse match a double-precision FFT at every size used", "[fft][w3]")
{
    const auto order = GENERATE (4, 6, 7, 8, 10, 11, 12, 13, 14);
    const auto inverse = GENERATE (false, true);
    const auto size = 1 << order;

    fancy::dsp::ComplexFft fft;
    fft.prepare (order);
    REQUIRE (fft.getSize() == size);

    const auto input = randomSignal (size, (unsigned) (order * 2 + (inverse ? 1 : 0)));
    std::vector<Complex> output ((size_t) size);
    fft.perform (input.data(), output.data(), inverse);

    std::vector<std::complex<double>> expected (input.begin(), input.end());
    referenceFft (expected, inverse);

    // The inverse's scaling is the engine's (1 or 1 / size): fitted, then the error measured.
    std::complex<double> dot {};
    auto energy = 0.0, largest = 0.0;

    for (size_t i = 0; i < expected.size(); ++i)
    {
        dot += std::complex<double> (output[i]) * std::conj (expected[i]);
        energy += std::norm (expected[i]);
        largest = std::max (largest, std::abs (expected[i]));
    }

    const auto scale = dot.real() / energy;
    CAPTURE (order, inverse, scale);

    if (! inverse)
        CHECK (std::abs (scale - 1.0) < 1.0e-5);
    else
        CHECK ((std::abs (scale - 1.0) < 1.0e-5 || std::abs (scale * (double) size - 1.0) < 1.0e-5));

    auto worst = 0.0;

    for (size_t i = 0; i < expected.size(); ++i)
        worst = std::max (worst, std::abs (std::complex<double> (output[i]) / scale - expected[i]));

    CAPTURE (worst, largest);
    CHECK (worst < 1.0e-5 * largest);

    // The own engine also works in place, with the same result.
    if (fancy::dsp::ComplexFft::ownEngine && order >= fancy::dsp::ComplexFft::minOwnOrder)
    {
        auto inPlace = input;
        fft.perform (inPlace.data(), inPlace.data(), inverse);
        CHECK (inPlace == output);
    }
}

TEST_CASE ("RealFft: forward and inverse match a double-precision FFT, unscaled both ways", "[fft][harmony]")
{
    // Harmony's detector uses orders 4 to 15 (docs/harmony.md); 7 is the own engine's first half size.
    const auto order = GENERATE (4, 5, 7, 10, 11, 12, 13, 15);
    const auto size = 1 << order;

    fancy::dsp::RealFft fft;
    fft.prepare (order);
    REQUIRE (fft.getSize() == size);

    std::mt19937 random ((unsigned) order);
    std::uniform_real_distribution<float> value (-1.0f, 1.0f);
    std::vector<float> input ((size_t) size);

    for (auto& x : input)
        x = value (random);

    std::vector<Complex> bins ((size_t) size / 2 + 1);
    fft.forward (input.data(), bins.data());

    std::vector<std::complex<double>> expected (input.begin(), input.end());
    referenceFft (expected, false);

    auto worst = 0.0, largest = 0.0;

    for (int k = 0; k <= size / 2; ++k)
    {
        worst = std::max (worst, std::abs (std::complex<double> (bins[(size_t) k]) - expected[(size_t) k]));
        largest = std::max (largest, std::abs (expected[(size_t) k]));
    }

    CAPTURE (order, worst, largest);
    CHECK (worst < 1.0e-5 * largest);

    // The inverse of the forward is size times the input.
    std::vector<float> back ((size_t) size);
    fft.inverse (bins.data(), back.data());
    auto backWorst = 0.0;

    for (int i = 0; i < size; ++i)
        backWorst = std::max (backWorst, std::abs ((double) back[(size_t) i] / (double) size - (double) input[(size_t) i]));

    CAPTURE (backWorst);
    CHECK (backWorst < 1.0e-5);

    // A power spectrum's inverse is the circular autocorrelation, as Harmony's NSDF reads it.
    for (auto& b : bins)
        b = { std::norm (b), 0.0f };

    fft.inverse (bins.data(), back.data());
    auto lagWorst = 0.0;

    for (int tau = 0; tau < size; tau += std::max (1, size / 64))
    {
        auto r = 0.0;

        for (int i = 0; i < size; ++i)
            r += (double) input[(size_t) i] * (double) input[(size_t) ((i + tau) % size)];

        lagWorst = std::max (lagWorst, std::abs ((double) back[(size_t) tau] / (double) size - r));
    }

    CAPTURE (lagWorst);
    CHECK (lagWorst < 1.0e-4 * (double) size);
}

TEST_CASE ("complex fft cpu measurement", "[.measure]")
{
    constexpr int runs = 5, repeats = 4000;

    for (const auto order : { 10, 12 })
    {
        const auto size = 1 << order;
        const auto input = randomSignal (size, 3);
        std::vector<Complex> output ((size_t) size);

        const auto time = [&] (auto& perform)
        {
            std::vector<double> values;

            for (int run = 0; run < runs; ++run)
            {
                const auto start = std::chrono::steady_clock::now();

                for (int i = 0; i < repeats; ++i)
                    perform();

                values.push_back (std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - start).count() / repeats);
            }

            std::sort (values.begin(), values.end());
            return values[runs / 2];
        };

        fancy::dsp::ComplexFft own;
        own.prepare (order);
        juce::dsp::FFT juceFft (order);

        auto ownPerform = [&] { own.perform (input.data(), output.data(), true); };
        auto jucePerform = [&] { juceFft.perform (input.data(), output.data(), true); };
        const auto ownMicros = time (ownPerform);
        const auto juceMicros = time (jucePerform);

        std::printf ("complex fft cpu (median of %d, %d points, inverse): ComplexFft %.2f us, juce::dsp::FFT %.2f us (%s)\n",
                     runs, size, ownMicros, juceMicros, fancy::dsp::ComplexFft::ownEngine ? "own SSE engine" : "JUCE's engine");
    }

    SUCCEED();
}

// Phase 6 step 4 (P6-CORE-3, docs/phase6-design/core.md sections 2.1, 2.2 and 5): the split-format
// transforms and the spectral helpers.

namespace
{
struct Split
{
    std::vector<float> re, im;

    explicit Split (size_t n = 0) : re (n), im (n) {}
};

Split toSplit (const std::vector<Complex>& x)
{
    Split s (x.size());

    for (size_t i = 0; i < x.size(); ++i)
    {
        s.re[i] = x[i].real();
        s.im[i] = x[i].imag();
    }

    return s;
}

std::vector<float> randomReals (int size, unsigned seed)
{
    std::mt19937 random (seed);
    std::uniform_real_distribution<float> value (-1.0f, 1.0f);
    std::vector<float> x ((size_t) size);

    for (auto& v : x)
        v = value (random);

    return x;
}

bool sameBits (const Split& a, const Split& b)
{
    return a.re == b.re && a.im == b.im;
}

#if JUCE_MAC || JUCE_IOS
constexpr bool onApple = true;
#else
constexpr bool onApple = false;
#endif
} // namespace

TEST_CASE ("ComplexFft: performSplit matches a double-precision FFT, unscaled both ways, at orders 0 to 16", "[fft][p6]")
{
    const auto order = GENERATE (range (0, 17));
    const auto inverse = GENERATE (false, true);
    const auto size = 1 << order;

    fancy::dsp::ComplexFft fft;
    fft.prepare (order);
    REQUIRE (fft.getSize() == size);

    const auto input = randomSignal (size, (unsigned) (100 + order * 2 + (inverse ? 1 : 0)));
    const auto in = toSplit (input);
    Split out ((size_t) size);
    fft.performSplit (in.re.data(), in.im.data(), out.re.data(), out.im.data(), inverse);

    std::vector<std::complex<double>> expected (input.begin(), input.end());
    referenceFft (expected, inverse);

    auto worst = 0.0, largest = 0.0;

    for (size_t i = 0; i < expected.size(); ++i)
    {
        worst = std::max (worst, std::abs (std::complex<double> (out.re[i], out.im[i]) - expected[i]));
        largest = std::max (largest, std::abs (expected[i]));
    }

    CAPTURE (order, inverse, worst, largest);
    CHECK (worst <= 1.0e-5 * largest);

    // In place gives the same result: to the bit on the own engine; on the Mac fft_zip against
    // fft_zop, within rounding.
    auto inPlace = in;
    fft.performSplit (inPlace.re.data(), inPlace.im.data(), inPlace.re.data(), inPlace.im.data(), inverse);

    if (! onApple)
    {
        CHECK (sameBits (inPlace, out));
    }
    else
    {
        auto apart = 0.0;

        for (size_t i = 0; i < (size_t) size; ++i)
            apart = std::max (apart, (double) std::abs (std::complex<float> (inPlace.re[i] - out.re[i], inPlace.im[i] - out.im[i])));

        CAPTURE (apart);
        CHECK (apart <= 1.0e-6 * largest);
    }
}

TEST_CASE ("ComplexFft: performSplit forward then inverse is size times the input, at orders 0 to 16", "[fft][p6]")
{
    const auto order = GENERATE (range (0, 17));
    const auto size = 1 << order;

    fancy::dsp::ComplexFft fft;
    fft.prepare (order);

    const auto in = toSplit (randomSignal (size, (unsigned) (200 + order)));
    Split spectrum ((size_t) size), back ((size_t) size);
    fft.performSplit (in.re.data(), in.im.data(), spectrum.re.data(), spectrum.im.data(), false);
    fft.performSplit (spectrum.re.data(), spectrum.im.data(), back.re.data(), back.im.data(), true);

    auto error = 0.0, energy = 0.0;

    for (size_t i = 0; i < (size_t) size; ++i)
    {
        const auto dr = (double) back.re[i] / (double) size - (double) in.re[i];
        const auto di = (double) back.im[i] / (double) size - (double) in.im[i];
        error += dr * dr + di * di;
        energy += (double) in.re[i] * (double) in.re[i] + (double) in.im[i] * (double) in.im[i];
    }

    const auto relative = std::sqrt (error / energy);
    CAPTURE (order, relative);
    CHECK (relative <= 1.0e-6);
}

TEST_CASE ("ComplexFft: performSplit equals perform, to the bit on the own engine", "[fft][p6]")
{
    const auto order = GENERATE (range (2, 17));
    const auto inverse = GENERATE (false, true);
    const auto size = 1 << order;

    fancy::dsp::ComplexFft fft;
    fft.prepare (order);

    const auto input = randomSignal (size, (unsigned) (300 + order * 2 + (inverse ? 1 : 0)));
    std::vector<Complex> interleaved ((size_t) size);
    fft.perform (input.data(), interleaved.data(), inverse);
    const auto viaPerform = toSplit (interleaved);

    const auto in = toSplit (input);
    Split viaSplit ((size_t) size);
    fft.performSplit (in.re.data(), in.im.data(), viaSplit.re.data(), viaSplit.im.data(), inverse);

    CAPTURE (order, inverse);

    if (fancy::dsp::ComplexFft::ownEngine && order >= fancy::dsp::ComplexFft::minOwnOrder)
    {
        CHECK (sameBits (viaSplit, viaPerform));
        return;
    }

    // Elsewhere perform() is JUCE's engine, whose inverse may be scaled by 1 / size: fitted, and
    // it must be 1 or size.
    auto dot = 0.0, power = 0.0;

    for (size_t i = 0; i < (size_t) size; ++i)
    {
        dot += (double) viaSplit.re[i] * (double) viaPerform.re[i] + (double) viaSplit.im[i] * (double) viaPerform.im[i];
        power += (double) viaPerform.re[i] * (double) viaPerform.re[i] + (double) viaPerform.im[i] * (double) viaPerform.im[i];
    }

    const auto fitted = dot / power;
    const auto scale = std::abs (fitted - 1.0) < std::abs (fitted - (double) size) ? 1.0 : (double) size;
    CAPTURE (fitted);
    CHECK (std::abs (fitted / scale - 1.0) < 1.0e-5);

    auto worst = 0.0, largest = 0.0;

    for (size_t i = 0; i < (size_t) size; ++i)
    {
        const std::complex<double> a (viaSplit.re[i], viaSplit.im[i]);
        const std::complex<double> b ((double) viaPerform.re[i] * scale, (double) viaPerform.im[i] * scale);
        worst = std::max (worst, std::abs (a - b));
        largest = std::max (largest, std::abs (a));
    }

    CAPTURE (scale, worst, largest);
    CHECK (worst <= 1.0e-6 * largest);
}

TEST_CASE ("RealFft: forwardSplit and inverseSplit match a double-precision FFT, unscaled both ways, at orders 2 to 16", "[fft][p6]")
{
    const auto order = GENERATE (range (2, 17));
    const auto size = 1 << order;
    const auto half = size / 2;

    fancy::dsp::RealFft fft;
    fft.prepare (order);

    const auto input = randomReals (size, (unsigned) (400 + order));
    Split bins ((size_t) half + 1);
    fft.forwardSplit (input.data(), bins.re.data(), bins.im.data());

    std::vector<std::complex<double>> expected (input.begin(), input.end());
    referenceFft (expected, false);

    auto worst = 0.0, largest = 0.0;

    for (int k = 0; k <= half; ++k)
    {
        worst = std::max (worst, std::abs (std::complex<double> (bins.re[(size_t) k], bins.im[(size_t) k]) - expected[(size_t) k]));
        largest = std::max (largest, std::abs (expected[(size_t) k]));
    }

    CAPTURE (order, worst, largest);
    CHECK (worst <= 1.0e-5 * largest);
    CHECK (bins.im[0] == 0.0f);
    CHECK (bins.im[(size_t) half] == 0.0f);

    // The inverse of the forward is size times the input; it never reads im[0] or im[size / 2].
    bins.im[0] = 123.0f;
    bins.im[(size_t) half] = -45.0f;
    std::vector<float> back ((size_t) size);
    fft.inverseSplit (bins.re.data(), bins.im.data(), back.data());

    auto error = 0.0, energy = 0.0, backWorst = 0.0;

    for (int i = 0; i < size; ++i)
    {
        const auto d = (double) back[(size_t) i] / (double) size - (double) input[(size_t) i];
        error += d * d;
        energy += (double) input[(size_t) i] * (double) input[(size_t) i];
        backWorst = std::max (backWorst, std::abs (d));
    }

    const auto relative = std::sqrt (error / energy);
    CAPTURE (relative, backWorst);
    CHECK (relative <= 1.0e-6);
    CHECK (backWorst <= 1.0e-5);
}

TEST_CASE ("ComplexFft and RealFft: the split paths don't allocate", "[fft][p6]")
{
    constexpr int order = 16, size = 1 << order;

    fancy::dsp::ComplexFft complexFft;
    complexFft.prepare (order);
    fancy::dsp::RealFft realFft;
    realFft.prepare (order);

    const auto in = toSplit (randomSignal (size, 500));
    const auto reals = randomReals (size, 501);
    Split out ((size_t) size), bins ((size_t) size / 2 + 1);
    std::vector<float> back ((size_t) size);

    fancy::test::beginAllocationCount();
    complexFft.performSplit (in.re.data(), in.im.data(), out.re.data(), out.im.data(), false);
    complexFft.performSplit (out.re.data(), out.im.data(), out.re.data(), out.im.data(), true);
    realFft.forwardSplit (reals.data(), bins.re.data(), bins.im.data());
    realFft.inverseSplit (bins.re.data(), bins.im.data(), back.data());
    CHECK (fancy::test::endAllocationCount() == 0);
}

TEST_CASE ("SpectralMath: products match a double reference and don't depend on where a range is cut", "[fft][p6]")
{
    namespace sm = fancy::dsp::spectral;

    const auto bins = GENERATE (1, 3, 4, 5, 129, 513, 1031);
    constexpr int partitions = 8;
    std::mt19937 random ((unsigned) bins);
    std::uniform_real_distribution<float> value (-1.0f, 1.0f);

    const auto randomSplit = [&]
    {
        Split s ((size_t) bins);

        for (int k = 0; k < bins; ++k)
        {
            s.re[(size_t) k] = value (random);
            s.im[(size_t) k] = value (random);
        }

        return s;
    };

    std::vector<Split> x, h;

    for (int p = 0; p < partitions; ++p)
    {
        x.push_back (randomSplit());
        h.push_back (randomSplit());
    }

    // Oldest first, one call per partition over every bin.
    Split whole ((size_t) bins);

    for (int p = 0; p < partitions; ++p)
        sm::multiplyAccumulate (x[(size_t) p].re.data(), x[(size_t) p].im.data(), h[(size_t) p].re.data(), h[(size_t) p].im.data(),
                                whole.re.data(), whole.im.data(), bins);

    // Against a double reference summed in the same order.
    auto worst = 0.0;

    for (int k = 0; k < bins; ++k)
    {
        std::complex<double> acc {};

        for (int p = 0; p < partitions; ++p)
            acc += std::complex<double> (x[(size_t) p].re[(size_t) k], x[(size_t) p].im[(size_t) k])
                 * std::complex<double> (h[(size_t) p].re[(size_t) k], h[(size_t) p].im[(size_t) k]);

        worst = std::max (worst, std::abs (std::complex<double> (whole.re[(size_t) k], whole.im[(size_t) k]) - acc));
    }

    CAPTURE (bins, worst);
    CHECK (worst <= 1.0e-5);

    // The same partitions with each call over a random piece of the bins: the same bits.
    Split pieces ((size_t) bins);
    std::uniform_int_distribution<int> length (1, 7);

    for (int p = 0; p < partitions; ++p)
    {
        for (int k = 0; k < bins;)
        {
            const auto n = std::min (length (random), bins - k);
            sm::multiplyAccumulate (x[(size_t) p].re.data() + k, x[(size_t) p].im.data() + k,
                                    h[(size_t) p].re.data() + k, h[(size_t) p].im.data() + k,
                                    pieces.re.data() + k, pieces.im.data() + k, n);
            k += n;
        }
    }

    CHECK (sameBits (pieces, whole));

    // multiply, scale and add: the same rule.
    Split product ((size_t) bins), productPieces ((size_t) bins);
    sm::multiply (x[0].re.data(), x[0].im.data(), h[0].re.data(), h[0].im.data(), product.re.data(), product.im.data(), bins);
    sm::scale (product.re.data(), 0.37f, bins);
    sm::add (x[1].im.data(), product.im.data(), bins);

    for (int k = 0; k < bins;)
    {
        const auto n = std::min (length (random), bins - k);
        sm::multiply (x[0].re.data() + k, x[0].im.data() + k, h[0].re.data() + k, h[0].im.data() + k,
                      productPieces.re.data() + k, productPieces.im.data() + k, n);
        sm::scale (productPieces.re.data() + k, 0.37f, n);
        sm::add (x[1].im.data() + k, productPieces.im.data() + k, n);
        k += n;
    }

    CHECK (sameBits (productPieces, product));

    for (int k = 0; k < bins; ++k)
    {
        const auto xr = x[0].re[(size_t) k], xi = x[0].im[(size_t) k], hr = h[0].re[(size_t) k], hi = h[0].im[(size_t) k];
        CHECK (product.re[(size_t) k] == (xr * hr - xi * hi) * 0.37f);
        CHECK (product.im[(size_t) k] == (xr * hi + xi * hr) + x[1].im[(size_t) k]);
    }
}
