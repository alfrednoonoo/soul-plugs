#pragma once

#include <fancy/dsp/Detector.h>
#include <fancy/dsp/MeterTap.h>
#include <fancy/dsp/MinPhaseCrossover.h>
#include <fancy/dsp/Smoother.h>
#include <fancy/dsp/Svf.h>
#include <fancy/dsp/TempoTrigger.h>

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <limits>
#include <vector>

// See docs/gate.md.
class GateDsp
{
public:
    // Host sync (Phase 4 Wave 2) is appended, so stored indices keep their meaning.
    enum Detector { mainLR, mainL, mainR, sideLR, sideL, sideR, mid, side, hostSync };
    enum Light { lightClosed, lightOpen, lightHold };

    static constexpr double lookaheadMs = 50.0;
    static constexpr double rangeFloorDb = -80.0;    // at or below this, Range is -inf
    static constexpr double curveFloorDb = -120.0;   // where a -inf Range's curve runs to
    static constexpr double lowpassOffHz = 22000.0, highpassOffHz = 20.0;

    // Ratio at or above this is the gate's own open/close fade (Phase 4 Wave 1).
    static constexpr double infiniteRatio = 100.0;
    static constexpr int maxIncomingNotes = 256;

    // Phase 4 Wave 3 (docs/gate.md, "multiband gating", decisions A): up to three bands, each
    // gated on its own band of the detector.
    static constexpr int maxBands = 3;

    struct Targets
    {
        double thresholdDb = -40.0, hysteresisDb = -6.0;
        double preOpenMs = 5.0, attackMs = 0.5, holdMs = 20.0, releaseMs = 100.0;
        double rangeDb = -200.0, rmsMs = 0.0;
        double lowpassHz = lowpassOffHz, highpassHz = highpassOffHz;
        int detector = mainLR;
        bool lookahead = false, preview = false, duck = false, link = true;
        double wetGain = 1.0, dryGain = 0.0, noiseGain = 0.0, outputGain = 1.0;
        bool midi = false, velocityFromLevel = false;
        int note = 69, channel = 1;
        double velocityWindowMs = 2.0;
        bool bypass = false;

        // Phase 4 Wave 1 (docs/gate.md). The defaults are the gate as it was, to the bit.
        bool midiIn = false;
        double ratio = infiniteRatio;
        double deBleed = 0.0;   // 0 to 1

        // Phase 4 Wave 2: Host sync's grid step in beats (1 is a quarter note) and the pulse's
        // length as a share of the step.
        double syncStepBeats = 0.5;
        double syncShape = 0.5;

        // Phase 4 Wave 2, v1.7.1: the Transient detector (item 11) and Upward mode (item 12).
        // Level and Gate or Duck are the gate as it was, to the bit.
        bool transient = false;
        double riseDb = 8.0;
        bool upward = false;
        double boostDb = 4.0, upRatio = 1.5;

        // Phase 4 Wave 3: multiband gating. One band skips the split, so it's the gate as it was,
        // to the bit. Each band's threshold is an offset from thresholdDb, and its Range a share
        // (0 to 1) of rangeDb's depth.
        int bands = 1;
        bool crossoverLr48 = false;
        std::array<double, maxBands - 1> crossoverHz { 250.0, 2500.0 };
        std::array<double, maxBands> bandOffsetDb { 0.0, 6.0, 6.0 };
        std::array<double, maxBands> bandDepth { 1.0, 1.0, 1.0 };

        // Phase 6 (P6-CORE-1): the instance's DSP revision, from the processor. 0 is the v1.7.4
        // engine (projects saved before Phase 6); 1 adds P6-GATE-2 and 3 and P6-CORE-8; 2 (Phase 6
        // round 2, docs/phase6-design/gate.md) adds GATE-S1, S2, S3 and GATE-8.
        int dspRevision = 0;

        // Phase 6 round 2, appended. The defaults are the gate as it was, to the bit, in any revision.
        double kneeDb = 0.0;                       // GATE-S5: the expander's soft knee
        double hitDecay = 0.0;                     // GATE-10: 0 to 1
        int detectorSlope = 12;                    // GATE-11: 12, 24 or 48 dB/oct
        double lookaheadLengthMs = lookaheadMs;    // GATE-14: 50 or 10 ms
    };

    static constexpr int latestDspRevision = 2;

