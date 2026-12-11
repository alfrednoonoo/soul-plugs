#pragma once

#include "Crossover.h"
#include <fancy/dsp/LinearCrossover.h>
#include <fancy/dsp/LinearCrossover2.h>

#include <fancy/dsp/Compression.h>
#include <fancy/dsp/MeterTap.h>
#include <fancy/dsp/ShelfCascade.h>
#include <fancy/dsp/Smoother.h>
#include <fancy/dsp/TruePeakLimiter.h>

#include <array>
#include <atomic>
#include <vector>

// See docs/multicomp.md.
class MultiCompDsp
{
public:
    enum Detector { mainLR, mainL, mainR, sideLR, sideL, sideR };
    enum Channel { stereo, left, right, mid, side };

    static constexpr double maxLookaheadMs = 10.0;

    static constexpr double infiniteRatio = 100.0;
    static constexpr double maxExpansionDb = 24.0;

    struct BandSpec
    {
        double topHz = 20000.0;
        double thresholdDb = 0.0, ratio = 2.0, kneeDb = 6.0;
        double attackMs = 10.0, releaseMs = 120.0, rmsMs = 5.0, gainDb = 0.0;
        bool active = true, solo = false, autoMakeup = false, autoRelease = true, feedback = false, sidechain = false;

        // Phase 2.1 U: upward compression, off by default.
        bool upward = false;
        double upThresholdDb = -40.0, upRatio = 2.0, maxLiftDb = 12.0, floorDb = -70.0;

        // Phase 3 Q2.6: the channel the band compresses (Channel); the other one passes.
        int channel = stereo;

        // Phase 4 Wave 1 (docs/multicomp.md): out of the sum entirely. Off is the band as it was.
        bool mute = false;

        // Phase 4 Wave 2 (items 23 and 24). The band's own lookahead; below 0 it takes the
        // Targets' lookaheadMs, as before Wave 2. And its detector EQ, on the detector only: a
        // 24 dB/oct high-pass (at or below detectorOffHpHz it's off), a 24 dB/oct low-pass (at or
        // above detectorOffLpHz it's off) and a tilt in dB/oct around the band's centre.
        double lookaheadMs = -1.0;
        double detectorHpHz = 20.0, detectorLpHz = 20000.0, detectorTilt = 0.0;

        // Phase 6 round 2 (docs/phase6-design/multicomp.md). S6: the detector also hears the peak
        // less Crest dB (at crestOffDb or above, off); S7: the threshold rises by Adaptive x the band
        // below's overshoot (0 to 1); S8: the Optical follower. Off, 0 and false are the band as it
        // was, to the bit.
        double crestDb = 24.0, adaptive = 0.0;
        bool optical = false;
    };

    static constexpr double detectorOffHpHz = 20.0, detectorOffLpHz = 20000.0, maxTilt = 6.0;

    // Phase 6 round 2. S1: the hold is half the period of the band's lower crossover (band 1:
    // lowestHoldHz). S6: Crest's top is Off, the peak falls over crestReleaseMs. S7: the rise is
    // capped at maxAdaptiveDb.
    static constexpr double lowestHoldHz = 31.0, crestOffDb = 24.0, crestReleaseMs = 30.0, maxAdaptiveDb = 12.0;

    // S1: the hold for band b, in ms, with these crossovers (Hz, the band's lower one at b - 1).
    static double holdMsFor (int band, const double* crossovers) noexcept;

    struct Targets
    {
        std::array<BandSpec, multicomp::maxBands> bands {};
        int numBands = 4;
        int detector = mainLR;
        multicomp::CrossoverType crossover = multicomp::CrossoverType::lr24;
        double wetGain = 1.0, dryGain = 0.0, outputGain = 1.0;
        bool limitOutput = false, attack90 = false, bypass = false;

        // Phase 2.1 U: scale every band's gain change, and its attack and release.
        double depth = 1.0, time = 1.0;

        // Phase 3 Q2.6.
        double lookaheadMs = 0.0;

        // Phase 4 Wave 2 (item 25): with perCrossoverSlopes, the LR types use each crossover's own
        // slope (steepSlopes, true for LR 48); without, every crossover follows the type, as before.
        bool perCrossoverSlopes = false;
        std::array<bool, multicomp::maxCrossovers> steepSlopes {};

        // Phase 6 (P6-CORE-1): the instance's DSP revision, from the processor. 0 is the v1.7.4
        // engine; 1 adds P6-MULTICOMP-9 (feedback detection before the band's Gain and make-up);
        // 2 runs Linear phase on LinearCrossover2 (step 4: MULTICOMP-6, 7, 8 and S2); 3 (Phase 6
        // round 2) holds each band through its lowest cycle (S1) and adds the feed-forward term to
        // Feedback detect (S4).
        int dspRevision = 0;
    };

    static constexpr int latestDspRevision = 3;

    // The upward part of a band's static curve, in dB, before ballistics and Depth: the lift
    // for a level, with the Up threshold clamped to the Threshold, Max lift and the Floor fade.
    static double liftFor (double levelDb, double thresholdDb, const BandSpec& band) noexcept;

