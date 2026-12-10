#pragma once

#include <fancy/dsp/ComplexFft.h>
#include <fancy/dsp/PitchShifter.h>
#include <fancy/dsp/Svf.h>

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace verb
{

// Phase 4 Wave 3 (docs/verb.md, "Freeze and shimmer", decision 1 A; modelled in
// docs/research/verb-freeze-model.py and checked in verb-w3-prepush.py).
//
// The wet signal is always written into a history ring. capture() takes the RMS magnitude of eight
// Hann frames (4096 points at 48 kHz, scaled with the rate, hop a quarter of that) per channel, and
// the last frame's phases. From then the spectrum is resynthesised one frame per hop: each bin turns
// by a new random step, the same for both channels, so the difference between them (the image)
// stays as it was captured. The steps come from a seeded generator, so offline renders repeat:
// one of stepCount equally spaced angles, from a table. Both channels go through one complex
// inverse FFT (left real, right imaginary), half the work of two real ones, by
// fancy::dsp::ComplexFft.
//
// prepare() allocates; push(), capture() and next() don't.
class SpectralFreeze
{
public:
    static constexpr int numFrames = 8;
    static constexpr int baseSize = 4096;
    static constexpr int stepBits = 10, stepCount = 1 << stepBits;

    void prepare (double sampleRate);
    void reset() noexcept;

    // The wet signal, every sample, frozen or not.
    void push (double left, double right) noexcept;

    // Analyses the last numFrames frames. The output starts at full level, as if it had been
    // playing for a whole frame already.
    void capture() noexcept;

    // Phase 6 step 4 (P6-VERB-5, Verb's revision 1): capture() analyses L + iR in one complex
    // transform per frame (8 instead of 16), with no JUCE call. Off: as before, to the bit.
    void setPairedCapture (bool paired) noexcept { pairedCapture = paired; }

    // The frozen sound, one sample per channel.
    void next (double& left, double& right) noexcept;

    // Phase 6 round 2 (P6-VERB-S2, revision 2; docs/phase6-design/verb.md section 2): frames of
    // longSize points (16384 at 48 kHz, scaled with the rate), hop a quarter of that, analysed a
    // few at a time: beginCapture() fixes the frames' positions at the history's present end,
    // analyse() takes up to maxFrames more of them (both channels in one complex transform each),
    // and finishCapture() starts the frozen sound from them, as capture() does. The capture has its
    // own buffers, so a frozen sound still releasing plays on meanwhile. None of them allocates.
    static constexpr int longBaseSize = 16384;

    void beginCapture() noexcept;
    bool analyse (int maxFrames) noexcept;   // true once all numFrames frames are in
    void finishCapture() noexcept;
    bool isCapturing() const noexcept { return capturing; }
    void cancelCapture() noexcept { capturing = false; }

    int getSize() const noexcept { return size; }
    int getHop() const noexcept { return hop; }

private:
    void addFrame (int offset) noexcept; // a new frame, starting `offset` hops before now
    void analysePaired() noexcept;       // P6-VERB-5
    int nextStep() noexcept;

    int size = baseSize, hop = baseSize / 4, bins = baseSize / 2 + 1;
    int historySize = 1, historyMask = 0, historyWrite = 0;
    int position = 0;
    // P6-VERB-8: the accumulator is a ring (size is a power of two): its sample 0 is at
    // accumulatorStart, so a hop moves the start instead of copying the rest down.
    int accumulatorStart = 0;
    double scale = 1.0, inverseCorrection = 1.0, complexCorrection = 1.0;
    std::uint32_t seed = 0x9e3779b9u;

    std::unique_ptr<juce::dsp::FFT> fft;
    fancy::dsp::ComplexFft pairFft; // the complex inverse: vDSP on the Mac, SSE on Windows
    std::vector<float> window, buffer;
    std::vector<juce::dsp::Complex<float>> packed, unpacked;
    std::vector<double> stepCos, stepSin;
    std::array<std::vector<float>, 2> history, accumulator;
    std::array<std::vector<float>, 2> magnitude;
    std::array<std::vector<double>, 2> phaseRe, phaseIm;

    // P6-VERB-5.
    bool pairedCapture = false;
    std::vector<float> captureRe, captureIm, captureOutRe, captureOutIm;

    // P6-VERB-S2. useLong: the frozen sound now playing is in long frames.
    int shortSize = baseSize, longSize = longBaseSize;
    bool useLong = false, capturing = false;
    int captureWrite = 0, framesDone = 0;
    double longCorrection = 1.0;
    fancy::dsp::ComplexFft longFft;
    std::vector<float> longWindow;
    std::array<std::vector<float>, 2> longPower;
    std::array<std::vector<double>, 2> longPhaseRe, longPhaseIm;
};

// Phase 4 Wave 3: Shimmer's loop, wet = IR * (input + f), f = g x Shift(HP(wet)) (docs/verb.md,
// section 3). What the loop makes from the wet at sample t is added to the convolver's input at
// t + getLoopDelay(), so the convolver can run in pieces of up to that length and the loop never
// depends on the host's block size.
//
// The guard keeps the feedback's 50 ms RMS under the convolver input's loudest 50 ms RMS, held for
// the IR's RT60 and then let go at 60 dB per RT60, with a gain that pulls down in 10 ms.
class ShimmerLoop
{
public:
    static constexpr double baseDelay = 1024.0; // samples at 48 kHz
    static constexpr double highpassHz = 200.0;
    static constexpr double rmsMs = 50.0, attackMs = 10.0, releaseMs = 100.0;

    void prepare (double sampleRate, int maxPiece);
    void reset() noexcept;

    int getLoopDelay() const noexcept { return loopDelay; }

    // Before the convolver: follows the input's level (for the guard) and adds the feedback that
    // falls due in these samples. numSamples is at most the loop delay.
    void addFeedback (float* left, float* right, int numSamples, double rt60Seconds) noexcept;

    // After the convolver, one wet sample at a time, in the order addFeedback() took them: index
    // is the sample's place in that piece. gain is the loop gain now.
    void feed (double left, double right, int index, double ratio, double gain) noexcept;

    // How much the guard is pulling down now (1: not at all), for tests.
    double getGuardGain() const noexcept { return guardGain; }

    // Phase 6 round 2 (P6-VERB-S3, revision 2): the shifter's correlated crossfade, which keeps
    // the power flat, and the loop scaled by -1.27 dB, the plain shifter's average loss on a
    // diffuse tail, so a Shimmer setting feeds back what it did. Off: as before, to the bit.
    static constexpr double correlatedTrim = 0.86383; // 10^(-1.27 / 20)
    void setCorrelated (bool on) noexcept
    {
        if (on == correlated)
            return;

        correlated = on;
        shifter.setMode (on ? fancy::dsp::PitchShifter::Mode::correlated : fancy::dsp::PitchShifter::Mode::plain);
        trim = on ? correlatedTrim : 1.0;
    }

private:
    double rate = 48000.0;
    int loopDelay = 1024, ringSize = 1, ringMask = 0, position = 0;

    std::array<std::vector<float>, 2> ring;
    std::vector<float> inputPeak; // the guard's reference, per sample of the piece

    fancy::dsp::SvfCoefficients highpass;
    std::array<fancy::dsp::Svf, 2> highpassFilters;
    fancy::dsp::PitchShifter shifter;

    double rmsCoefficient = 0.0, attackCoefficient = 0.0, releaseCoefficient = 0.0;
    double inputEnvelope = 0.0, feedbackEnvelope = 0.0, peak = 0.0, guardGain = 1.0;
    int holdLeft = 0;
    bool correlated = false;
    double trim = 1.0;
};

} // namespace verb
