#pragma once

#include <fancy/dsp/Detector.h>
#include <fancy/dsp/Smoother.h>
#include <fancy/dsp/Svf.h>

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

// Fancy TS's signal path. See docs/ts.md; modelled in docs/research/ts-model.py.
//
//   detector (Main, Sidechain, Mid or Side) -> Highpass, Lowpass -> peak envelope (dB)
//   -> fast and slow followers (transient amount a) and the peak memory (sustain amount s)
//   gain dB = Attack x a + Sustain x s x window - Pump x 12 dB x p x (1 - a)
//   audio -> Lookahead delay -> gain (Stereo, Mid only or Side only) -> [Clip output, oversampled]
//   -> Wet, plus the dry path delayed to match -> Output, with the host's bypass.
class TsDsp
{
public:
    enum Contour { sharp, medium, smooth };
    enum Detector { mainLR, sidechainLR, mid, side };
    enum Channels { stereo, midOnly, sideOnly };
    enum Oversampling { osOff, os2, os4 };

    static constexpr int numLookaheads = 4;
    static constexpr std::array<double, numLookaheads> lookaheadMs { 0.0, 1.0, 2.0, 5.0 };
    static constexpr double floorDb = -90.0;   // below this the amounts fade to nothing

    struct Targets
    {
        double attackDb = 0.0, speedMs = 8.0, sustainDb = 0.0, lengthMs = 180.0;
        double pump = 0.0;          // 0 to 1
        double sensitivity = 0.6;   // 0 to 1
        double highpassHz = 20.0, lowpassHz = 20000.0;
        bool highpassOn = false, lowpassOn = false;
        int contour = medium;
        int detector = mainLR;
        int channels = stereo;
        bool link = true, clip = false;
        int lookahead = 0;          // index into lookaheadMs
        int oversampling = os2;
        double deadbandDb = 1.0;
        double wetGain = 1.0, dryGain = 0.0, outputGain = 1.0;
        bool listen = false, bypass = false;

        // Phase 6 round 2 (docs/phase6-design/ts.md), appended parameters, at any revision.
        // Attack focus: Attack acts only above this frequency (TS-S2); 0 is Off, the whole sound.
        double attackFocusHz = 0.0;
        int clipCurve = 0;          // TS-S3: standardCurve or softCurve

        // Phase 6 (P6-CORE-1): the instance's DSP revision, from the processor. 0 is the v1.7.4
        // engine (projects saved before Phase 6); 1 adds P6-TS-5 (P6-CORE-8); 2 (round 2) the
        // envelope's 25 ms hold (P6-TS-1), Dry in phase with the oversampled Clip (P6-TS-6) and a
        // negative Sustain that never lets the tail rise (P6-TS-S1).
        int dspRevision = 0;
    };

    static constexpr int latestDspRevision = 2;

    // Phase 6 round 2, P6-TS-S1: the build switch between the note's candidates until their ABX.
    // On, B: the cut follows the decay and is held, so the tail decays Sustain dB lower. Off, A:
    // the cut lets go no faster than the level falls.
    static constexpr bool negativeSustainHeld = false; // A/B variant build: candidate A (branch ab-variants-ts-ds, never merged)

    enum ClipCurve { standardCurve, softCurve };
    static constexpr double envelopeHoldMs = 25.0;      // P6-TS-1
    static constexpr double growingAgainDb = 6.0;       // P6-TS-S1: a sound coming in without a hit

    TsDsp();

    void prepare (double sampleRate);
    void reset();

    void setTargets (const Targets& targets) noexcept { current = targets; }
    void snapToTargets (const Targets& targets) noexcept;

    // sidechain may be null. Any block size.
    void process (float* const* channels, int numChannels, const float* const* sidechain, int numSidechain, int numSamples) noexcept;

    // The latency of the setting in use: Lookahead, plus the oversampler's while Clip output is
    // on (Decision 2 A). It changes during process() when those do.
    int getLatencySamples() const noexcept { return latencyFor (active); }
    int latencyFor (int lookahead, bool clip, int oversampling) const noexcept;

    // The clip curve (Fancy Limit's): linear to 6 dB under 1.0, then a knee that meets it flat.
    static double softClip (double x) noexcept;

    // P6-TS-S3's Soft curve: the same knee as a cubic, y = k + (1 - k)(1 - (1 - t)^3), flat from
    // +6.0 dBFS; slope 1 at the knee and 0 at the top, as Standard's.
    static double softerClip (double x) noexcept;

    // The display's columns: input and output peaks and the gain applied, in dB, and whether a
    // hit started in the column. Lock-free.
    struct HistoryColumn
    {
        float inputDb, outputDb, gainDb;
        bool hit;
    };

    static constexpr double historySeconds = 3.0;
    void setHistoryColumns (int columns) noexcept { historyColumns.store (std::max (1, columns), std::memory_order_relaxed); }
    int popHistory (HistoryColumn* destination, int maxColumns) noexcept;