    // P6-GATE-2 (revision 1): the machine and the expander hear the largest mean square of this
    // long, which bridges the zero crossings of |x|^2 down to 20 Hz. Hold is shortened by as much.
    static constexpr double heldLevelMs = 25.0;

    // P6-GATE-7: the smallest mean square whose level, as DetectorFilter::toDb gives it, is at or
    // over thresholdDb, found by bisection over the doubles: "ms >= it" is the dB test to the bit.
    // NaN if none is. Not for every sample: up to 64 log10 calls.
    static double smallestMeanSquareAt (double thresholdDb) noexcept;

    // The crossovers as the band stage uses them for this many bands: in order, 1/3 octave apart.
    static std::array<double, maxBands - 1> sanitisedCrossovers (const Targets& targets, int bands) noexcept;

    // Phase 4 Wave 2: the host's position at the start of the next block, for Host sync.
    void setTransport (const fancy::dsp::TempoTrigger::Position& position) noexcept { trigger.setPosition (position); }
    bool syncHasHostTempo() const noexcept { return trigger.hasHostTempo(); }

    // The notes that arrived this block, for the MIDI trigger: sample offset and on or off.
    struct IncomingNote
    {
        int offset;
        bool on;
        float velocity = 1.0f;   // Phase 6 round 2 (GATE-10): 0 to 1, Hit decay's level for the MIDI trigger
    };

    // Call before process(), each block. Copies at most maxIncomingNotes.
    void setIncomingNotes (const IncomingNote* notes, int count) noexcept;

    // One open, closed, attack, hold and release cycle. See "State machine" in docs/gate.md.
    struct Machine
    {
        enum State { closed, opening, open, hold, closing };
        enum Event { none, opened, retriggered, shut };

        Event step (double levelDb, double openDb, double closeDb, double attackStep, double releaseStep, int holdSamples) noexcept
        {
            return stepOver (levelDb >= openDb, levelDb >= closeDb, attackStep, releaseStep, holdSamples);
        }

        // The same with the two comparisons made by the caller (P6-GATE-7: in the linear domain).
        Event stepOver (bool overOpen, bool overClose, double attackStep, double releaseStep, int holdSamples) noexcept;

        // Phase 4 Wave 2: the Transient detector's machine. A hit opens it (or re-opens it, from
        // where it is); it holds for Hold once fully open, then closes over Release, whatever the level.
        Event stepTransient (bool hit, double attackStep, double releaseStep, int holdSamples) noexcept;
        void reset() noexcept { state = closed; position = 0.0; holdLeft = 0; armed = true; }

        State state = closed;
        double position = 0.0;  // 0 closed, 1 open
        int holdLeft = 0;
        bool armed = true;
    };

    // -60 to 0 dBFS onto 1 to 127.
    static int velocityFor (double peakDb) noexcept;

    // How late a note-on is, in ms, for these settings. Zero when it's on time.
    static double noteLatenessMs (const Targets& targets) noexcept;

    void prepare (double sampleRate);
    void reset();

    void setTargets (const Targets& targets) noexcept;
    void snapToTargets (const Targets& targets) noexcept;

    // midi may be null. Events land on the samples where they're heard.
    void process (float* const* main, int numMain, const float* const* sidechain, int numSidechain, int numSamples, juce::MidiBuffer* midi) noexcept;

    int getLatencySamples() const noexcept { return activeLookahead ? activeLength : 0; }

    // For the editor, all lock-free.
    int getLight() const noexcept { return light.load (std::memory_order_relaxed); }
    float takeReduction() noexcept { return reduction.exchange (0.0f, std::memory_order_relaxed); }
    bool isSidechainMissing() const noexcept { return sidechainMissing.load (std::memory_order_relaxed); }

    // Phase 4 Wave 3: the bands in use, each band's largest attenuation in dB since the last call,
    // and whether it's open (anything but closed).
    int getActiveBands() const noexcept { return shownBands.load (std::memory_order_relaxed); }
    float takeBandReduction (int band) noexcept { return bandReductions[(size_t) band].exchange (0.0f, std::memory_order_relaxed); }
    bool isBandOpen (int band) const noexcept { return bandOpen[(size_t) band].load (std::memory_order_relaxed); }

    struct HistoryColumn
    {
        float levelDb, gainDb;
    };

