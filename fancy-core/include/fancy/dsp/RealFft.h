#pragma once

#include <fancy/dsp/ComplexFft.h>

#include <cmath>
#include <complex>
#include <cstring>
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
//
// forwardSplit() and inverseSplit() (Phase 6 step 4, docs/phase6-design/core.md section 2.1) take
// and give bins 0 to N / 2 as separate real and imaginary arrays, also unscaled both ways. On the
// Mac they're vDSP's fft_zrip, whose native layout is split; elsewhere ComplexFft::performSplit()
// of size N / 2 with the packing step in SSE. forward() and inverse() are left exactly as they
// were, for Harmony's saved projects.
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

        splitRe.assign ((size_t) half + 1, 0.0f);
        splitIm.assign ((size_t) half + 1, 0.0f);

       #if JUCE_MAC || JUCE_IOS
        vdspSetup.reset (vDSP_create_fftsetup ((vDSP_Length) order, kFFTRadix2));
       #else
        splitRe2.assign ((size_t) half, 0.0f);
        splitIm2.assign ((size_t) half, 0.0f);
       #endif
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

    // in: size reals. re, im: bins 0 to size / 2 (size / 2 + 1 values each); im[0] and
    // im[size / 2] are 0.
    void forwardSplit (const float* in, float* re, float* im) noexcept
    {
       #if JUCE_MAC || JUCE_IOS
        // fft_zrip gives twice the transform, with bin size / 2's real part in im[0].
        DSPSplitComplex z { re, im };
        vDSP_ctoz (reinterpret_cast<const DSPComplex*> (in), 2, &z, 1, (vDSP_Length) half);
        vDSP_fft_zrip (vdspSetup.get(), &z, 1, (vDSP_Length) order, kFFTDirection_Forward);
        re[half] = im[0];
        im[0] = 0.0f;
        im[half] = 0.0f;
        const auto halfGain = 0.5f;
        vDSP_vsmul (re, 1, &halfGain, re, 1, (vDSP_Length) half + 1);
        vDSP_vsmul (im, 1, &halfGain, im, 1, (vDSP_Length) half);
       #else
        auto* zr = splitRe2.data();
        auto* zi = splitIm2.data();
        deinterleave (in, zr, zi);
        complexFft.performSplit (zr, zi, zr, zi, false);

        // E[k] = (Z[k] + conj Z[M - k]) / 2, O[k] = (Z[k] - conj Z[M - k]) / 2i, X[k] = E[k] + W^k O[k],
        // as forward(); bins 0 and M from Z[0] alone.
        re[0] = zr[0] + zi[0];
        im[0] = 0.0f;
        re[half] = zr[0] - zi[0];
        im[half] = 0.0f;

        int k = 1;

       #if FANCY_COMPLEX_FFT_SSE
        const auto halfLane = _mm_set1_ps (0.5f);

        for (; k + 4 <= half; k += 4)
        {
            const auto azr = _mm_loadu_ps (zr + k), azi = _mm_loadu_ps (zi + k);
            // conj Z[M - k] for k to k + 3: Z[M - k - 3] to Z[M - k], reversed.
            const auto bzr = _mm_shuffle_ps (_mm_loadu_ps (zr + half - k - 3), _mm_loadu_ps (zr + half - k - 3), _MM_SHUFFLE (0, 1, 2, 3));
            const auto bzi = _mm_shuffle_ps (_mm_loadu_ps (zi + half - k - 3), _mm_loadu_ps (zi + half - k - 3), _MM_SHUFFLE (0, 1, 2, 3));
            const auto wr = bzr, wi = _mm_sub_ps (_mm_setzero_ps(), bzi);

            const auto er = _mm_mul_ps (halfLane, _mm_add_ps (azr, wr));
            const auto ei = _mm_mul_ps (halfLane, _mm_add_ps (azi, wi));
            const auto orr = _mm_mul_ps (halfLane, _mm_sub_ps (azi, wi));
            const auto oi = _mm_sub_ps (_mm_setzero_ps(), _mm_mul_ps (halfLane, _mm_sub_ps (azr, wr)));
            const auto c = _mm_loadu_ps (cosTable.data() + k);
            const auto sn = _mm_sub_ps (_mm_setzero_ps(), _mm_loadu_ps (sinTable.data() + k));

            _mm_storeu_ps (re + k, _mm_sub_ps (_mm_add_ps (er, _mm_mul_ps (c, orr)), _mm_mul_ps (sn, oi)));
            _mm_storeu_ps (im + k, _mm_add_ps (_mm_add_ps (ei, _mm_mul_ps (c, oi)), _mm_mul_ps (sn, orr)));
        }
       #endif

        for (; k < half; ++k)
        {
            const auto azr = zr[k], azi = zi[k];
            const auto wr = zr[half - k], wi = -zi[half - k];
            const auto er = 0.5f * (azr + wr), ei = 0.5f * (azi + wi);
            const auto orr = 0.5f * (azi - wi), oi = -(0.5f * (azr - wr));
            const auto c = cosTable[(size_t) k], sn = -sinTable[(size_t) k];
            re[k] = er + c * orr - sn * oi;
            im[k] = ei + c * oi + sn * orr;
        }
       #endif
    }

    // re, im: bins 0 to size / 2 of a Hermitian spectrum (im[0] and im[size / 2] are read as 0).
    // out: size reals.
    void inverseSplit (const float* re, const float* im, float* out) noexcept
    {
       #if JUCE_MAC || JUCE_IOS
        // fft_zrip takes bin size / 2's real part in im[0], and gives size times the signal.
        std::memcpy (splitRe.data(), re, sizeof (float) * (size_t) half);
        std::memcpy (splitIm.data(), im, sizeof (float) * (size_t) half);
        splitIm[0] = re[half];
        DSPSplitComplex z { splitRe.data(), splitIm.data() };
        vDSP_fft_zrip (vdspSetup.get(), &z, 1, (vDSP_Length) order, kFFTDirection_Inverse);
        vDSP_ztoc (&z, 1, reinterpret_cast<DSPComplex*> (out), 2, (vDSP_Length) half);
       #else
        // Z[k] = A[k] + i B[k], A = X[k] + X[k + M], B = (X[k] - X[k + M]) W^-k, X[k + M] = conj X[M - k],
        // as inverse(); the half-size inverse of Z is then size times the signal.
        auto* pr = splitRe2.data();
        auto* pi = splitIm2.data();

        {
            // Bin 0: X[M] is real, and so is X[0] here.
            const auto x0 = re[0], xm = re[half];
            pr[0] = x0 + xm;
            pi[0] = x0 - xm;
        }

        int k = 1;

       #if FANCY_COMPLEX_FFT_SSE
        for (; k + 4 <= half; k += 4)
        {
            const auto xr = _mm_loadu_ps (re + k), xi = _mm_loadu_ps (im + k);
            const auto yr = _mm_shuffle_ps (_mm_loadu_ps (re + half - k - 3), _mm_loadu_ps (re + half - k - 3), _MM_SHUFFLE (0, 1, 2, 3));
            const auto yi = _mm_sub_ps (_mm_setzero_ps(),
                                        _mm_shuffle_ps (_mm_loadu_ps (im + half - k - 3), _mm_loadu_ps (im + half - k - 3), _MM_SHUFFLE (0, 1, 2, 3)));
            const auto ar = _mm_add_ps (xr, yr), ai = _mm_add_ps (xi, yi);
            const auto dr = _mm_sub_ps (xr, yr), di = _mm_sub_ps (xi, yi);
            const auto c = _mm_loadu_ps (cosTable.data() + k), sn = _mm_loadu_ps (sinTable.data() + k);
            const auto br = _mm_sub_ps (_mm_mul_ps (c, dr), _mm_mul_ps (sn, di));
            const auto bi = _mm_add_ps (_mm_mul_ps (c, di), _mm_mul_ps (sn, dr));
            _mm_storeu_ps (pr + k, _mm_sub_ps (ar, bi));
            _mm_storeu_ps (pi + k, _mm_add_ps (ai, br));
        }
       #endif

        for (; k < half; ++k)
        {
            const auto xr = re[k], xi = im[k];
            const auto yr = re[half - k], yi = -im[half - k];
            const auto ar = xr + yr, ai = xi + yi;
            const auto dr = xr - yr, di = xi - yi;
            const auto c = cosTable[(size_t) k], sn = sinTable[(size_t) k];
            const auto br = c * dr - sn * di, bi = c * di + sn * dr;
            pr[k] = ar - bi;
            pi[k] = ai + br;
        }

        complexFft.performSplit (pr, pi, pr, pi, true);
        interleave (out, pr, pi);
       #endif
    }

