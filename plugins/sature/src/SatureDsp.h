#pragma once

#include <fancy/dsp/Saturation.h>
#include <fancy/dsp/Smoother.h>
#include <fancy/dsp/Svf.h>
#include <fancy/dsp/SwitchedOversampler.h>

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <cstdint>
#include <limits>
#include <vector>

// Fancy Sature's signal path. See docs/sature.md.
//
// The plugin adds what saturating the band changes, `added = saturated(mid) - mid`, to the
// input, so every unsaturated path is the input itself through matched filters:
//   matched path:   x -> up -> half-sample delay -> down                     = m
//   saturated path: mid -> E -> up -> Drive -> curve (ADAA) -> Tape loss -> Tone -> auto gain,
//                   minus the ADAA's own linear reference, (+ head bump) -> down -> E^-1 = added
//   out = ((m + DC filter (added)) x Wet + m x Dry) x Output
// E, the emphasis (Phase 6 round 2, docs/phase6-design/sature.md), is Response's tilt and, from
// revision 1, Tape's IEC shelf; flat, it isn't run. Revision 1 drops Tape's HF loss.
class SatureDsp
{
public:
    enum Oversampling { off, x2, x4, x8 };
    enum Channels { stereo, midOnly, sideOnly };   // Phase 4 Wave 2, item 39

    struct Targets
    {
        int type = fancy::dsp::saturation::tape;
        double driveDb = 6.0;
        double character = -0.3;   // -1 even 100 %, +1 odd 100 %
        double toneDb = 0.0;
        bool lowOn = false;
        double lowHz = 20.0;
        bool highOn = false;
        double highHz = 20000.0;
        bool autoGain = true;
        double trimGain = 1.0;
        double wetGain = 1.0;
        double dryGain = 0.0;
        double outputGain = 1.0;
        int oversampling = x4;
        bool minimumPhase = true;
        bool dcFilter = true;
        bool listen = false;
        bool bypass = false;

        // Phase 4 Wave 2 (docs/sature.md): the bands below Low and above High, saturated with
        // the mid band's Type, Character, Tape HF loss and Tone. Drive 0 runs nothing.
        double lowDriveDb = 0.0, highDriveDb = 0.0;
        double lowMix = 1.0, highMix = 1.0;

        // Phase 4 Wave 2, items 35 to 39 (docs/sature.md). Every default is the old sound, bit
        // for bit. Offset: a bias before the curve, taken off after it (item 35). The cuts: a
        // low cut (high-pass) and a high cut (low-pass), 12 or 24 dB/oct, Pre (on what's driven)
        // or Post (on the added part) (item 37). Spread: the added harmonics turned +/- Spread x
        // 90 degrees on each channel, 0 to 0.5 (item 38). Channels: Stereo, or only the mid or
        // the side driven (item 39).
        double offset = 0.0;
        bool lowCutOn = false, lowCut24 = false, lowCutPost = false;
        double lowCutHz = 20.0;
        bool highCutOn = false, highCut24 = false, highCutPost = true;
        double highCutHz = 20000.0;
        double spread = 0.0;
        int channels = stereo;

        // Phase 6 (P6-CORE-1): the instance's DSP revision. 0 is the v1.7.5 engine; 1 replaces
        // Tape's HF loss with its IEC emphasis (P6-SATURE-S1).
        int dspRevision = 0;

        // Phase 6 round 2, appended parameters; each default is the sound without it, to the bit.
        double response = 0.0;   // P6-SATURE-S2: -1 (lows first) to +1 (highs first)
        double bumpDb = 0.0;     // P6-SATURE-S4: Tape's head bump at 60 Hz, 0 to 3 dB
        double dynamic = 0.0;    // P6-SATURE-S3: Tube's bias follows the signal, 0 to 1
        double drift = 0.0;      // P6-SATURE-6: Drive and bias wander, 0 to 1
    };

    static constexpr int latestDspRevision = 1;

    SatureDsp();

    void prepare (double sampleRate);
    void reset();

    void setTargets (const Targets& targets);

    // Jumps straight to the targets, for use before processing starts.
    void snapToTargets (const Targets& targets);

    void process (float* const* channels, int numChannels, int numSamples);

