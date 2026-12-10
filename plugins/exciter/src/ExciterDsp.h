#pragma once

#include <fancy/dsp/Biquad.h>
#include <fancy/dsp/Smoother.h>
#include <fancy/dsp/Svf.h>
#include <fancy/dsp/SwitchedOversampler.h>

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <memory>
#include <vector>

// See docs/exciter.md.
class ExciterDsp
{
public:
    enum Oversampling { off, x2, x4, x8 };

    struct Targets
    {
        double frequencyHz = 2000.0;
        double boostGain = 1.0;
        double harmonics = 0.0;
        double mixBackGain = 0.5;
        double character = 0.5;
        double outputGain = 1.0;
        int oversampling = x4;
        bool bypass = false;

        // Phase 4 Wave 1 (docs/exciter.md): plays only what Exciter adds. Temporary, never saved.
        bool listen = false;

        // Phase 4 Wave 2 (docs/exciter.md, items 40 to 43). The defaults are v1.7.0's sound, bit
        // for bit: Band 2 at Harmonics 2 0 isn't run, nor Punch at 0, the High cut when Off, or
        // Width at 100 %.
        double frequency2Hz = 400.0; // Band 2 runs from here up to Freq
        double harmonics2 = 0.0;
        double punch = 0.0;          // 0 to 1
        bool highCutOn = false;
        double highCutHz = 20000.0;
        double width = 1.0;          // 0 to 1.5, the added part's side

        // Phase 6 (P6-CORE-1): the instance's DSP revision, from the processor. 0 is the v1.7.4
        // engine (projects saved before Phase 6); 1 adds P6-EXCITER-1; 2 adds P6-EXCITER-S1 (the
        // linear part skips the post high-pass: no notch at Freq).
        int dspRevision = 0;

        // Phase 6 round 2 (docs/phase6-design/exciter.md), every revision. Their defaults are the
        // sound without them, to the bit.
        double density = 0.0;       // P6-EXCITER-S2, 0 to 1
        bool harmonicsOnly = false; // P6-EXCITER-S3
    };

    static constexpr int latestDspRevision = 2;

    ExciterDsp();
    ~ExciterDsp();

    void prepare (double sampleRate);
    void reset();

    void setTargets (const Targets& targets);

    // Jumps straight to the targets, for use before processing starts.
    void snapToTargets (const Targets& targets);

    void process (float* const* channels, int numChannels, int numSamples);

    // Latency of the setting currently in use. It changes during process() when the
    // oversampling setting does.
    int getLatencySamples() const noexcept;

    // Exposed for tests.
    static double shape (double x) noexcept;
    static double shapeAntiderivative (double x) noexcept;

    // Phase 6 round 2: the curve's slope at x, which is the linear part's gain about the bias.
    static double shapeSlope (double x) noexcept;

    // For tests: while set, process() writes the top band's own added part (left channel, before
    // Band 2, the High cut and Width are added) here, at the same index as the samples it gets.
    void setTopBandTap (float* destination) noexcept { topBandTap = destination; }

private:
    static constexpr int maxChunk = 64;

    struct Adaa
    {
        double previousInput = 0.0;
        double previousAntiderivative = 0.0;
    };

    struct ChannelState
    {
        fancy::dsp::Svf preFilter, postFilter;
        fancy::dsp::Biquad lowPass;
        Adaa shaper;
        std::vector<float> dryDelay;

        // Phase 4 Wave 2: Band 2's own filters and shaper state, and the High cut.
        fancy::dsp::Svf preFilter2, postFilter2;
        fancy::dsp::Biquad lowPass2;
        Adaa shaper2;
        fancy::dsp::Svf highCut;

        // Phase 6 round 2, section 1's split: the linear part at the base rate, from the delayed
        // dry. Revision 2 runs the pre high-pass copies only; revisions 0 and 1 the post ones too.
        fancy::dsp::Svf linearPre, linearPost, linearPre2, linearPost2;
    };

    void processChunk (float* const* channels, int numChannels, int offset, int numSamples);
    void fillBias (int baseSamples);
    void shapeBlock (juce::dsp::AudioBlock<float> block, int baseSamples, Adaa ChannelState::* shaper);
    void shapeSplitBlock (juce::dsp::AudioBlock<float> block, int baseSamples, Adaa ChannelState::* shaper,
                          const std::array<double, maxChunk>& scales);
    void resetLinear();
    void resetDensity();
    void resetCore();
    void resetTopBand();
    void resetBand2();
    void resetPunch();
    void updateFilter (double logHz) noexcept;
    void updateFilter2() noexcept;
    double nextWeight (double level) noexcept;

    double sampleRate = 48000.0;

    // Moved to fancy-core for Fancy Sature, unchanged (docs/sature.md, Decision 3). Copy 0 is the
    // top band's, copy 1 Band 2's.
    fancy::dsp::SwitchedOversampler oversampling;
    juce::AudioBuffer<float> wetBuffer, wetBuffer2;

    std::array<ChannelState, 2> channelStates;
    fancy::dsp::SvfCoefficients filter, filter2, highCutFilter;

    // Each sample's filter and bias in the chunk being processed, so a gliding Freq or
    // Character gives the same output whatever the block sizes (Phase 2.1 H.1).
    std::array<fancy::dsp::SvfCoefficients, maxChunk> chunkFilters, chunkFilters2;
    std::array<double, maxChunk> chunkBias {};
    std::array<double, maxChunk> chunkShapedBias {}; // P6-EXCITER-4: shape (bias), once per input sample
    std::array<double, maxChunk> chunkWeight {};

    // Phase 6 round 2: each input sample's Clip Boost, curve slope at the bias, split amount and
    // Density scale (top band, Band 2).
    std::array<double, maxChunk> chunkGain {}, chunkSlope {}, chunkSplit {}, chunkScale {}, chunkScale2 {};

    int requestedOversampling = x4;
    int dspRevision = 0;

    // P6-EXCITER-1 (revision 1): the top band rests while Harmonics sits at 0 and Band 2 is off,
    // and starts again from rest.
    bool topBandResting = false;
    int delayWritePosition = 0;
    int delayLength = 1;

    fancy::dsp::Smoother logFrequency, boost, harmonics, mixBack, character, output, bypass;
    fancy::dsp::Smoother listenMix; // Phase 4 Wave 1

    // Phase 4 Wave 2.
    fancy::dsp::Smoother logFrequency2, harmonics2, punch, logHighCut, highCutMix, width;
    bool band2Running = false, punchRunning = false, highCutRunning = false, highCutWanted = false;
    double detectorLevel = 0.0, detectorFast = 0.0, detectorSlow = 0.0;
    double levelCoefficient = 1.0, fastAttack = 1.0, slowAttack = 1.0, detectorRelease = 1.0;

    // Phase 6 round 2. splitMix is section 1's split (revision 2: always 1; revisions 0 and 1: 1
    // while Density or Harmonics only is on, faded over 10 ms); harmonicsOnlyMix takes the linear
    // part out.
    fancy::dsp::Smoother density, splitMix, harmonicsOnlyMix;
    bool harmonicsOnlyWanted = false;
    bool splitRunning = false, linearRunning = false, densityRunning = false;
    double envelope = 0.0, envelope2 = 0.0, densityRelease = 1.0;

    float* topBandTap = nullptr;
};