    // The band's whole static curve, in dB of gain change, as the transfer-curve display draws it.
    static double staticChangeDb (double levelDb, const BandSpec& band, double depth) noexcept;

    // The gain computer's slope. Above 1:1 it's positive, and below it's negative.
    static double slopeFor (double ratio) noexcept;

    // Estimated from the settings alone, so it can't pump. See docs/multicomp.md.
    static double autoMakeupDb (const BandSpec& band) noexcept;

    void prepare (double sampleRate);
    void reset();

    void setTargets (const Targets& targets) noexcept;

    // Jumps straight to the targets, for use before processing starts.
    void snapToTargets (const Targets& targets) noexcept;

    void process (float* const* main, int numMain, const float* const* sidechain, int numSidechain, int numSamples) noexcept;

    int getLatencySamples() const noexcept { return activeLatency; }

    // Worker thread, or inline in an offline render. Designs the linear-phase filters when
    // the crossovers have moved.
    void updateLinearDesign (const Targets& targets) noexcept;

    // Whether the linear-phase crossover design is behind these settings.
    bool isDesignPending (const Targets& targets) const noexcept;

    // Runs the design inline, so an offline render is repeatable.
    void setSynchronousDesign (bool shouldBeSynchronous) noexcept { synchronousDesign = shouldBeSynchronous; }

    // Largest gain reduction since the last call, as a positive number of dB.
    float takeGainReduction (int band) noexcept { return bandStates[(size_t) band].gainReduction.exchange (0.0f, std::memory_order_relaxed); }

    fancy::dsp::MeterTap& getBandInput (int band) noexcept { return bandStates[(size_t) band].input; }

    // Phase 4 Wave 2 (item 26): every band's gain reduction, one column per 3 s / 952 (each the
    // largest reduction in its span, in dB), for the GR history view. Recorded only while an
    // editor turns it on; one reader.
    static constexpr int historyColumns = 952;
    static constexpr double historySeconds = 3.0;

    struct HistoryColumn
    {
        std::array<float, multicomp::maxBands> reductionDb {};
    };

    void setHistoryActive (bool shouldRecord) noexcept { historyActive.store (shouldRecord, std::memory_order_relaxed); }
    int popHistory (HistoryColumn* destination, int maxColumns) noexcept;

private:
    static constexpr int maxChunk = 128;

    struct Config
    {
        int bands = 4;
        multicomp::CrossoverType crossover = multicomp::CrossoverType::lr24;
        bool limiter = false;
        int lookahead = 0; // samples: the largest band's, which the audio waits
        unsigned steepMask = 0; // Phase 4 Wave 2: LR 48 crossovers, bit per crossover
        bool newLinear = false; // Phase 6 step 4: Linear phase on LinearCrossover2 (revision 2)

        bool operator== (const Config&) const = default;
    };

    struct BandState
    {
        fancy::dsp::Smoother threshold, slope, knee, gainDb, rms, activeMix, soloGain;
        fancy::dsp::Smoother upThreshold, upSlope, maxLift, floor, depth;
        fancy::dsp::Ballistics ballistics;
        fancy::dsp::EnvelopeFollower follower, upFollower;

        double meanSquare[2] {};
        double previousOutput[2] {};
        double rmsCoefficient = 1.0;
        double lastAttack = -1.0, lastRelease = -1.0, lastTime = -1.0;
        bool lastAuto = false, lastAttack90 = false;

        std::atomic<float> gainReduction { 0.0f };
        fancy::dsp::MeterTap input;

        // Phase 4 Wave 2 (item 23): the detector's source, waiting (largest lookahead - own).
        std::array<std::vector<double>, 2> detectorRing;

        // Phase 4 Wave 2 (item 24): the detector EQ. Frequencies are smoothed in log Hz.
        fancy::dsp::Smoother logHp, logLp, tilt;
        std::array<fancy::dsp::SvfCoefficients, 2> hpSections {}, lpSections {};
        std::array<std::array<fancy::dsp::Svf, 2>, 2> hpFilters {}, lpFilters {}; // [channel][section]
        bool hpOn = false, lpOn = false, tiltOn = false;
        double tiltB0 = 1.0, tiltB1 = 0.0, tiltA1 = 0.0;
        std::array<double, 2> tiltX {}, tiltY {};
        double tiltBottomHz = 0.0, tiltTopHz = 0.0, tiltDesigned = 0.0;

        // P6-MULTICOMP-1: below quietBelow (a mean square) the static curve gives exactly 0 for
        // these settled values, so the level's log10 isn't needed. quietSlope -1 is "not yet
        // computed" (the curve's slope is never negative), and quietBelow 0 skips nothing.
        double quietThresholdDb = 0.0, quietSlope = -1.0, quietKneeDb = 0.0;
        double quietBelow = 0.0;

        // P6-MULTICOMP-5: the right channel's detector EQ was skipped (a mono bus), so its state
        // is the left's to copy before it runs again.
        bool rightEqBehind = false;