    // Latency of the setting in use. It changes during process() when the oversampling does.
    int getLatencySamples() const noexcept;
    int latencyFor (int oversampling, bool minimumPhase) const noexcept;

    // Auto gain in dB from the build-time table, for one Type, Drive and Character.
    static double tableGainDb (int type, double driveDb, double character) noexcept;

    // Phase 6 round 2: with Response and, from revision 1, Tape's emphasis. Response 0 without the
    // emphasis is tableGainDb, to the bit.
    static double tableGainDb (int type, double driveDb, double character, double response, bool tapeEmphasis) noexcept;
    static double toneGainDb (double toneDb) noexcept;

    // The 8th-order Butterworth band edges (Decision 1) and the octave High keeps above Low
    // (Decision 2).
    static double effectiveHighHz (const Targets& targets) noexcept;

    static constexpr int maxChunk = 64;

private:
    static constexpr int numSections = 4;
    static constexpr int maxTaps = 8;

    // Phase 6 round 2 (docs/phase6-design/sature.md): one band's emphasis around the curve
    // (E before, E^-1 after, each Response's tilt and Tape's shelf), Dynamic's envelope (S3) and
    // the head bump's band-pass (S4).
    struct Extras
    {
        fancy::dsp::saturation::Tilt tiltIn, tapeIn, tapeOut, tiltOut;
        double envelope = 0.0;
        fancy::dsp::Svf bump;

        // S3 as built: the curve without Dynamic's shift, and Dynamic's own part's high-pass.
        fancy::dsp::saturation::Adaa plainAdaa;
        fancy::dsp::Svf dynamicHighPass;
        bool dynamicRunning = false;

        void reset() noexcept
        {
            tiltIn.reset(); tapeIn.reset(); tapeOut.reset(); tiltOut.reset();
            envelope = 0.0;
            bump.reset();
            plainAdaa.reset();
            dynamicHighPass.reset();
            dynamicRunning = false;
        }
    };

    // One sample's emphasis: E's two sections and their inverses.
    struct EmphasisSet
    {
        fancy::dsp::saturation::TiltCoefficients tilt, tape, tiltBack, tapeBack;
        bool flat = true;
    };

    struct ChannelState
    {
        std::array<fancy::dsp::Svf, numSections> lowCut, highCut;
        fancy::dsp::saturation::Adaa adaa;
        fancy::dsp::saturation::TapeLoss tapeLoss;
        fancy::dsp::saturation::Tilt tilt;
        double previousMid = 0.0;                    // the ADAA's linear reference
        std::array<double, maxTaps> matchedHistory {}; // the half-sample delay's taps
        std::array<double, 4> addedDelay {};          // aligns the saturated path with it
        double dcIn = 0.0, dcOut = 0.0;
        std::vector<float> dryDelay;
        Extras extras;   // Phase 6 round 2
    };

    // Phase 4 Wave 2: one outer band's saturator state, per channel.
    struct OuterState
    {
        std::array<fancy::dsp::Svf, numSections> split;
        fancy::dsp::saturation::Adaa adaa;
        fancy::dsp::saturation::TapeLoss tapeLoss;
        fancy::dsp::saturation::Tilt tilt;
        double previousIn = 0.0;
        std::array<double, 4> addedDelay {};
        Extras extras;   // Phase 6 round 2
    };

    enum Outer { lowBand, highBand };

    // Phase 4 Wave 2, item 37: one cut on one signal, its 12 dB/oct section and its 24 dB/oct
    // pair run side by side so the slope can crossfade.
    struct CutFilter
    {
        fancy::dsp::Svf one;
        std::array<fancy::dsp::Svf, 2> two;

        void reset() noexcept;
        double process (const std::array<fancy::dsp::SvfCoefficients, 3>& c, double x, double steep, bool lowCut) noexcept;
    };

    enum Cut { lowCutIndex, highCutIndex };

    struct CutState
    {
        std::array<CutFilter, 2> pre, post;   // per channel
        std::array<fancy::dsp::SvfCoefficients, 3> coefficients;   // Q 0.7071; then 0.5412 and 1.3066
        fancy::dsp::Smoother logHz, on, steep, postAmount;
        bool running = false;
    };

