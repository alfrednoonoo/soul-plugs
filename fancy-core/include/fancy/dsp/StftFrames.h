#pragma once

#include <juce_dsp/juce_dsp.h>

#include "ComplexFft.h"
#include "RealFft.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <numbers>
#include <vector>

namespace fancy::dsp
{

// Short-time Fourier framing, shared by Fancy FIR's spectral engine and Fancy EQ's spectral
// dynamics (docs/eq.md, "Phase 4 Wave 3", decision 5 A). Moved out of FIR's SpectralEngine as it
// was, so FIR renders as before to the bit.
//
// It holds the input rings, the analysis and synthesis windows, the FFT and the output rings, and
// decides when a frame is due. The owner does the frame's work in stages: advance() calls back
// runStage (0 to numStages - 1), spread over `extra` samples after the frame's end (all at once
// when extra is 0), and startFrame when a new frame begins. A frame's stages always finish before
// the next frame starts.
//
// Windows (not convolving): square-root Hann both ways, overlap-adding to 1 at a hop of a quarter
// of the frame; or, for low latency, an asymmetric pair whose product is a Hann of half the frame
// over its last part. Convolving: no windows, frames of frameLength zero-padded to twice that,
// a hop of frameLength.
//
// analysePair() and synthesisePair() put two channels through one complex FFT each way, with the
// same results (to rounding) as analyse() and synthesise() on each: Fancy EQ uses them, FIR doesn't.
// Their transforms are ComplexFft's (vDSP on the Mac, its own SSE FFT on Windows).
//
// Layout::ownFft (Phase 6 step 4, P6-FIR-1, docs/phase6-design/core.md section 2.4): every call
// runs on RealFft's and ComplexFft's split transforms instead of JUCE's, with no lock or heap at
// any size; the spectra stay interleaved, so the owner's per-bin code is unchanged. The transforms
// are unscaled both ways and the inverse's 1 / N goes into the synthesis window (or the unwindowed
// overlap-add). Off, it's the code as it was, to the bit (EQ, and FIR's revision 0).
//
// prepare() allocates; everything else doesn't.
class StftFrames
{
public:
    static constexpr int maxInputs = 4, maxOutputs = 2;

    struct Layout
    {
        int frameLength = 1024;
        bool lowLatency = false;
        bool convolve = false;
        int extra = 0;     // samples the stages are spread over, added to the latency
        int numStages = 1;
        bool ownFft = false;   // P6-FIR-1: the suite's own split transforms
    };

    static int latencyOf (const Layout& layout) noexcept
    {
        if (layout.convolve)
            return layout.frameLength + layout.extra;

        return (layout.lowLatency ? layout.frameLength / 2 : layout.frameLength) + layout.extra;
    }

