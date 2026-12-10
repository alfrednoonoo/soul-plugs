#pragma once

#include <fancy/dsp/Compression.h>
#include <fancy/dsp/Detector.h>
#include <fancy/dsp/TempoTrigger.h>
#include <fancy/dsp/LevelHistory.h>
#include <fancy/dsp/MatchedFilters.h>
#include <fancy/dsp/Saturation.h>
#include <fancy/dsp/Smoother.h>
#include <fancy/dsp/Svf.h>
#include <fancy/dsp/TruePeakLimiter.h>

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

// See docs/comp.md.
class CompDsp
{
public:
    // Host sync (Phase 4 Wave 2) is appended, so stored indices keep their meaning.
    enum Detector { mainLR, mainL, mainR, sideLR, sideL, sideR, mid, side, hostSync };
    enum Oversampling { off, x2, x4, x8 };

    // Phase 3 Q2.5.
    enum Character { characterOff, warm, bright };
    enum EqBand { lowShelf, bell, highShelf, numEqBands };

    // Phase 4 Wave 2 (docs/comp.md, items 13 and 14): six detector bands, each with a type (the
    // Type choice's order), the cut slopes and the link modes. Bands 1 to 3 default to the
    // three above; 4 to 6 to Off.
    static constexpr int numDetectorBands = 6;
    enum BandType { bandOff, bandLowShelf, bandBell, bandHighShelf };
    enum CutSlope { slope12, slope24, slope48 };
    enum LinkMode { linkStereo, linkMidSide, linkMidToSide, linkSideToMid };

    static constexpr double infiniteRatio = 100.0;

    // Auto threshold's reference: Threshold is set as if the input sat here (Decision 3 A).
    static constexpr double autoReferenceDb = -18.0;
    static constexpr double maxAutoOffsetDb = 24.0;

    struct EqBandTargets
    {
        double frequencyHz = 1000.0;
        double gainDb = 0.0;
        double q = 1.0;
    };

    struct Targets
    {
        double thresholdDb = 0.0;
        double ratio = 4.0;
        double kneeDb = 0.5;
        double attackMs = 3.0;
        double releaseMs = 200.0;
        double preCompMs = 0.0;
        double rmsMs = 5.0;
        double lowpassHz = 24000.0;
        double highpassHz = 20.0;
        double wetGain = 1.0;
        double dryGain = 0.0;
        double outputGain = 1.0;
        double linkAmount = 1.0;
        int detector = mainLR;
        int oversampling = off;
        bool weirdKnee = false;
        bool classic = false;
        bool autoRelease = false;
        bool linearRelease = false;
        bool attack90 = false;
        bool optical = false;   // Phase 4 Wave 2: the optical follower, in place of the default and Classic
        bool minimumPhase = false;
        bool linkChannels = true;
        bool feedback = false;
        bool autoMakeup = false;
        bool previewFilter = false;
        bool limitOutput = false;
        bool bypass = false;

        // Phase 3 Q2.5. The defaults leave the path as it was, to the bit.
        int character = characterOff;
        bool characterPost = true;
        double driveDb = 6.0;
        bool upward = false;
        double upThresholdDb = -40.0;
        double upRatio = 2.0;
        double maxLiftDb = 12.0;
        double floorDb = -70.0;
        bool autoThreshold = false;
        std::array<EqBandTargets, numDetectorBands> eq { EqBandTargets { 100.0, 0.0, 0.70710678118654752 },
                                                         EqBandTargets { 1000.0, 0.0, 1.0 },
                                                         EqBandTargets { 8000.0, 0.0, 0.70710678118654752 },
                                                         EqBandTargets { 200.0, 0.0, 1.0 },
                                                         EqBandTargets { 2000.0, 0.0, 1.0 },
                                                         EqBandTargets { 5000.0, 0.0, 1.0 } };

        // Phase 4 Wave 1 (docs/comp.md). Hold 0 and Range 0 (Off) leave the path as it was.
        double holdMs = 0.0;
        double rangeDb = 0.0;
        bool listenRemoved = false;

