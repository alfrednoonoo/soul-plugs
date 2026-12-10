#pragma once

// vDSP's split-format FFTs for ComplexFft and RealFft on the Mac (Phase 6 step 4), behind plain
// functions: <Accelerate/Accelerate.h> declares a global `pi`, among others, which clashes with
// the plugins' own, so only fancy-core/src/VdspBridge.cpp includes it.
namespace fancy::dsp::vdsp
{
void* createSetup (int log2n);
void destroySetup (void* setup) noexcept;

// Unscaled both ways; the output may be the input.
void complexSplit (void* setup, const float* inRe, const float* inIm, float* outRe, float* outIm, int log2n, bool inverse) noexcept;

// As RealFft::forwardSplit: bins 0 to N / 2 in re and im (N / 2 + 1 each), unscaled.
void realForward (void* setup, const float* in, float* re, float* im, int log2n) noexcept;

// As RealFft::inverseSplit, with two N / 2 scratch arrays: N times the signal.
void realInverse (void* setup, const float* re, const float* im, float* scratchRe, float* scratchIm, float* out, int log2n) noexcept;

struct SetupDeleter
{
    void operator() (void* setup) const noexcept { destroySetup (setup); }
};
} // namespace fancy::dsp::vdsp