    void prepare (const Layout& newLayout)
    {
        layout = newLayout;
        frameLength = layout.frameLength;
        fftLength = layout.convolve ? frameLength * 2 : frameLength;
        bins = fftLength / 2 + 1;
        hop = layout.convolve ? frameLength : frameLength / 4;
        synthesisLength = layout.convolve ? frameLength : (layout.lowLatency ? frameLength / 2 : frameLength);
        extra = layout.extra;
        latency = synthesisLength + extra;
        numStages = std::max (1, layout.numStages);
        stageInterval = extra / numStages;

        const auto order = juce::roundToInt (std::log2 ((double) fftLength));
        ownFft = layout.ownFft;
        pairFft.prepare (order);

        if (ownFft)
        {
            fft.reset();
            realFft.prepare (order);
            splitRe.assign ((size_t) bins, 0.0f);
            splitIm.assign ((size_t) bins, 0.0f);
            timeBuffer.assign ((size_t) fftLength, 0.0f);

            for (auto* buffer : { &pairRe, &pairIm, &pairOutRe, &pairOutIm })
                buffer->assign ((size_t) fftLength, 0.0f);

            inverseScale = 1.0f / (float) fftLength;
        }
        else
        {
            fft = std::make_unique<juce::dsp::FFT> (order);
            measurePairScaling();
        }

        analysisWindow.assign ((size_t) frameLength, 1.0f);
        synthesisWindow.assign ((size_t) frameLength, 1.0f);

        if (! layout.convolve)
        {
            if (layout.lowLatency)
            {
                // An asymmetric pair: their product is a Hann of synthesisLength over the last
                // part of the frame, which overlap-adds to 1 at a hop of half that.
                const auto shortLength = synthesisLength;
                const auto rise = frameLength - shortLength / 2;

                for (int n = 0; n < frameLength; ++n)
                {
                    const auto analysis = n < rise ? std::sqrt (hann (n, 2 * rise))
                                                   : std::sqrt (hann (n - (frameLength - shortLength), shortLength));

                    const auto product = n < frameLength - shortLength ? 0.0 : hann (n - (frameLength - shortLength), shortLength);

                    analysisWindow[(size_t) n] = (float) analysis;
                    synthesisWindow[(size_t) n] = analysis > 1.0e-9 ? (float) (product / analysis) : 0.0f;
                }
            }
            else
            {
                // Square-root Hann both ways overlap-add to 2 at a quarter of the frame.
                for (int n = 0; n < frameLength; ++n)
                {
                    const auto root = std::sqrt (hann (n, frameLength));

                    analysisWindow[(size_t) n] = (float) root;
                    synthesisWindow[(size_t) n] = (float) (0.5 * root);
                }
            }
        }

        auto windowSum = 0.0, windowEnergy = 0.0;

        for (const auto value : analysisWindow)
        {
            windowSum += (double) value;
            windowEnergy += (double) value * (double) value;
        }

        // A sine at amplitude A reads A, whatever the window and size.
        levelScale = 2.0 / windowSum;
        powerScale = 1.0 / windowEnergy;

        // P6-FIR-1: the inverse's 1 / N, a power of two, so exact.
        if (ownFft)
            for (auto& value : synthesisWindow)
                value *= inverseScale;

        inputSize = nextPowerOfTwo (frameLength + extra + 8);
        inputMask = inputSize - 1;
        outputSize = nextPowerOfTwo (fftLength + latency + hop + 8);
        outputMask = outputSize - 1;

        for (auto& ring : inputRings)
            ring.assign ((size_t) inputSize, 0.0f);

        for (auto& ring : outputRings)
            ring.assign ((size_t) outputSize, 0.0f);

        reset();
    }

    void reset() noexcept
    {
        for (auto& ring : inputRings)
            std::fill (ring.begin(), ring.end(), 0.0f);

        for (auto& ring : outputRings)
            std::fill (ring.begin(), ring.end(), 0.0f);

        time = 0;
        frameEnd = -1;
        nextStage = numStages;
    }

    int getFrameLength() const noexcept { return frameLength; }
    int getFftLength() const noexcept { return fftLength; }
    int getBins() const noexcept { return bins; }
    int getHop() const noexcept { return hop; }
    int getLatency() const noexcept { return latency; }
    double getLevelScale() const noexcept { return levelScale; }

    // The windows as prepare() made them (the synthesis one with the own FFT's 1 / N folded in).
    const std::vector<float>& getAnalysisWindow() const noexcept { return analysisWindow; }
    const std::vector<float>& getSynthesisWindow() const noexcept { return synthesisWindow; }
    double getPowerScale() const noexcept { return powerScale; }
    long long getFrameEnd() const noexcept { return frameEnd; }

    // A spectrum buffer the size the FFT needs: 2 x fftLength floats.
    int getSpectrumSize() const noexcept { return 2 * fftLength; }

    // This sample of one input (0 to 3), before advance().
    void write (int input, float value) noexcept
    {
        inputRings[(size_t) input][(size_t) (time & inputMask)] = value;
    }

    // Phase 6 (P6-FIR-6): zeros in the last numSamples samples of one input, as if they had been
    // written as zeros, for an owner that skips writing a silent input.
    void clearRecentInput (int input, long long numSamples) noexcept
    {
        auto& ring = inputRings[(size_t) input];
        const auto count = std::min (numSamples, std::min (time, (long long) inputSize));

        for (long long j = 1; j <= count; ++j)
            ring[(size_t) ((time - j) & inputMask)] = 0.0f;
    }

