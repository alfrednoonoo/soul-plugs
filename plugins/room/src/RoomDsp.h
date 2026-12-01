#pragma once

#include <fancy/dsp/Biquad.h>
#include <fancy/dsp/MatchedFilters.h>
#include <fancy/dsp/PitchShifter.h>
#include <fancy/dsp/Smoother.h>
#include <fancy/dsp/Svf.h>

#include <array>
#include <cstdint>
#include <limits>
#include <vector>

// Fancy Room's engine: a transcription of docs/research/room-model.py, with the same constants
// and the same order of operations (docs/room.md). Per sample:
//   input -> history (Pre-delay) -> early reflections ------------------------------+
//                                -> 4 all-passes per channel -> delay network ------+-> Low cut
//   -> High cut -> Width -> Ducking -> Wet, plus Dry -> Output, with the host's bypass.
//
// Every setting is applied per sample, and what's recomputed every 16 samples (modulation,
// line gains, filters) is on a grid of the absolute sample count, so block sizes never change
// the output.
class RoomDsp
{
public:
    enum Quality { eco, normal, high };

    // The defaults are the model's: wet only, at 0 dB. The processor sets Wet and Dry from its
    // parameters.
    struct Targets
    {
        double predelayMs = 12.0;
        double size = 0.55;        // 0 to 1
        double decay = 1.8;        // RT60, seconds
        double diffusion = 0.70;   // 0 to 1
        double mod = 0.25;         // 0 to 1
        double width = 1.0;        // -1 to 2
        double damping = 0.45;     // 0 to 1
        double lowCutHz = 150.0;
        double highCutHz = 9000.0;
        bool freeze = false;
        double ducking = 0.0;      // 0 to 1
        int quality = normal;
        double erGain = 1.0;
        bool monoSum = false;
        double wetGain = 1.0;
        double dryGain = 0.0;
        double outputGain = 1.0;
        bool bypass = false;

        // Phase 4 Wave 1 (docs/room.md). At these defaults the output is today's, to the bit.
        double modRate = 1.0;                               // 0.25 to 4, on every line's rate
        double eqLowHz = 200.0, eqLowDb = 0.0;              // the reverb EQ, after Low and High cut
        double eqMidHz = 1000.0, eqMidDb = 0.0, eqMidQ = 1.0;
        double eqHighHz = 6000.0, eqHighDb = 0.0;
        bool gate = false;                                  // gates the wet signal from the input
        double gateThresholdDb = -30.0, gateHoldMs = 80.0, gateDecayMs = 40.0;
        bool autoGain = false;                              // trims Wet as Size and Decay change

        // Phase 4 Wave 2 (docs/room.md, items 19 to 21). At these defaults the output is v1.7.0's.
        double lowDecay = 1.0;                              // 0.25 to 4: the lows decay for this x Decay
        double attackMs = 0.0;                              // 0 to 500: the late tail swells in
        bool duckSidechain = false;                         // Ducking keyed by the sidechain
        bool listenDucking = false;                         // plays what Ducking takes away (never saved)

        // Phase 4 Wave 3 (docs/room.md): Shimmer. At 0 the loop isn't run and the output is
        // v1.7.1's, to the bit.
        double shimmer = 0.0;                               // 0 to 1
        double shimmerRatio = 2.0;                          // the interval, as a frequency ratio
    };

    // Phase 4 Wave 3: the energy one late channel passes, for Shimmer's loop gain
    // (Shimmer x 0.9 / sqrt of it). From Auto gain's per-line energy, less the direct pass, times a
    // fit for the lines' correlation (docs/research/room-w3-prepush.py), so Shimmer 100 % passes
    // 0.70 to 0.81 of the energy round the loop at any Size, Decay and Quality.
    static double loopEnergy (double size, double decay, int numLines) noexcept;

    // Shimmer's loop guard now (1: not pulling down), for the tests.
    double getShimmerGuardGain() const noexcept { return shimmerGuard; }

    // Phase 4 Wave 1: the wet trim Auto gain applies, in dB, for a Size and Decay. 0 at the
    // defaults (Size 55 %, Decay 1.8 s). From the network's decay: each line's energy is
    // 1 / (1 - g^2), about fs T / (6 ln 10 d), so the tail's energy goes as Decay / line length.
    static double autoGainDb (double size, double decay) noexcept;

    // The gate's gain now, for the display and tests (1 open, 0 closed).
    double getGateGain() const noexcept { return gateGain; }