    void updateCutCoefficients (int cut, bool force);

    // Phase 4 Wave 2, item 38: Olli Niemitalo's 90-degree allpass pair, and the added part's best
    // linear fit to the clean signal, which Spread leaves where it is.
    struct HilbertChain
    {
        std::array<double, 4> x1 {}, x2 {}, y1 {}, y2 {};
        double process (const std::array<double, 4>& a2, double x) noexcept;
        void reset() noexcept { x1.fill (0.0); x2.fill (0.0); y1.fill (0.0); y2.fill (0.0); }
    };

    struct SpreadState
    {
        HilbertChain a, b;
        double aDelay = 0.0;
        double addedTimesClean = 0.0, cleanSquared = 0.0;
        void reset() noexcept { a.reset(); b.reset(); aDelay = addedTimesClean = cleanSquared = 0.0; }
    };

    // Phase 6 round 2: what runs in this chunk beyond the v1.7.5 path, and the saturating step
    // with those extras (`extended`), shared by the mid band and the outer bands.
    struct ChunkExtras
    {
        bool emphasis = false, dynamic = false, bump = false, drift = false;
        bool any() const noexcept { return dynamic || bump || drift; }
    };

    double saturateExtended (Extras& extras, int ch, int i, double in, double reference, double driveGain, bool shapeChanged,
                             fancy::dsp::saturation::Adaa* adaa, double tapeAmount, fancy::dsp::saturation::TapeLoss& loss,
                             fancy::dsp::saturation::Tilt& tilt, double gain) noexcept;
    void updateDrift (int i);
    void resetDrift();

    void resetOuter (int band);
    void saturateOuterBaseRate (int band, int numSamples);
    void saturateOuterOversampled (int band, int numSamples);

    void processChunk (float* const* channels, int numChannels, int offset, int numSamples);
    void processOversampled (int numSamples);
    void processBaseRate (int numSamples);
    void resetCore();
    void advanceTypeFade();
    void updateBandFilters (bool force);
    void updateRateDependent();

    double sampleRate = 48000.0;
    double processRate = 48000.0;

    fancy::dsp::SwitchedOversampler oversampling;
    juce::AudioBuffer<float> matchedBuffer, midBuffer;

    std::array<ChannelState, 2> channelStates;

    // Phase 4 Wave 2: the outer bands, [band][channel], their buffers (input, then added) and
    // per-sample settings, and whether each runs.
    std::array<std::array<OuterState, 2>, 2> outerStates;
    std::array<juce::AudioBuffer<float>, 2> outerBuffers;
    std::array<std::array<double, maxChunk>, 2> outerDrive {}, outerGain {}, outerTape {};
    std::array<bool, 2> outerWanted { false, false }, outerRunning { false, false };
    double lastT = 1.0, lastCharacter = 0.0, lastTone = 0.0, lastAuto = 1.0;
    bool prepared = false;   // the oversamplers exist (setTargets can come before prepare)

    std::array<fancy::dsp::SvfCoefficients, numSections> lowCoefficients, highCoefficients;
    std::array<double, numSections> sectionQ {};

    // Per input sample of the chunk.
    std::array<fancy::dsp::saturation::Curve, maxChunk> chunkCurve;
    std::array<bool, maxChunk> chunkShapeChanged {};
    std::array<double, maxChunk> chunkDc {}, chunkDrive {}, chunkGain {}, chunkTape {};
    std::array<fancy::dsp::saturation::TiltCoefficients, maxChunk> chunkTilt;

    fancy::dsp::saturation::Curve lastCurve;

    // The last sample's settings, reused while Type, Drive, Character, Tone and Auto gain are
    // all settled.
    bool settingsCached = false;
    fancy::dsp::saturation::Curve cachedCurve;
    double cachedDc = 0.0, cachedDrive = 1.0, cachedGain = 1.0, cachedTape = 0.0;
    fancy::dsp::saturation::TiltCoefficients tiltCoefficients;
    double lastToneDb = 1.0e9;
    double tapeCoefficient = 0.0;
    double dcCoefficient = 0.0;

    // The half-sample delay (Lagrange) of the active setting, and the matching delay on the
    // saturated path.
    std::array<double, maxTaps> halfDelayTaps {};
    int numTaps = 4;
    int addedDelaySamples = 1;