        // Phase 6 round 2. S1: the hold in force (ms). S4: the band's input through its own copy of
        // the detector EQ and RMS. S6: the peak follower. S8: the Optical follower.
        double holdMs = -1.0;
        std::array<std::array<fancy::dsp::Svf, 2>, 2> inputHp {}, inputLp {};
        std::array<double, 2> inputTiltX {}, inputTiltY {};
        double inputMeanSquare[2] {};
        double peak = 0.0;
        fancy::dsp::OpticalFollower optical;
    };

    double* bandBuffer (std::vector<double>& buffer, int band, int channel) noexcept { return buffer.data() + (band * 2 + channel) * maxChunk; }

    void processChunk (float* const* main, int numMain, const float* const* sidechain, int numSidechain, int offset, int numSamples) noexcept;
    void compressBand (int band, int numSamples, bool keyAvailable, bool mono) noexcept;
    bool monoSafe (int numMain) const noexcept;
    int bandLookahead (int band) const noexcept;
    void updateDetectorEq (int band, bool force) noexcept;
    void designTilt (BandState& state, double tilt, double bottomHz, double topHz) noexcept;
    void updateConfig (int numSamples) noexcept;
    void applyConfig (const Config& config) noexcept;
    void pushCrossovers() noexcept;
    bool needsKey() const noexcept;
    Config configFor (const Targets& targets) const noexcept;
    int latencyOf (const Config& config) const noexcept;
    void resetCore() noexcept;

    double sampleRate = 48000.0;

    multicomp::MinPhaseCrossover mainCrossover, keyCrossover;
    fancy::dsp::LinearCrossover linearCrossover;
    fancy::dsp::LinearCrossover2 linearCrossover2; // revision 2 (Phase 6 step 4)
    fancy::dsp::TruePeakLimiter limiter;

    std::array<BandState, multicomp::maxBands> bandStates;

    std::vector<double> bands, keyBands;
    std::vector<float> inputs[4];
    std::vector<float> bypassDelay[2];
    std::vector<double> wetMix[2], dryMix[2];

    Targets current;
    Config activeConfig, wantedConfig;
    int wantedStableSamples = 0, holdSamples = 0;
    int activeLatency = 0;
    int bypassLength = 1, bypassPosition = 0;

    std::array<double, multicomp::maxCrossovers> crossoverHz {};
    std::array<double, multicomp::maxCrossovers> designedHz {};
    int designedBands = 0;
    std::atomic<bool> designNeeded { true };
    bool synchronousDesign = false;

    fancy::dsp::Smoother wet, dry, output, bypass, limiterAmount, switchGain;

    // Phase 4 Wave 2: Dynamic phase. Each band's gain per sample, on L/R (Stereo, Left and Right
    // bands) and on M/S (Mid and Side bands), for the shelf cascades; and the blend to the LR 24
    // bands while a band is soloed or muted (Decision 2 A).
    bool isDynamic() const noexcept { return activeConfig.crossover == multicomp::CrossoverType::dynamic; }
    void processDynamic (int numSamples, int lookahead, bool mono) noexcept;

    // P6-MULTICOMP-5: the last chunk ran the right channel's crossover and shelves as a copy.
    bool monoActive = false;

    // P6-MULTICOMP-5: the right channel's state is the left's (from a reset, while every chunk
    // since took the mono path). After a stereo chunk it differs, and goes on feeding the left
    // (the louder channel's level, the linked limiter) until it settles, which an IIR state never
    // does to the bit; so the mono path waits for the next reset.
    bool rightInSync = true;

    std::vector<double> gainsLR, gainsMS; // (band * 2 + channel) * maxChunk
    std::array<fancy::dsp::ShelfCascade<multicomp::maxBands>, 2> cascadeLR, cascadeMS;
    std::vector<double> dynamicOut[2];
    fancy::dsp::Smoother bandPath; // 0 dynamic, 1 the LR 24 bands
    std::array<double, multicomp::maxCrossovers> shelfHz {};
    int shelfCount = -1;

    // Phase 6 round 2 (S7): each band's overshoot over its threshold per sample (dB, 0 under it),
    // band * maxChunk + sample, for the band above's Adaptive. S6: Crest's peak release.
    std::vector<double> overshoots;
    double crestRelease = 1.0;

    // Phase 3 Q2.6: the bands' audio waits Lookahead behind their detectors.
    std::array<std::array<std::vector<double>, 2>, multicomp::maxBands> lookaheadRings;
    int lookaheadLength = 1, lookaheadPosition = 0;

    // Phase 4 Wave 2 (item 26): the GR history's audio side.
    static constexpr int historyCapacity = 4096;
    void recordHistory (int numSamples) noexcept;

    std::atomic<bool> historyActive { false };
    bool recordingHistory = false;
    std::vector<double> historyReduction; // band * maxChunk + sample
    std::vector<HistoryColumn> historyFifo;
    std::atomic<int> historyWrite { 0 }, historyRead { 0 };
    HistoryColumn historyCurrent;
    double historyPosition = 0.0, samplesPerHistoryColumn = 1.0;
};