    // One sample on. Starts a frame when one is due (finishing the last one's stages first), and
    // runs the stages whose time has come.
    template <typename RunStage, typename StartFrame>
    void advance (RunStage&& runStage, StartFrame&& startFrame) noexcept
    {
        ++time;

        // A frame is ready every hop, once the first frame has filled.
        if (time >= frameLength && (time - frameLength) % hop == 0)
        {
            while (nextStage < numStages)
                runStage (nextStage++);

            frameEnd = time;
            nextStage = 0;
            startFrame();
        }

        while (nextStage < numStages && time >= frameEnd + (long long) (nextStage * stageInterval))
            runStage (nextStage++);
    }

    // The output sample that's now a full latency old (after advance()), and clearing it for
    // later frames.
    float read (int output) const noexcept
    {
        return outputRings[(size_t) output][(size_t) ((time - 1 - latency) & outputMask)];
    }

    void clear (int output) noexcept
    {
        outputRings[(size_t) output][(size_t) ((time - 1 - latency) & outputMask)] = 0.0f;
    }

    // The current frame of one input, windowed, into spectrum (getSpectrumSize() floats), and its
    // forward transform: bins complex values, interleaved.
    void analyse (int input, std::vector<float>& spectrum) noexcept
    {
        const auto& ring = inputRings[(size_t) input];

        // The frame ends at frameEnd, exclusive.
        for (int n = 0; n < frameLength; ++n)
            spectrum[(size_t) n] = ring[(size_t) ((frameEnd - frameLength + n) & inputMask)] * analysisWindow[(size_t) n];

        std::fill (spectrum.begin() + frameLength, spectrum.end(), 0.0f);

        if (ownFft)
        {
            realFft.forwardSplit (spectrum.data(), splitRe.data(), splitIm.data());
            interleave (spectrum);
            return;
        }

        fft->performRealOnlyForwardTransform (spectrum.data(), true);
    }

    // The inverse transform of spectrum, windowed and overlap-added into one output.
    void synthesise (int output, std::vector<float>& spectrum) noexcept
    {
        auto& ring = outputRings[(size_t) output];

        if (ownFft)
        {
            deinterleave (spectrum);
            realFft.inverseSplit (splitRe.data(), splitIm.data(), timeBuffer.data());

            for (int n = 0; n < frameLength; ++n)
                ring[(size_t) ((frameEnd - frameLength + n) & outputMask)] += timeBuffer[(size_t) n] * synthesisWindow[(size_t) n];

            return;
        }

        fft->performRealOnlyInverseTransform (spectrum.data());

        for (int n = 0; n < frameLength; ++n)
            ring[(size_t) ((frameEnd - frameLength + n) & outputMask)] += spectrum[(size_t) n] * synthesisWindow[(size_t) n];
    }

    // analyse() of two inputs at once: input A in the real part, B in the imaginary, one complex
    // transform, then each spectrum taken from the conjugate symmetry.
    void analysePair (int inputA, int inputB, std::vector<float>& spectrumA, std::vector<float>& spectrumB) noexcept
    {
        const auto& ringA = inputRings[(size_t) inputA];
        const auto& ringB = inputRings[(size_t) inputB];

        if (ownFft)
        {
            for (int n = 0; n < frameLength; ++n)
            {
                const auto position = (size_t) ((frameEnd - frameLength + n) & inputMask);
                const auto window = analysisWindow[(size_t) n];
                pairRe[(size_t) n] = ringA[position] * window;
                pairIm[(size_t) n] = ringB[position] * window;
            }

            std::fill (pairRe.begin() + frameLength, pairRe.end(), 0.0f);
            std::fill (pairIm.begin() + frameLength, pairIm.end(), 0.0f);

            pairFft.performSplit (pairRe.data(), pairIm.data(), pairOutRe.data(), pairOutIm.data(), false);

            for (int k = 0; k < bins; ++k)
            {
                const auto j = (size_t) ((fftLength - k) & (fftLength - 1));
                const auto zr = pairOutRe[(size_t) k], zi = pairOutIm[(size_t) k];
                const auto wr = pairOutRe[j], wi = pairOutIm[j];
                const auto i = (size_t) (2 * k);

                spectrumA[i] = 0.5f * (zr + wr);
                spectrumA[i + 1] = 0.5f * (zi - wi);
                spectrumB[i] = 0.5f * (zi + wi);
                spectrumB[i + 1] = 0.5f * (wr - zr);
            }

            return;
        }

        for (int n = 0; n < frameLength; ++n)
        {
            const auto position = (size_t) ((frameEnd - frameLength + n) & inputMask);
            const auto window = analysisWindow[(size_t) n];
            pairIn[(size_t) n] = { ringA[position] * window, ringB[position] * window };
        }

        std::fill (pairIn.begin() + frameLength, pairIn.end(), juce::dsp::Complex<float> {});

        pairFft.perform (pairIn.data(), pairOut.data(), false);

        const auto half = 0.5f * forwardPairScale;

        for (int k = 0; k < bins; ++k)
        {
            const auto z = pairOut[(size_t) k];
            const auto w = pairOut[(size_t) ((fftLength - k) & (fftLength - 1))];
            const auto i = (size_t) (2 * k);

            spectrumA[i] = half * (z.real() + w.real());
            spectrumA[i + 1] = half * (z.imag() - w.imag());
            spectrumB[i] = half * (z.imag() + w.imag());
            spectrumB[i + 1] = half * (w.real() - z.real());
        }
    }

