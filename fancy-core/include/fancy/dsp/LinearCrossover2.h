#pragma once

#include <fancy/dsp/UniformConvolver.h>

#include <array>
#include <vector>

namespace fancy::dsp
{

// LinearCrossover's API on the shared UniformConvolver (Phase 6 step 4, docs/phase6-design/core.md
// section 2.3), for MultiComp's and DS's newest DSP revision; LinearCrossover stays as it was for
// saved projects. The same partition, latency and Kaiser design, plus:
//
// - MULTICOMP-S2: each low-pass gets the Kaiser length for a transition of half its crossover,
//   capped at the full length and centred at the same delay, so the latency is unchanged and a
//   high crossover's short kernel costs only the partitions it covers
//   (docs/research/phase6/sound/multicomp.md, lengthFor). setScaledTransitions (false) gives
//   today's full length at every crossover (decision D5, if the A/B says so).
// - MULTICOMP-6: when every band is wanted (MultiComp), the last band is the input delayed by the
//   latency minus the other bands, one convolution fewer per channel; the bands then sum to the
//   delayed input by construction. When only some are (DS, P6-DS-1), the last band is convolved
//   with its own kernel, as before.
// - MULTICOMP-7 and -8: real transforms in split format and the distributed sums of the engine.
class LinearCrossover2
{
public:
    static constexpr int maxBands = 8;
    static constexpr int numPartitions = 8;
    static constexpr int numChannels = 4; // main L and R, sidechain L and R

    void prepare (double sampleRate);

    // Audio thread. Clears the convolver and waits for a filter with this many bands.
    void setBandCount (int bands) noexcept;

    // crossovers holds bands - 1 sanitised frequencies.
    void design (const double* crossovers, int bands) noexcept;

    // As LinearCrossover::process.
    void process (const float* left, const float* right, const float* keyLeft, const float* keyRight,
                  double* bands, double* keyBands, int stride, int numSamples, bool mono = false) noexcept;

    void copyLeftToRight() noexcept;
    void setWantedBands (unsigned mask) noexcept { wantedBands = mask; }
    void setScaledTransitions (bool scaled) noexcept { scaledTransitions = scaled; }

    bool hasFilter() const noexcept { return convolver.hasKernels(); }
    int getLatencySamples() const noexcept { return partition + (length - 1) / 2; }

    // The Kaiser length of a low-pass at this crossover (odd, at most the full length).
    int lowPassLength (double crossover) const noexcept;

private:
    static int outputIndex (int band, int channel) noexcept { return band * numChannels + channel; }

    UniformConvolver convolver;
    int partition = 512, length = 4095;
    double rate = 48000.0;
    int activeBands = 4;
    unsigned wantedBands = ~0u;
    bool scaledTransitions = true;

    std::vector<double> previousLow, currentLow, impulse;
    std::array<std::vector<float>, numChannels> delayLine;
    int delayMask = 0, delayWrite = 0;
    std::array<std::vector<float>, numChannels * maxBands> bandScratch;
};

} // namespace fancy::dsp