        // Phase 4 Wave 2: Host sync's grid step in beats (1 is a quarter note) and the virtual
        // kick's length as a share of the step.
        double syncStepBeats = 1.0;
        double syncShape = 0.25;

        // Phase 4 Wave 2, items 13 and 14. The defaults leave the path as it was, to the bit.
        std::array<int, numDetectorBands> eqTypes { bandLowShelf, bandBell, bandHighShelf, bandOff, bandOff, bandOff };
        int highPassSlope = slope12;
        int lowPassSlope = slope12;
        int linkMode = linkStereo;

        // Phase 6 (P6-CORE-1): the instance's DSP revision, from the processor. 0 is the v1.7.4
        // engine; 1 adds P6-COMP-5 (feedback detection before make-up and Character) and
        // P6-CORE-8 (the detector's cuts rest while off and start from rest when switched on).
        // 2 adds Phase 6 round 2 (docs/phase6-design/comp.md): P6-COMP-S1 (feedback reaches the
        // ratio shown), S2 (Auto release holds 16 ms) and S4 (Auto's fast stage chosen by crest).
        int dspRevision = 0;

        // Phase 6, P6-COMP-S5: "Follow GR", 0 to 1. Character's drive rises by this many dB per
        // dB of the channel's reduction, to 36 dB in all. 0 is the path without it, to the bit.
        double characterFollow = 0.0;
    };

    static constexpr int latestDspRevision = 2;

    // P6-COMP-S5: the most drive Follow GR can reach, Drive included.
    static constexpr double maxFollowDriveDb = 36.0;

    // The host's transport, for the history's beat and bar lines. Set once per block.
    struct Transport
    {
        bool playing = false;
        double ppq = 0.0, bpm = 0.0, barStartPpq = 0.0;
        int numerator = 4, denominator = 4;
    };

    CompDsp();
    ~CompDsp();

    void prepare (double sampleRate);
    void reset();

    void setTargets (const Targets& targets);

    // Jumps straight to the targets, for use before processing starts.
    void snapToTargets (const Targets& targets);

    void process (float* const* main, int numMain, const float* const* sidechain, int numSidechain, int numSamples);

    void setTransport (const Transport& newTransport) noexcept { transport = newTransport; }

    // Phase 4 Wave 2: whether Host sync is running on the host's tempo (or on 120 BPM).
    bool syncHasHostTempo() const noexcept { return trigger.hasHostTempo(); }

    // The level history's columns made since the last call (the editor's timer).
    int popHistory (fancy::dsp::LevelColumn* destination, int maxColumns) noexcept { return history.pop (destination, maxColumns); }

    int getLatencySamples() const noexcept { return activeLatency; }

    // Largest gain reduction since the last call, as a positive number of dB.
    float takeGainReduction (int channel) noexcept { return gainReduction[(size_t) channel].exchange (0.0f, std::memory_order_relaxed); }

    // Auto threshold's current offset in dB, added to Threshold and Up threshold (0 when off).
    float getAutoThresholdOffset() const noexcept { return autoOffsetDisplay.load (std::memory_order_relaxed); }

    // The detector level and the upward lift at the end of the last block, for the Upward
    // tab's transfer curve.
    float getDisplayLevel() const noexcept { return levelDisplay.load (std::memory_order_relaxed); }
    float getDisplayLift() const noexcept { return liftDisplay.load (std::memory_order_relaxed); }

    // The static curve, exposed for tests. Returns gain reduction as a positive number of dB.
    static double computeReduction (double levelDb, double thresholdDb, double slope, double kneeDb, bool weird) noexcept;

    // Character's shaper on its own at one sample rate, for tests: x in, x + added out.
    struct CharacterStage
    {
        void prepare (int type, double sampleRate) noexcept;
        void reset() noexcept;
        double process (double x, double drive, double amount) noexcept;