    // synthesise() of two spectra at once: Z = A + i B over the whole circle, one complex inverse,
    // A's signal left in the real part and B's in the imaginary. DC's and Nyquist's imaginary parts
    // are taken as 0, as a real inverse takes them.
    void synthesisePair (int outputA, int outputB, const std::vector<float>& spectrumA, const std::vector<float>& spectrumB) noexcept
    {
        if (ownFft)
        {
            for (int k = 0; k < bins; ++k)
            {
                const auto i = (size_t) (2 * k);
                const auto edge = k == 0 || k == bins - 1;
                const auto ar = spectrumA[i], ai = edge ? 0.0f : spectrumA[i + 1];
                const auto br = spectrumB[i], bi = edge ? 0.0f : spectrumB[i + 1];

                pairRe[(size_t) k] = ar - bi;
                pairIm[(size_t) k] = ai + br;

                if (! edge)
                {
                    pairRe[(size_t) (fftLength - k)] = ar + bi;
                    pairIm[(size_t) (fftLength - k)] = br - ai;
                }
            }

            pairFft.performSplit (pairRe.data(), pairIm.data(), pairOutRe.data(), pairOutIm.data(), true);

            auto& ringA = outputRings[(size_t) outputA];
            auto& ringB = outputRings[(size_t) outputB];

            for (int n = 0; n < frameLength; ++n)
            {
                const auto position = (size_t) ((frameEnd - frameLength + n) & outputMask);
                const auto window = synthesisWindow[(size_t) n];
                ringA[position] += pairOutRe[(size_t) n] * window;
                ringB[position] += pairOutIm[(size_t) n] * window;
            }

            return;
        }

        for (int k = 0; k < bins; ++k)
        {
            const auto i = (size_t) (2 * k);
            const auto edge = k == 0 || k == bins - 1;
            const auto ar = spectrumA[i], ai = edge ? 0.0f : spectrumA[i + 1];
            const auto br = spectrumB[i], bi = edge ? 0.0f : spectrumB[i + 1];

            pairIn[(size_t) k] = { ar - bi, ai + br };

            if (! edge)
                pairIn[(size_t) (fftLength - k)] = { ar + bi, br - ai };
        }

        pairFft.perform (pairIn.data(), pairOut.data(), true);

        auto& ringA = outputRings[(size_t) outputA];
        auto& ringB = outputRings[(size_t) outputB];

        for (int n = 0; n < frameLength; ++n)
        {
            const auto position = (size_t) ((frameEnd - frameLength + n) & outputMask);
            const auto window = synthesisWindow[(size_t) n] * inversePairScale;
            ringA[position] += pairOut[(size_t) n].real() * window;
            ringB[position] += pairOut[(size_t) n].imag() * window;
        }
    }

