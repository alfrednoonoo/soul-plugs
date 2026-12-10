#if defined (__APPLE__)

#include <fancy/dsp/VdspBridge.h>

#include <Accelerate/Accelerate.h>

#include <cstring>

namespace fancy::dsp::vdsp
{

void* createSetup (int log2n)
{
    return vDSP_create_fftsetup ((vDSP_Length) log2n, kFFTRadix2);
}

void destroySetup (void* setup) noexcept
{
    if (setup != nullptr)
        vDSP_destroy_fftsetup (static_cast<FFTSetup> (setup));
}

void complexSplit (void* setup, const float* inRe, const float* inIm, float* outRe, float* outIm, int log2n, bool inverse) noexcept
{
    DSPSplitComplex out { outRe, outIm };
    const auto direction = inverse ? kFFTDirection_Inverse : kFFTDirection_Forward;

    if (inRe == outRe && inIm == outIm)
    {
        vDSP_fft_zip (static_cast<FFTSetup> (setup), &out, 1, (vDSP_Length) log2n, direction);
    }
    else
    {
        DSPSplitComplex in { const_cast<float*> (inRe), const_cast<float*> (inIm) };
        vDSP_fft_zop (static_cast<FFTSetup> (setup), &in, 1, &out, 1, (vDSP_Length) log2n, direction);
    }
}

void realForward (void* setup, const float* in, float* re, float* im, int log2n) noexcept
{
    // fft_zrip gives twice the transform, with bin N / 2's real part in im[0].
    const auto half = 1 << (log2n - 1);
    DSPSplitComplex z { re, im };
    vDSP_ctoz (reinterpret_cast<const DSPComplex*> (in), 2, &z, 1, (vDSP_Length) half);
    vDSP_fft_zrip (static_cast<FFTSetup> (setup), &z, 1, (vDSP_Length) log2n, kFFTDirection_Forward);
    re[half] = im[0];
    im[0] = 0.0f;
    im[half] = 0.0f;
    const auto halfGain = 0.5f;
    vDSP_vsmul (re, 1, &halfGain, re, 1, (vDSP_Length) half + 1);
    vDSP_vsmul (im, 1, &halfGain, im, 1, (vDSP_Length) half);
}

void realInverse (void* setup, const float* re, const float* im, float* scratchRe, float* scratchIm, float* out, int log2n) noexcept
{
    // fft_zrip takes bin N / 2's real part in im[0], and gives N times the signal.
    const auto half = 1 << (log2n - 1);
    std::memcpy (scratchRe, re, sizeof (float) * (size_t) half);
    std::memcpy (scratchIm, im, sizeof (float) * (size_t) half);
    scratchIm[0] = re[half];
    DSPSplitComplex z { scratchRe, scratchIm };
    vDSP_fft_zrip (static_cast<FFTSetup> (setup), &z, 1, (vDSP_Length) log2n, kFFTDirection_Inverse);
    vDSP_ztoc (&z, 1, reinterpret_cast<DSPComplex*> (out), 2, (vDSP_Length) half);
}

} // namespace fancy::dsp::vdsp

#endif
