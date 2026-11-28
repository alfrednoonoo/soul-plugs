#pragma once

#include <fancy/dsp/ComplexFft.h>

#include <cmath>
#include <complex>
#include <numbers>
#include <vector>

namespace fancy::dsp
{

// A real-input FFT of size N, built on ComplexFft of size N / 2: the N reals are read as N / 2
// complex values (even samples real, odd imaginary), transformed, and split into the N / 2 + 1 bins
// of the real signal (the inverse packs them back first). About half a ComplexFft of size N.
// First used by Soul Harmony's pitch detector (docs/harmony.md, "As built").
//
// Scaling: both ways unscaled, whatever the engine: forward (inverse (X)) is N times X. prepare()
// measures the engine's inverse scaling and folds it into the packing. prepare() allocates;
// forward() and inverse() don't.
class RealFft
{
public:
    using Complex = juce::dsp::Complex<float>;

    // order >= 2.
    void prepare (int newOrder)
    {
        order = newOrder;
        size = 1 << order;
        half = size / 2;
        complexFft.prepare (order - 1);

        cosTable.resize ((size_t) half + 1);
        sinTable.resize ((size_t) half + 1);

        for (int k = 0; k <= half; ++k)
        {
            const auto angle = 2.0 * std::numbers::pi * (double) k / (double) size;
            cosTable[(size_t) k] = (float) std::cos (angle);
            sinTable[(size_t) k] = (float) std::sin (angle);
        }

        packed.assign ((size_t) half, {});
        spectrum.assign ((size_t) half, {});

        // The engine's inverse of a unit bin 0 is its scaling, at every output.
        packed[0] = { 1.0f, 0.0f };
        complexFft.perform (packed.data(), spectrum.data(), true);
        inverseGain = 1.0f / spectrum[0].real();
        packed[0] = {};
    }

    int getOrder() const noexcept { return order; }
    int getSize() const noexcept { return size; }

    // in: size reals. out: bins 0 to size / 2 (size / 2 + 1 values).
    void forward (const float* in, Complex* out) noexcept
    {
        complexFft.perform (reinterpret_cast<const Complex*> (in), spectrum.data(), false);

        // E[k] = (Z[k] + conj Z[M - k]) / 2, O[k] = (Z[k] - conj Z[M - k]) / 2i, X[k] = E[k] + W^k O[k].
        for (int k = 0; k <= half; ++k)
        {
            const auto z = spectrum[(size_t) (k == half ? 0 : k)];
            const auto w = std::conj (spectrum[(size_t) (k == 0 ? 0 : half - k)]);
            const auto er = 0.5f * (z.real() + w.real()), ei = 0.5f * (z.imag() + w.imag());
            const auto or_ = 0.5f * (z.imag() - w.imag()), oi = -0.5f * (z.real() - w.real());
            const auto c = cosTable[(size_t) k], s = -sinTable[(size_t) k];   // W^k = exp (-2 pi i k / N)
            out[(size_t) k] = { er + c * or_ - s * oi, ei + c * oi + s * or_ };
        }
    }

    // in: bins 0 to size / 2 of a Hermitian spectrum (bins 0 and size / 2 real). out: size reals.
    void inverse (const Complex* in, float* out) noexcept
    {
        // Z[k] = A[k] + i B[k], A = X[k] + X[k + M], B = (X[k] - X[k + M]) W^-k, X[k + M] = conj X[M - k].
        for (int k = 0; k < half; ++k)
        {
            const auto x = in[(size_t) k];
            const auto y = std::conj (in[(size_t) (half - k)]);
            const auto ar = x.real() + y.real(), ai = x.imag() + y.imag();
            const auto dr = x.real() - y.real(), di = x.imag() - y.imag();
            const auto c = cosTable[(size_t) k], s = sinTable[(size_t) k];   // W^-k = exp (2 pi i k / N)
            const auto br = c * dr - s * di, bi = c * di + s * dr;
            packed[(size_t) k] = { inverseGain * (ar - bi), inverseGain * (ai + br) };
        }

        complexFft.perform (packed.data(), reinterpret_cast<Complex*> (out), true);
    }

private:
    int order = 0, size = 1, half = 1;
    float inverseGain = 1.0f;
    ComplexFft complexFft;
    std::vector<float> cosTable, sinTable;
    std::vector<Complex> packed, spectrum;
};

} // namespace fancy::dsp
