#pragma once

#include <cstddef>

#if ! (defined (__APPLE__)) && (defined (_M_X64) || defined (__SSE2__))
 #define FANCY_SPECTRAL_MATH_SSE 1
 #include <xmmintrin.h>
#else
 #define FANCY_SPECTRAL_MATH_SSE 0
#endif

namespace fancy::dsp::spectral
{

// Split-complex spectrum helpers for the shared convolution path (Phase 6 step 4, P6-CORE-3,
// docs/phase6-design/core.md section 2.2): real and imaginary parts in separate arrays, as
// ComplexFft::performSplit() and RealFft::forwardSplit() give them.
//
// The summation order is part of the contract. Each bin's product is formed as
// re = xr * hr - xi * hi, im = xr * hi + xi * hr, and added to its accumulator once per call, so
// partitions summed oldest-first, one call each, give the same bits however the calls are spread
// over time (MULTICOMP-7's distributed sums). SIMD lanes run across bins, never across partitions,
// and the SSE lanes and the scalar tail compute the same expression, so the result doesn't depend
// on where a range starts or ends. Multiplies and adds are never fused: MSVC doesn't, and the
// project builds clang with -ffp-contract=off (CMakeLists.txt).

// acc += x * h, bin by bin.
inline void multiplyAccumulate (const float* xRe, const float* xIm, const float* hRe, const float* hIm,
                                float* accRe, float* accIm, int bins) noexcept
{
    int k = 0;

   #if FANCY_SPECTRAL_MATH_SSE
    for (; k + 4 <= bins; k += 4)
    {
        const auto xr = _mm_loadu_ps (xRe + k), xi = _mm_loadu_ps (xIm + k);
        const auto hr = _mm_loadu_ps (hRe + k), hi = _mm_loadu_ps (hIm + k);
        const auto pr = _mm_sub_ps (_mm_mul_ps (xr, hr), _mm_mul_ps (xi, hi));
        const auto pi = _mm_add_ps (_mm_mul_ps (xr, hi), _mm_mul_ps (xi, hr));
        _mm_storeu_ps (accRe + k, _mm_add_ps (_mm_loadu_ps (accRe + k), pr));
        _mm_storeu_ps (accIm + k, _mm_add_ps (_mm_loadu_ps (accIm + k), pi));
    }
   #endif

    for (; k < bins; ++k)
    {
        const auto xr = xRe[k], xi = xIm[k], hr = hRe[k], hi = hIm[k];
        const auto pr = xr * hr - xi * hi;
        const auto pi = xr * hi + xi * hr;
        accRe[k] = accRe[k] + pr;
        accIm[k] = accIm[k] + pi;
    }
}

// out = x * h, bin by bin. out may be x or h.
inline void multiply (const float* xRe, const float* xIm, const float* hRe, const float* hIm,
                      float* outRe, float* outIm, int bins) noexcept
{
    int k = 0;

   #if FANCY_SPECTRAL_MATH_SSE
    for (; k + 4 <= bins; k += 4)
    {
        const auto xr = _mm_loadu_ps (xRe + k), xi = _mm_loadu_ps (xIm + k);
        const auto hr = _mm_loadu_ps (hRe + k), hi = _mm_loadu_ps (hIm + k);
        _mm_storeu_ps (outRe + k, _mm_sub_ps (_mm_mul_ps (xr, hr), _mm_mul_ps (xi, hi)));
        _mm_storeu_ps (outIm + k, _mm_add_ps (_mm_mul_ps (xr, hi), _mm_mul_ps (xi, hr)));
    }
   #endif

    for (; k < bins; ++k)
    {
        const auto xr = xRe[k], xi = xIm[k], hr = hRe[k], hi = hIm[k];
        outRe[k] = xr * hr - xi * hi;
        outIm[k] = xr * hi + xi * hr;
    }
}

// data *= gain, value by value (one array: call it for each part).
inline void scale (float* data, float gain, int count) noexcept
{
    int k = 0;

   #if FANCY_SPECTRAL_MATH_SSE
    const auto g = _mm_set1_ps (gain);

    for (; k + 4 <= count; k += 4)
        _mm_storeu_ps (data + k, _mm_mul_ps (_mm_loadu_ps (data + k), g));
   #endif

    for (; k < count; ++k)
        data[k] = data[k] * gain;
}

// acc += x, value by value (one array: call it for each part).
inline void add (const float* x, float* acc, int count) noexcept
{
    int k = 0;

   #if FANCY_SPECTRAL_MATH_SSE
    for (; k + 4 <= count; k += 4)
        _mm_storeu_ps (acc + k, _mm_add_ps (_mm_loadu_ps (acc + k), _mm_loadu_ps (x + k)));
   #endif

    for (; k < count; ++k)
        acc[k] = acc[k] + x[k];
}

} // namespace fancy::dsp::spectral