    // One column every columnSeconds. Returns how many were copied.
    static constexpr double historySeconds = 3.0;
    void setHistoryColumns (int columns) noexcept { historyColumns.store (std::max (1, columns), std::memory_order_relaxed); }
    int popHistory (HistoryColumn* destination, int maxColumns) noexcept;

private:
    static constexpr int maxQueuedEvents = 64;
    static constexpr int historyCapacity = 4096;

    struct QueuedEvent
    {
        std::int64_t time;
        bool on;
        int note, channel, velocity;
    };

    void clearRings() noexcept;
    void updateFilters() noexcept;
    double gainFor (double position, int band, bool rising) noexcept;

    // Phase 6 round 2 (GATE-S1, S3): a band's curve in revision 2, its Range in dB and what is taken
    // off it so -inf shuts to exact 0; and its floor, the gain when shut.
    void revisedCurve (int band, double& rangeDb, double& subtract) const noexcept;
    double revisedFloor (int band) const noexcept;
    void reopenFromRelease (Machine& machine, int band) noexcept;

    // GATE-11: the detector's Highpass and Lowpass as Butterworth cascades, and GATE-8's
    // complementary outputs (what lies below the Highpass and above the Lowpass).
    double filterSteep (int ch, double in, double highBlend, double lowBlend, bool complement, double& below, double& above) noexcept;
    int lengthFor (const Targets& targets) const noexcept;
    void resetBands() noexcept;
    void configureCrossovers (const Targets& targets, int bands, bool snap) noexcept;
    void schedule (std::int64_t time, bool on, int velocity) noexcept;
    void flushEvents (juce::MidiBuffer* midi, std::int64_t blockStart, int numSamples) noexcept;
    void midiEvent (Machine::Event event, std::int64_t detectorTime) noexcept;
    void pushHistory() noexcept;
    double filterDetector (fancy::dsp::DetectorFilter& detector, double in, double highBlend, double lowBlend, bool revised) noexcept;

    double rate = 48000.0;
    Targets current;

    // Phase 4 Wave 1.
    std::array<IncomingNote, maxIncomingNotes> incomingNotes {};
    int numIncomingNotes = 0;
    int heldNotes = 0;
    double expanderDb[maxBands][2] {};
    fancy::dsp::DetectorFilter bleedLevels[2];

    // Phase 4 Wave 2: Host sync's pulse.
    fancy::dsp::TempoTrigger trigger;

    // Phase 4 Wave 2, v1.7.1: the Transient detector's level and its own average, linear, per
    // machine; and Upward's boost in dB, with its hold, per channel. upBlend fades the curve between
    // Gate or Duck and Upward when Mode changes.
    // Phase 4 Wave 3: all of these are per band.
    double transientLevel[maxBands][2] {}, transientAverage[maxBands][2] {};
    bool transientArmed[maxBands][2] {};
    double boostDb[maxBands][2] {}, heldBoostDb[maxBands][2] {};
    int boostHoldLeft[maxBands][2] {};
    fancy::dsp::Smoother upBlend;

    int lookaheadSamples = 2400;   // the ring's 50 ms
    int activeLength = 2400;       // Phase 6 round 2 (GATE-14): the lookahead in use
    bool activeLookahead = false;
    int ringSize = 1, ringMask = 0;
    std::vector<float> audioRing[2], filteredRing[2], gainRing[maxBands][2], openRing;
    std::vector<float> bandRing[maxBands][2];   // Phase 4 Wave 3: each band's audio, at two bands or more
    int holdOffSamples = 0;

    fancy::dsp::DetectorFilter detectors[maxBands][2];
    fancy::dsp::SvfCoefficients highpassCoefficients, lowpassCoefficients;
    fancy::dsp::Smoother logHighpass, logLowpass, highpassBlend, lowpassBlend, rms;
    double rmsCoefficient = 1.0;

    Machine machines[maxBands][2];
    double cachedPosition[maxBands][2] {}, cachedGain[maxBands][2] {};

    // Phase 4 Wave 3: the band stage. The audio and the detector each have their own crossover at
    // the same frequencies; activeBands changes only through the switch fade, as Lookahead does.
    fancy::dsp::MinPhaseCrossover audioCrossover, detectorCrossover;
    int activeBands = 1;
    int velocityBand = 0;   // the band whose opening started the note in flight
    std::array<fancy::dsp::Smoother, maxBands> depths;
    std::array<std::atomic<float>, maxBands> bandReductions {};
    std::array<std::atomic<bool>, maxBands> bandOpen {};
    std::atomic<int> shownBands { 1 };