private:
   #if ! (JUCE_MAC || JUCE_IOS)
    void deinterleave (const float* in, float* zr, float* zi) const noexcept
    {
        int i = 0;

       #if FANCY_COMPLEX_FFT_SSE
        for (; i + 4 <= half; i += 4)
        {
            const auto lo = _mm_loadu_ps (in + 2 * i);
            const auto hi = _mm_loadu_ps (in + 2 * i + 4);
            _mm_storeu_ps (zr + i, _mm_shuffle_ps (lo, hi, _MM_SHUFFLE (2, 0, 2, 0)));
            _mm_storeu_ps (zi + i, _mm_shuffle_ps (lo, hi, _MM_SHUFFLE (3, 1, 3, 1)));
        }
       #endif

        for (; i < half; ++i)
        {
            zr[i] = in[2 * i];
            zi[i] = in[2 * i + 1];
        }
    }

    void interleave (float* out, const float* zr, const float* zi) const noexcept
    {
        int i = 0;

       #if FANCY_COMPLEX_FFT_SSE
        for (; i + 4 <= half; i += 4)
        {
            const auto r = _mm_loadu_ps (zr + i);
            const auto m = _mm_loadu_ps (zi + i);
            _mm_storeu_ps (out + 2 * i, _mm_unpacklo_ps (r, m));
            _mm_storeu_ps (out + 2 * i + 4, _mm_unpackhi_ps (r, m));
        }
       #endif

        for (; i < half; ++i)
        {
            out[2 * i] = zr[i];
            out[2 * i + 1] = zi[i];
        }
    }
   #endif

    int order = 0, size = 1, half = 1;
    float inverseGain = 1.0f;
    ComplexFft complexFft;
    std::vector<float> cosTable, sinTable;
    std::vector<Complex> packed, spectrum;

    // The split paths' scratch: the Mac's inverse input; elsewhere the half-size transform's.
    std::vector<float> splitRe, splitIm, splitRe2, splitIm2;

   #if JUCE_MAC || JUCE_IOS
    struct SetupDeleter
    {
        void operator() (OpaqueFFTSetup* setup) const noexcept { vDSP_destroy_fftsetup (setup); }
    };

    std::unique_ptr<OpaqueFFTSetup, SetupDeleter> vdspSetup;
   #endif
};

} // namespace fancy::dsp