    // P6-ROOM-4: the smallest input level (a double, 0 or more) whose 20 log10 (max (level, 1e-9))
    // is over thresholdDb, found by bisection on the doubles with that same expression, so
    // `level >= smallestLevelOver (t)` decides as the dB compare does. NaN when no level is over it.
    static double smallestLevelOver (double thresholdDb) noexcept;

    static constexpr int maxLines = 16;
    static constexpr int erTaps = 16;
    static constexpr int modStep = 16;
    static constexpr double maxPredelayMs = 250.0;
    static constexpr double maxRate = 384000.0;
    static constexpr double maxAttackMs = 500.0;
    static constexpr int attackTaps = 16;
    static constexpr double lowShelfHz = 250.0;

    RoomDsp();

    void prepare (double sampleRate);
    void reset();

    void setTargets (const Targets& targets);

    // Jumps straight to the targets, for use before processing starts.
    void snapToTargets (const Targets& targets);

    // Phase 4 Wave 2: an optional sidechain keys Ducking when Duck from is Sidechain. Without
    // sidechain channels, Ducking reads the main input as before.
    void process (float* const* channels, int numChannels, int numSamples,
                  const float* const* sidechain = nullptr, int numSidechain = 0) noexcept;

    // Phase 4 Wave 2: the Attack taps' delays (fractions of Attack) and their weights, scaled to
    // keep the energy, for the tests.
    static double attackTapPosition (int index) noexcept { return (double) index / (attackTaps - 1); }
    static double attackTapWeight (int index) noexcept;

    // The reduction Ducking applies now, in dB, for the tests.
    double getDuckingDb() const noexcept { return duckEnvelope; }

    // Decision 3: Pre-delay + the longest reflection + 1.5 x Decay, which is where the tail is
    // 90 dB down, with about 10 dB to spare (docs/room.md).
    static double tailSeconds (double predelayMs, double size, double decay) noexcept;
    static double longestReflectionSeconds (double size) noexcept;

    // Size 0 to 1 as the factor on every delay length.
    static double sizeScale (double size) noexcept { return 0.25 + 0.75 * size; }

    // How many networks are running: 2 for up to 2 s after a Quality change (decision 4).
    int getNumRunningNetworks() const noexcept;
    int getActiveQuality() const noexcept;

    // One early reflection: its time at Size 100 % and its gain (the model's er_table).
    struct Tap
    {
        double ms = 0.0, gain = 0.0;
    };

    static Tap reflection (int channel, int index) noexcept;

private:
    struct Network
    {
        bool running = false, ringing = false, cubic = false;
        int numLines = 16;
        int mask = 0;
        int quality = normal;
        double inGain = 0.0, outGain = 0.0, hScale = 0.0;
        double ringFade = 1.0;
        int64_t ringSamples = 0;
        int quietSamples = 0;

        std::array<std::vector<float>, maxLines> lines;
        std::array<double, maxLines> lineMs {}, length {}, rate {}, phase {}, sign {}, g {}, bco {}, lp {}, v {}, m0 {}, m1 {};

        // Phase 4 Wave 1: keeps each line's sine continuous when Mod rate changes. 0 until it does.
        std::array<double, maxLines> modOffset {};

        // P6-ROOM-3: m1 is the next knot's m0 (the same expression), valid for this knot and Mod
        // rate; -1 when the lines' sines have been set up again.
        int64_t m1Knot = -1;
        double m1Rate = 0.0;

        // Phase 4 Wave 2: Low decay's first-order low shelf per line, after its damping.
        std::array<double, maxLines> shelfB0 {}, shelfB1 {}, shelfA1 {}, shelfState {};
    };

    void configure (Network& network, int quality);
    void clear (Network& network);
    void updateLengths (bool sizeRounded, bool predelayRounded) noexcept;
    void updateGains (Network& network) noexcept;
    void updateModulation (Network& network, int64_t knot) noexcept;
    void updateFilters() noexcept;
    void runKnot() noexcept;
    double runNetwork (Network& network, const double* diffused, double f, double t, double depth, double& lateRight) noexcept;
    void resetShimmer() noexcept; // Phase 4 Wave 3
    void switchQuality (int quality);
    void updateEq() noexcept;    // Phase 4 Wave 1
    void applyModRate() noexcept;

    double sampleRate = 48000.0;
    bool prepared = false;
    Targets targets;

    // History of the input, stereo-interleaved, for Pre-delay and the reflections.
    std::vector<float> history;
    int historyMask = 0;