    // Range and the Gate/Duck switch move the curve smoothly. Range is smoothed as a linear gain,
    // 0 for -inf, so a jump from -inf to 0 dB settles like any gain change rather than creeping
    // up from -120 dB. curveRangeDb is its value in dB, floored at curveFloorDb.
    fancy::dsp::Smoother curveRange, duckBlend;
    double curveRangeDb = curveFloorDb;
    void updateCurveRangeDb() noexcept;

    // Phase 6 round 2 (GATE-S3): revision 2's Range in dB, floored at -80, and what comes off the
    // curve below -80 dB so that -inf shuts to exact 0.
    double revisedRangeDb = rangeFloorDb, revisedSubtract = 0.0;

    // GATE-11: the cascades' sections (1, 2 or 4) and their coefficients; GATE-8's complementary
    // cascades and the level above the Lowpass.
    static constexpr int maxSections = 4;
    int sections = 1, activeSlope = 12;
    std::array<fancy::dsp::SvfCoefficients, maxSections> steepHighCoefficients, steepLowCoefficients;
    std::array<fancy::dsp::Svf, maxSections> steepHigh[2], steepLow[2], bleedBelow[2], bleedAbove[2];
    fancy::dsp::DetectorFilter bleedAboveLevels[2];
    void resetSteep() noexcept;

    // GATE-10: the hit being measured, the typical hit in dB and the release's multiplier.
    bool hitPending = false, hitSeen = false;
    std::int64_t hitDue = 0;
    double hitPeak = 0.0, hitTypicalDb = 0.0, hitMultiplier = 1.0;
    float lastNoteVelocity = 1.0f;

    fancy::dsp::Smoother wet, dry, noise, output, bypass, switchGain, preOpen;
    std::uint32_t noiseState[2] { 0x12345678u, 0x9abcdef1u };

    std::int64_t now = 0;

    // MIDI: the note in flight and what's waiting to go out.
    std::array<QueuedEvent, maxQueuedEvents> queue {};
    int queued = 0;
    bool noteSounding = false;
    std::int64_t lastOnTime = -1;
    bool velocityPending = false;
    std::int64_t velocityDue = 0, velocityHeard = 0;
    double velocityPeak = 0.0;
    int activeNote = 69, activeChannel = 1;

    // Sidechain warning.
    double silentSidechainSeconds = 0.0;

    // History. P6-GATE-1: a column keeps the largest mean square and the smallest gain (a gain of 0
    // apart), and converts them to dB once, which gives the same values.
    std::atomic<int> historyColumns { 456 };
    int columnFill = 0;
    double columnMeanSquare = 0.0, columnSmallestGain = std::numeric_limits<double>::infinity();
    bool columnShut = false;

    // P6-GATE-7: each band's open and close thresholds as mean squares, for the dB values last used.
    double openAtDb[maxBands], openAtMs[maxBands], closeAtDb[maxBands], closeAtMs[maxBands];

    // P6-GATE-4: while the bus is mono and the right channel's state has stayed the left's.
    bool rightInSync = true;

    // P6-GATE-13: Pre-open in samples, rounded once each time it moves.
    int preOpenRounded = 0;
    bool preOpenStale = true;

    // Revision 1. P6-GATE-2: the held level per machine, a sliding maximum (a monotonic queue).
    struct SlidingMaximum
    {
        void allocate (int capacityToUse);
        void clear() noexcept { head = tail = 0; }
        double push (double value, std::int64_t index, int length) noexcept;

        std::vector<double> values;
        std::vector<std::int64_t> indices;
        int capacity = 2, head = 0, tail = 0;
    };

    SlidingMaximum heldLevels[maxBands][2];
    int heldWindow = 1200;

    // P6-GATE-3: the expander's target, held at its largest for Hold less heldLevelMs.
    double expanderHeldDb[maxBands][2] {};
    int expanderHoldLeft[maxBands][2] {};

    // P6-CORE-8: a cut that sat fully off restarts from rest when it comes back.
    bool highpassRested = false, lowpassRested = false;
    std::vector<HistoryColumn> history = std::vector<HistoryColumn> ((size_t) historyCapacity);
    std::atomic<int> historyWrite { 0 }, historyRead { 0 };

    std::atomic<int> light { lightClosed };
    std::atomic<float> reduction { 0.0f };
    std::atomic<bool> sidechainMissing { false };
};