        fancy::dsp::saturation::Curve curve;
        fancy::dsp::saturation::TiltCoefficients emphasis, deEmphasis;
        fancy::dsp::saturation::Tilt pre, post;
        fancy::dsp::saturation::Adaa adaa;
        double previousU = 0.0;
        double dcCoefficient = 0.0, dcInput = 0.0, dcOutput = 0.0;
        bool blockDc = false;
    };

private:
    static constexpr int maxChunk = 64;
    static constexpr int maxFactor = 8;
    static constexpr int maxStages = 3;
    static constexpr int numOversamplers = maxStages * 2;
    static constexpr double maxPreCompMs = 250.0;

    struct Config
    {
        int oversampling = off;
        int preCompSamples = 0;
        int linkMode = linkStereo; // Phase 4 Wave 2: a change fades out and in, as oversampling's does
        bool minimumPhase = false;
        bool limiter = false;

        bool operator== (const Config&) const = default;
    };

    struct EqState
    {
        double z1 = 0.0, z2 = 0.0;
    };

    // P6-COMP-S1 (revision 2): in feedback mode, a second detector path reads the input, through
    // copies of the cuts, EQ and RMS, for the feed-forward term. The names match ChannelState's,
    // so the filter functions serve both.
    struct InputPath
    {
        fancy::dsp::DetectorFilter detector;
        std::array<EqState, numDetectorBands> eq {};
        std::array<fancy::dsp::Svf, 3> highPassExtra, lowPassExtra;
        fancy::dsp::EnvelopeFollower follower; // Classic smooths this level too

        void reset() noexcept;
    };

    struct ChannelState
    {
        fancy::dsp::DetectorFilter detector;
        std::vector<float> dryDelay, preCompDelay;
        fancy::dsp::EnvelopeFollower follower, upFollower;
        fancy::dsp::OpticalFollower optical; // Phase 4 Wave 2
        double previousOutput = 0.0;
        CharacterStage character;
        std::array<EqState, numDetectorBands> eq {};
        std::array<fancy::dsp::Svf, 3> highPassExtra, lowPassExtra; // Phase 4 Wave 2: steeper cuts

        // Phase 6 round 2 (revision 2).
        InputPath input;                    // P6-COMP-S1
        double crestMeanSquare = 0.0;       // P6-COMP-S4: the 300 ms mean square of the detector signal
        double crestWeight = 1.0;           // its weight w, held at its peak; 1 is today's Release / 10
        double crestWeightUsed = -1.0;      // the w the fast coefficient was worked out for
        fancy::dsp::Ballistics crestTimes;  // the ballistics with that fast coefficient
        double lastReduction = 0.0;         // P6-COMP-S5: for Character Pre, which runs before the detector
    };

    struct EqSmoothers
    {
        fancy::dsp::Smoother logFrequency, gain, q;
    };

    using Oversampler = juce::dsp::Oversampling<float>;

    void processChunk (float* const* main, int numMain, const float* const* sidechain, int numSidechain, int offset, int numSamples);
    void compress (float* const* signal, const float* const* key, int numSamples);
    void updateConfig (int numSamples);
    void applyConfig (const Config& config);
    void updateBallistics() noexcept;
    Config configFor (const Targets& targets) const noexcept;
    int latencyOf (const Config& config) const noexcept;
    int factorOf (const Config& config) const noexcept;
    Oversampler* oversamplerFor (const Config& config, bool sidechainPath) const noexcept;
    void resetCore();

    void setNewSmootherTimes() noexcept;
    void setNewTargets (const Targets& targets) noexcept;
    void updateEqCoefficients() noexcept;
    // On a ChannelState or (P6-COMP-S1) an InputPath: anything with the same detector members.
    template <typename Path>
    double filterEq (Path& state, double x) noexcept;
    template <typename Path>
    double filterCuts (Path& state, double x, double highPassBlend, double lowPassBlend) noexcept;
    template <typename Path>
    double filterCutsResting (Path& state, double x, double highPassBlend, double lowPassBlend) noexcept;
    void setCutCoefficients (bool highPass, double frequencyHz) noexcept;
    void setCutSlopes (int highPassSlope, int lowPassSlope) noexcept;
    void activateCharacter() noexcept;