    int activeType = 0, previousType = 0;
    int requestedOversampling = x4;
    bool requestedMinimumPhase = true;
    Targets targets;

    int delayWritePosition = 0;
    int delayLength = 1;

    // P6-SATURE-1: the channels this chunk runs: 1 on a mono bus in Stereo, otherwise 2.
    int runChannels = 2;

    fancy::dsp::Smoother trim, drive, character, tone, logLow, logHigh, lowOn, highOn, autoGain,
        wet, dry, output, bypass, listen, dcOn, typeFade;

    // Phase 4 Wave 2.
    std::array<fancy::dsp::Smoother, 2> outerDriveDb, outerMix, outerOn;

    // Phase 4 Wave 2, items 35 to 39.
    fancy::dsp::Smoother biasOffset;
    std::array<CutState, 2> cuts;
    std::array<std::array<std::array<fancy::dsp::SvfCoefficients, 3>, maxChunk>, 2> chunkCutCoefficients {};
    std::array<std::array<double, maxChunk>, 2> chunkCutSteep {}, chunkCutPost {};
    std::array<SpreadState, 2> spreadStates;
    fancy::dsp::Smoother spreadAmount, spreadOn;
    bool spreadRunning = false;

    // P6-SATURE-2: the cos and sin of Spread's angle, for the amount they were worked out for.
    double spreadTurnedBy = std::numeric_limits<double>::quiet_NaN(), spreadCos = 1.0, spreadSin = 0.0;
    double spreadCoefficient = 0.0;

    // Channels: a change fades the added part out, switches once it's silent and the old setting
    // has left the oversampler, then fades back in.
    int activeChannels = stereo;
    fancy::dsp::Smoother channelsFade;
    int channelsHold = 0;

    // Phase 6 round 2 (docs/phase6-design/sature.md).
    fancy::dsp::Smoother response, bump, dynamicAmount, driftAmount;
    ChunkExtras extrasNow;
    std::array<EmphasisSet, maxChunk> chunkEmphasis;
    EmphasisSet cachedEmphasis;
    double cachedEmphasisTape = -1.0, cachedEmphasisResponse = 0.0;   // what cachedEmphasis was worked out for
    std::array<double, maxChunk> chunkBump {}, chunkDynamic {};        // per input sample
    double envelopeAttack = 0.0, envelopeRelease = 0.0;                // S3: 5 and 100 ms at the process rate
    fancy::dsp::SvfCoefficients bumpCoefficients;                      // S4: 60 Hz, Q 1, at the process rate
    fancy::dsp::SvfCoefficients dynamicHighPassCoefficients;           // S3: 50 Hz Butterworth, at the process rate

    // P6-SATURE-6: each channel's walk, stepped every 32 samples, and what it gives each sample:
    // Drive's gain, the bias, and auto gain's answer to the moved Drive (mid band, then each outer band).
    struct DriftWalk
    {
        double first = 0.0, second = 0.0, value = 0.0;
    };

    std::array<DriftWalk, 2> driftWalks;
    std::uint32_t driftSeed = 1;
    int driftCountdown = 0;
    double driftCoefficient = 0.0, driftScale = 1.0;
    std::array<double, 2> driftDb {}, driftBias {};
    std::array<std::array<double, maxChunk>, 2> chunkDriftDrive {}, chunkDriftBias {}, chunkDriftGain {};
    std::array<std::array<std::array<double, maxChunk>, 2>, 2> chunkOuterDriftGain {};   // [band][channel]
    std::array<double, 2> lastOuterDriveDb {};
    std::array<double, 2> heldDriftDrive { 1.0, 1.0 }, heldDriftGain { 1.0, 1.0 };
    std::array<std::array<double, 2>, 2> heldOuterDriftGain {};   // [band][channel]

    // The mid band's last Drive and Response, for Drift's auto gain and the outer bands' tables;
    // the head bump's last gain.
    double lastDriveDb = 0.0, lastResponse = 0.0;
    double lastBumpDb = 0.0, lastBumpGain = 0.0;

    double driftTableDb (double driveDb) const noexcept;
};