    // Convolving: the inverse transform of spectrum, all fftLength samples added unwindowed to
    // every output given.
    void synthesiseUnwindowed (std::vector<float>& spectrum, int firstOutput, int lastOutput) noexcept
    {
        if (ownFft)
        {
            deinterleave (spectrum);
            realFft.inverseSplit (splitRe.data(), splitIm.data(), timeBuffer.data());

            for (int n = 0; n < fftLength; ++n)
            {
                const auto position = (size_t) ((frameEnd - frameLength + n) & outputMask);
                const auto value = timeBuffer[(size_t) n] * inverseScale;

                for (int output = firstOutput; output <= lastOutput; ++output)
                    outputRings[(size_t) output][position] += value;
            }

            return;
        }

        fft->performRealOnlyInverseTransform (spectrum.data());

        for (int n = 0; n < fftLength; ++n)
        {
            const auto position = (size_t) ((frameEnd - frameLength + n) & outputMask);

            for (int output = firstOutput; output <= lastOutput; ++output)
                outputRings[(size_t) output][position] += spectrum[(size_t) n];
        }
    }

private:
    // P6-FIR-1: split spectra to and from the interleaved layout the owner reads.
    void interleave (std::vector<float>& spectrum) const noexcept
    {
        for (int k = 0; k < bins; ++k)
        {
            spectrum[(size_t) (2 * k)] = splitRe[(size_t) k];
            spectrum[(size_t) (2 * k + 1)] = splitIm[(size_t) k];
        }
    }

    void deinterleave (const std::vector<float>& spectrum) noexcept
    {
        for (int k = 0; k < bins; ++k)
        {
            splitRe[(size_t) k] = spectrum[(size_t) (2 * k)];
            splitIm[(size_t) k] = spectrum[(size_t) (2 * k + 1)];
        }
    }

    // The complex transform's scaling against the real-only one's, whatever the FFT engine.
    void measurePairScaling()
    {
        pairIn.assign ((size_t) fftLength, {});
        pairOut.assign ((size_t) fftLength, {});
        std::vector<float> real ((size_t) (2 * fftLength), 0.0f);

        real[0] = 1.0f;
        fft->performRealOnlyForwardTransform (real.data(), true);
        pairIn[0] = { 1.0f, 0.0f };
        pairFft.perform (pairIn.data(), pairOut.data(), false);
        forwardPairScale = std::abs (pairOut[0].real()) > 1.0e-12f ? real[0] / pairOut[0].real() : 1.0f;

        std::fill (real.begin(), real.end(), 0.0f);

        for (int k = 0; k < bins; ++k)
            real[(size_t) (2 * k)] = 1.0f;

        fft->performRealOnlyInverseTransform (real.data());
        std::fill (pairIn.begin(), pairIn.end(), juce::dsp::Complex<float> { 1.0f, 0.0f });
        pairFft.perform (pairIn.data(), pairOut.data(), true);
        inversePairScale = std::abs (pairOut[0].real()) > 1.0e-12f ? real[0] / pairOut[0].real() : 1.0f;
    }

    static int nextPowerOfTwo (int value) noexcept
    {
        auto size = 1;

        while (size < value)
            size <<= 1;

        return size;
    }

    static double hann (int n, int length) noexcept
    {
        return 0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * (double) n / (double) length);
    }

    Layout layout;
    int frameLength = 1024, fftLength = 1024, bins = 513, hop = 256, synthesisLength = 1024, extra = 0, latency = 1024;
    int numStages = 1, stageInterval = 0;

    std::unique_ptr<juce::dsp::FFT> fft;
    ComplexFft pairFft; // the paired calls' transforms: fancy::dsp::ComplexFft, SSE on Windows
    std::vector<float> analysisWindow, synthesisWindow;
    std::vector<juce::dsp::Complex<float>> pairIn, pairOut;
    float forwardPairScale = 1.0f, inversePairScale = 1.0f;

    // P6-FIR-1 (Layout::ownFft).
    bool ownFft = false;
    RealFft realFft;
    std::vector<float> splitRe, splitIm, timeBuffer, pairRe, pairIm, pairOutRe, pairOutIm;
    float inverseScale = 1.0f;
    double levelScale = 1.0, powerScale = 1.0;

    int inputSize = 1, inputMask = 0, outputSize = 1, outputMask = 0;
    std::array<std::vector<float>, maxInputs> inputRings;
    std::array<std::vector<float>, maxOutputs> outputRings;
    long long time = 0;
    long long frameEnd = -1;
    int nextStage = 1;
};

} // namespace fancy::dsp