    double sampleRate = 48000.0, internalRate = 48000.0;

    std::array<std::unique_ptr<Oversampler>, numOversamplers> mainOversamplers, keyOversamplers;
    std::array<int, numOversamplers> oversamplerLatencies {};

    juce::AudioBuffer<float> mainBuffer, keyBuffer;
    std::array<ChannelState, 2> channels;
    fancy::dsp::TruePeakLimiter limiter;

    // Phase 4 Wave 2: one Butterworth section per 12 dB/oct; the first is the 12 dB/oct one.
    std::array<fancy::dsp::SvfCoefficients, 4> highPassStages, lowPassStages;
    int activeHighPassSlope = slope12, activeLowPassSlope = slope12;

    Targets current;
    Config activeConfig, wantedConfig;
    int wantedStableSamples = 0;
    int holdSamples = 0;
    int activeLatency = 0;
    int preCompLength = 1, dryLength = 1;
    int preCompPosition = 0, dryPosition = 0;

    fancy::dsp::Ballistics ballistics;
    fancy::dsp::OpticalFollower opticalTimes; // Phase 4 Wave 2: its times (each channel keeps its own state)
    fancy::dsp::Ballistics upBallistics; // the lift's: the same times without Hold
    double rmsCoefficient = 1.0;
    double maxDetectorCoefficient = 1.0;

    fancy::dsp::Smoother threshold, slope, knee, makeup, rms, previewAmount, lowPassAmount, highPassAmount;
    fancy::dsp::Smoother logLowPass, logHighPass;
    fancy::dsp::Smoother wet, dry, output, bypass, limiterAmount, switchGain;

    // Phase 3 Q2.5.
    fancy::dsp::Smoother upThreshold, upSlope, maxLift, upFloor;
    fancy::dsp::Smoother drive, characterAmount, autoOffset;
    std::array<EqSmoothers, numDetectorBands> eqSmoothers;
    std::array<fancy::dsp::matched::Section, numDetectorBands> eqSections {};
    std::array<bool, numDetectorBands> eqActive {};
    std::array<int, numDetectorBands> eqShapes { bandLowShelf, bandBell, bandHighShelf, bandBell, bandBell, bandBell }; // the type designed (kept while Off fades out)
    int eqCountdown = 0;
    bool eqNeedsUpdate = false;
    bool eqSmoothing = false; // P6-COMP-3: some band's smoother still moves

    // P6-COMP-1: make-up's gain, kept while its dB value stays the same.
    double makeupGainDb = 0.0, makeupGainCached = 1.0;

    // P6-CORE-8 (revision 1): a cut that is fully off stops; it starts from rest when switched on.
    bool highPassResting = true, lowPassResting = true;

    // Phase 6 round 2 (revision 2).
    bool inputPathRunning = false;        // P6-COMP-S1: the feed-forward term's path ran last sample
    double crestCoefficient = 0.0;        // P6-COMP-S4: 300 ms
    fancy::dsp::Smoother follow;          // P6-COMP-S5

    int activeCharacter = characterOff;
    bool activeCharacterPost = true;
    double driveGain = 1.0;

    double longTermPower = 0.0, gatePower = 0.0;
    double longTermCoefficient = 0.0, gateCoefficient = 0.0;
    int autoCountdown = 0;

    // Phase 4 Wave 1.
    std::uint8_t markFor (double blockSample) noexcept;

    fancy::dsp::Smoother rangeLimit, removedAmount, removedMix;
    bool rangeOn = false;
    fancy::dsp::LevelHistoryRecorder history;
    Transport transport;
    fancy::dsp::TempoTrigger trigger; // Phase 4 Wave 2: Host sync
    int chunkOffset = 0;
    std::int64_t lastBeat = 0;
    bool haveLastBeat = false;

    std::array<std::atomic<float>, 2> gainReduction {};
    std::atomic<float> autoOffsetDisplay { 0.0f }, levelDisplay { -100.0f }, liftDisplay { 0.0f };
};
