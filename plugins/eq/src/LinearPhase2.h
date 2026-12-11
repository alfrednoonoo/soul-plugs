#pragma once

#include "EqFilters.h"

#include <fancy/dsp/UniformConvolver.h>

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>

namespace eq
{

// LinearPhase's API on the shared UniformConvolver (Phase 6 step 4, P6-EQ-5,
// docs/phase6-design/core.md section 2.3), for EQ's DSP revision 1; LinearPhase stays as it was
// for saved projects. The same lengths, latency, window and design (the code is LinearPhase's),
// run on RealFft's split transforms with the convolver's distributed sums (decision D3). The four
// routings become (input, kernel) pairs per slot, so a crossfade between two routings works as
// before:
//   same       L = L * h,              R = R * h
//   leftRight  L = L * hL,             R = R * hR
//   midSide    L = L * a + R * b,      R = L * b + R * a,   a = (hM + hS) / 2, b = (hM - hS) / 2
//   matrix     L = L * hLL + R * hRL,  R = L * hLR + R * hRR
class LinearPhase2
{
public:
    // Phase 6 round 2 (EQ-6): 32768 and 65536 appended to 2048-16384, at the same 16 partitions.
    static constexpr int numLengths = 6;
    static constexpr int numPartitions = 16;

    void prepare (double sampleRate);

    void setLength (int lengthIndex) noexcept;
    void clear() noexcept;

    // hann: EQ's revision 2 windows the impulse with Hann (round 2, EQ-6); before, Blackman.
    void design (const std::array<BandSpec, maxBands>& bands, int lengthIndex, bool stereoBus = true, bool hann = false) noexcept;
    void process (float* const* channels, int numChannels, int numSamples) noexcept;

    bool hasFilter() const noexcept { return convolver.hasKernels(); }
    int getLatencySamples (int lengthIndex) const noexcept { return firLength (lengthIndex) / 2 + partitionSize (lengthIndex); }

    // As LinearPhase's (P6-EQ-4).
    enum Path { pathLeft, pathRight, pathMid, pathSide, numPaths };
    static constexpr int curvePoints = 128;
    static double curveHz (int point) noexcept { return 20.0 * std::pow (1000.0, (double) point / (double) (curvePoints - 1)); }
    float getCorrectionDb (int path, int point) const noexcept { return correction[(size_t) path][(size_t) point].load (std::memory_order_relaxed); }
    int getMaxLatencySamples() const noexcept { return getLatencySamples (numLengths - 1); }

private:
    enum class Routing { same, leftRight, midSide, matrix };
    static constexpr int maxFirs = 4;

    int firLength (int lengthIndex) const noexcept { return baseLength << lengthIndex; }
    int partitionSize (int lengthIndex) const noexcept { return firLength (lengthIndex) / numPartitions; }

    double rate = 48000.0;
    int baseLength = 2048;

    fancy::dsp::UniformConvolver convolver;
    std::array<std::unique_ptr<juce::dsp::FFT>, numLengths> designFfts;
    std::vector<float> designSpectrum, designImpulse;
    std::array<std::vector<float>, maxFirs> designGains;
    std::array<std::vector<double>, maxFirs> impulses;
    std::vector<double> combined;

    std::array<std::array<std::atomic<float>, curvePoints>, numPaths> correction {};
};

} // namespace eq