    std::array<std::array<Tap, erTaps>, 2> reflections {};
    std::array<std::array<double, erTaps>, 2> reflectionOffset {};

    std::array<std::array<std::vector<float>, 4>, 2> allpass;
    std::array<std::array<double, 4>, 2> allpassLength {};
    int allpassMask = 0;

    std::array<Network, 2> networks;
    int activeNetwork = 0;

    std::array<fancy::dsp::Biquad, 2> lowCut, highCut;
    double lastLowLog = 0.0, lastHighLog = 0.0;

    int64_t sampleCount = 0;
    int64_t knotStart = 0;

    double predelaySamples = 0.0;
    double lastSize = -1.0, lastPredelay = -1.0;
    double lastDecay = -1.0, lastDamping = -1.0, gainsForScale = -1.0;
    double freezeAmount = 0.0;
    double freezeStep = 0.0;
    double duckEnvelope = 0.0, duckAttack = 0.0, duckRelease = 0.0; // the reduction in dB, and its smoothing
    double duckPeak = 0.0, duckPeakRelease = 0.0;
    int freezeRampSamples = 960;

    fancy::dsp::Smoother predelay, size, decay, diffusion, mod, width, damping, logLowCut, logHighCut,
        erGain, ducking, wet, dry, output, bypass;

    // Phase 4 Wave 1 ----------------------------------------------------------------------------

    // Mod rate: the multiplier the sines use now, moved to the smoothed value at each knot.
    fancy::dsp::Smoother modRate;
    double modRateNow = 1.0;

    // The reverb EQ: three bands per channel, each run only while its gain isn't settled at 0.
    struct EqBand
    {
        fancy::dsp::matched::Section coefficients;
        double s1[2] {}, s2[2] {};
        bool active = false;
    };

    std::array<EqBand, 3> eqBands;
    fancy::dsp::Smoother eqLogHz[3], eqGain[3], eqQ;
    std::array<double, 3> eqLastHz {}, eqLastGain {};
    double eqLastQ = -1.0;

    // The gate: open while the input is over the threshold, then after Hold, a linear fade over
    // Decay. It opens in 1 ms, and when switched off it opens and stays out of the path.
    double gateGain = 1.0, gateOpenStep = 1.0;
    int gateHoldCount = 0;
    // P6-ROOM-4: the gate's threshold as a level, worked out again only when it moves.
    double gateThresholdSeen = std::numeric_limits<double>::quiet_NaN(), gateOpenLevel = 0.0;

    // Auto gain's trim, as a gain, smoothed over 50 ms.
    fancy::dsp::Smoother autoTrim;

    // Phase 4 Wave 2 ----------------------------------------------------------------------------

    // Low decay: the shelves run while it isn't settled at x1.
    fancy::dsp::Smoother lowDecay;
    double lastLowDecay = -1.0;
    bool shelfActive = false;

    // Attack: 16 taps on the pre-delayed input, run while it isn't settled at 0.
    fancy::dsp::Smoother attack;
    std::array<double, attackTaps> attackWeight {};
    double attackWeightSum = 0.0;

    // Phase 4 Wave 3 ----------------------------------------------------------------------------

    // Shimmer: the late output, through copies of Low cut and High cut, a 200 Hz high-pass and the
    // pitch shifter, scaled by the loop gain and the guard, joins the next sample's diffuser
    // input. It runs while Shimmer isn't settled at 0.
    fancy::dsp::Smoother shimmerAmount;
    bool shimmerRunning = false;
    std::array<fancy::dsp::Biquad, 2> loopLowCut, loopHighCut;
    fancy::dsp::SvfCoefficients loopHighpass;
    std::array<fancy::dsp::Svf, 2> loopHighpassFilters;
    fancy::dsp::PitchShifter shifter;
    std::array<double, 2> shimmerPending {};
    double loopScale = 0.0;                    // 0.9 / sqrt (loopEnergy), at the knots
    double loopSize = -1.0, loopDecay = -1.0;
    int loopLines = 0;

    // The guard: the feedback's 50 ms RMS held under the input's peak 50 ms RMS, which is held
    // for Decay and then falls 60 dB per Decay.
    double shimmerRms = 0.0, shimmerAttack = 0.0, shimmerRelease = 0.0;
    double shimmerInput = 0.0, shimmerPeak = 0.0, shimmerFeedback = 0.0, shimmerGuard = 1.0;
    double shimmerLetGo = 1.0;
    int shimmerHold = 0, shimmerHoldLeft = 0;
};