    bool isSidechainMissing() const noexcept { return sidechainMissing.load (std::memory_order_relaxed); }

private:
    static constexpr int maxChunk = 256;
    static constexpr int historyCapacity = 4096;
    using Oversampler = juce::dsp::Oversampling<float>;

    struct Active
    {
        int lookahead = 0;
        bool clip = false;
        int oversampling = os2;
    };

    int latencyFor (const Active& a) const noexcept { return latencyFor (a.lookahead, a.clip, a.oversampling); }

    // One detector's followers (two when the channels aren't linked).
    struct Follower
    {
        double envelope = 0.0;
        double fast = -200.0, slow = -200.0, peak = -200.0;
        double pump = 0.0;
        long long since = 1LL << 40;
        bool inHit = false;

        // Revision 2: the envelope's hold (P6-TS-1), and a negative Sustain's cut (P6-TS-S1): the
        // held cut (B), the last sustain term and fast level (A), and the lowest fast level
        // since the hit.
        int holdLeft = 0;
        double cut = 0.0, lastSustainDb = 0.0, lastFast = -200.0, trough = 200.0;
    };

    struct FollowerGain
    {
        double totalDb, attackDb;   // the attack part on its own, for Attack focus
    };

    void processChunk (float* const* channels, int numChannels, const float* const* sidechain, int numSidechain, int offset, int numSamples) noexcept;
    FollowerGain gainDbFor (Follower& follower, double level, double attackDb, double sustainDb, double pump, bool revision2, bool& hitStarted) noexcept;
    void updateCoefficients() noexcept;
    void clearDelays() noexcept;
    void pushHistory (float inputDb, float outputDb, float gainDb, bool hit) noexcept;
    double filterDetector (fancy::dsp::DetectorFilter& detector, double in, double highBlend, double lowBlend, bool revised) noexcept;

    double rate = 48000.0;
    Targets current;
    Active active;
    int holdOffSamples = 0;

    fancy::dsp::DetectorFilter detectors[2];
    fancy::dsp::SvfCoefficients highpassCoefficients, lowpassCoefficients;
    Follower followers[2];

    // Per-sample coefficients, from the current Speed and Length.
    double envelopeRelease = 0.0, fastAttack = 0.0, fastRelease = 0.0, slowAttack = 0.0, slowRelease = 0.0;
    double peakFall = 0.0, lengthSamples = 1.0;
    int holdSamples = 0;
    double letGoPerSample = 1.0;
    double lastSpeedMs = -1.0, lastLengthMs = -1.0;

    fancy::dsp::Smoother attack, sustain, pump, highpassBlend, lowpassBlend, wet, dry, output, bypass, listen, switchGain;

    // P6-TS-S2: Attack focus's first-order high-pass, per channel or on the Mid or Side path; its
    // frequency (log2 Hz) and its blend in from Off are smoothed.
    fancy::dsp::Smoother focusLog2Hz, focusBlend;
    double focusX[2] {}, focusY[2] {};
    double focusCoefficientLog2Hz = -1.0, focusFeedback = 0.0, focusGain = 1.0;

    // The input, read at Lookahead for the shaped path and at the full latency for the dry path
    // (P6-TS-4: one ring; v1.7.4 kept the same samples in two).
    std::array<std::vector<float>, 2> audioRing;
    int ringSize = 1, ringMask = 0;
    long long now = 0;

    std::array<std::unique_ptr<Oversampler>, 2> oversamplers;   // 2x, 4x
    std::array<int, 2> oversamplerLatency {};
    std::array<std::array<float, maxChunk>, 2> shaped {}, delayedDry {};

    // P6-TS-6 (revision 2): Dry through an oversampler of the same kind as the Clip's, up and
    // straight back down, so it has the wet's phase. Only while Clip is oversampled and Dry or
    // Listen is in use; matchedDry is then what Dry and Listen mix with (bypass keeps delayedDry).
    std::array<std::unique_ptr<Oversampler>, 2> dryOversamplers;
    std::array<std::array<float, maxChunk>, 2> matchedDry {};
    bool matchedDryRunning = false;

    // History. P6-TS-2: the input and output columns keep their linear peaks and convert them to
    // dB once, which gives the same values, since the conversion never falls as the level rises.
    std::atomic<int> historyColumns { 480 };
    int columnFill = 0;
    double columnInput = 0.0, columnOutput = 0.0;
    float columnGain = 0.0f;

    // P6-TS-4: while the two detectors have had the same input since the last reset, so their
    // states are the same and one can stand for both.
    bool detectorsInSync = true;

    // P6-CORE-8 (revision 1): a cut that sat fully off restarts from rest when it comes back.
    bool highpassRested = false, lowpassRested = false;
    bool columnHit = false;
    std::vector<HistoryColumn> history = std::vector<HistoryColumn> ((size_t) historyCapacity);
    std::atomic<int> historyWrite { 0 }, historyRead { 0 };

    double silentSidechainSeconds = 0.0;
    std::atomic<bool> sidechainMissing { false };
};
