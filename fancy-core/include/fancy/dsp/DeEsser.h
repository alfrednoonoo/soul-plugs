#pragma once

#include <fancy/dsp/Compression.h>
#include <fancy/dsp/LinearCrossover.h>
#include <fancy/dsp/LinearCrossover2.h>
#include <fancy/dsp/MeterTap.h>
#include <fancy/dsp/Smoother.h>
#include <fancy/dsp/Svf.h>

#include <array>
#include <atomic>
#include <vector>

namespace fancy::dsp
{

// Fancy DS's engine, shared with Fancy DS-Mini (docs/ds.md, docs/ds-mini.md). Moved from
// plugins/ds unchanged, so Fancy DS is bit-identical; DS still calls it DsDsp.
class DeEsser
{
public:
    enum Detector { mainLR, mainMid, mainSide, mainL, mainR, sideLR, sideL, sideR };
    // Phase 6 round 2 (DS-7): 10 and 15 ms appended, so saved indices keep their meaning.
    enum Lookahead { lookaheadOff, lookahead1, lookahead2, lookahead5, lookahead10, lookahead15 };
    enum Reduce { reduceBoth, reduceMid, reduceSide };   // Phase 4 Wave 2, item 32

    static constexpr double minHz = 2000.0, maxHz = 16000.0;
    static constexpr double lowMinHz = 1000.0, lowMaxHz = 8000.0;   // Phase 4 Wave 2: the Low band
    static constexpr double ratioSlope = 0.875;    // 8:1
    static constexpr double kneeDb = 6.0;
    static constexpr double fullBandFloorDb = -60.0;
    static constexpr double hissEnvelopeMs = 15.0;   // Hiss mode's detector (docs/ds.md, item 33)

    struct Targets
    {
        double thresholdDb = -28.0, freqHz = 6200.0, widthOctaves = 1.0;
        bool shelf = false;
        double rangeDb = -12.0, attackMs = 0.5, releaseMs = 60.0;
        int detector = mainLR;
        bool wide = false, relative = true, listen = false, link = true;
        int lookahead = lookaheadOff;
        bool linearPhase = false;
        double outputGain = 1.0;
        bool bypass = false;

        // Fancy DS's detection slope (docs/ds.md, Phase 4 Wave 1): 1, 2 or 4 detector filters in
        // a row, 12, 24 or 48 dB/oct. 1 is the detector as it was; DS-Mini never changes it.
        int slopeStages = 1;

        // Fancy DS's dual-band detection (docs/ds.md, Phase 4 Wave 2): a second, Low band with its
        // own detector, threshold and range, cut after the High band. Off, it isn't run, and the
        // engine is as it was to the bit. DS-Mini never turns it on.
        bool dual = false;
        double lowFreqHz = 3500.0, lowWidthOctaves = 1.0, lowThresholdDb = -20.0, lowRangeDb = -9.0;

        // Phase 4 Wave 2, items 32 and 33 (docs/ds.md). Reduce: which channels the cut lands on,
        // L and R (Both, as it was), or only the mid or the side. Hiss: with shelf on, the shelf
        // is turned down while its level is under Threshold, 1 dB per dB, up to Range; its own
        // detector (a 15 ms envelope, always absolute) and Release closing, Attack opening.
        int reduce = reduceBoth;
        bool hiss = false;

        // Phase 6 (P6-CORE-1): the instance's DSP revision, from the processor. 0 is the v1.7.4
        // engine (projects saved before Phase 6); 1 adds P6-DS-11 (Threshold and Range smoothed);
        // 2 runs Linear phase on LinearCrossover2 (Phase 6 step 4); 3 is Phase 6 round 2
        // (docs/phase6-design/ds.md): the band's level is its energy over 5 ms (DS-S1), and the
        // minimum-phase Shelf is an SVF high shelf (DS-S2).
        int dspRevision = 0;
    };

    static constexpr int latestDspRevision = 3;

    // DS-S1 (revision 3): the band's mean square through a 5 ms one-pole, in dB, plus this offset,
    // so a Threshold means about what it meant with the held peak (provisional: the A/B sets it).
    static constexpr double bandEnergyMs = 5.0;

    // The variant to A/B (decision D2): the full-band reference over 5 ms as well, not 50 ms. A
    // build switch until the A/B picks one; each has its offset, from the model's gap on the test voice.
    static constexpr bool shortFullReference = true; // A/B variant build: 5 ms reference (branch ab-variants-ts-ds, never merged)
    static constexpr double bandOffsetDb = shortFullReference ? -18.0 : -16.0;

    // DSMINI-2 (revision 3): the detector band's energy and the full band's, summed over every
    // detector sample since the last call. Audio thread only, after process.
    struct BandEnergy
    {
        double band = 0.0, full = 0.0;
        int samples = 0;
    };

    BandEnergy takeBandEnergy() noexcept { const auto taken = bandEnergy; bandEnergy = {}; return taken; }

    static double lookaheadMs (int choice) noexcept;

    // The band-pass's Q for a width in octaves.
    static double qForWidth (double octaves) noexcept;

    // Allocates.
    void prepare (double sampleRate);
    void reset();

    // MULTICOMP-S2 in revision 2's Linear phase (on by default); off gives revision 1's 4095-tap
    // bands on the new engine, for decision D5 (docs/phase6-design/core.md) and the tests.
    void setScaledTransitions (bool scaled) noexcept { crossover2.setScaledTransitions (scaled); }

    void setTargets (const Targets& targets) noexcept { current = targets; }
    void snapToTargets (const Targets& targets) noexcept;

    // Takes over another engine's running state: detector levels, filters, the gain and the
    // delay lines, so this one carries on where it is. Then snapToTargets sets new settings.
    // For Fancy DS-Mini's profile changes; both must be prepared at the same rate. No allocation.
    void continueFrom (const DeEsser& other) noexcept;

    void process (float* const* main, int numMain, const float* const* sidechain, int numSidechain, int numSamples) noexcept;

    int getLatencySamples() const noexcept { return latencyFor (activeLookahead, activeLinear); }
    int latencyFor (int lookahead, bool linear) const noexcept;

    // The linear-phase split, designed on a worker thread, or in-line in an offline render.
    void updateLinearDesign (const Targets& targets) noexcept;
    bool isDesignPending (const Targets& targets) const noexcept;
    void setSynchronousDesign (bool shouldBeSynchronous) noexcept { synchronousDesign = shouldBeSynchronous; }

    // For the editor, all lock-free.
    float takeReduction() noexcept { return reduction.exchange (0.0f, std::memory_order_relaxed); }
    float takeLowReduction() noexcept { return lowReduction.exchange (0.0f, std::memory_order_relaxed); }

    // The detector level the Threshold meter shows: absolute, or relative to the full band.
    fancy::dsp::MeterTap levelMeter;
    fancy::dsp::MeterTap lowLevelMeter;   // the Low band's, while it runs

    struct HistoryColumn
    {
        float levelDb, reductionDb;
        float lowLevelDb = -200.0f, lowReductionDb = 0.0f;   // Phase 4 Wave 2
    };

    static constexpr double historySeconds = 3.0;
    void setHistoryColumns (int columns) noexcept { historyColumns.store (std::max (1, columns), std::memory_order_relaxed); }
    int popHistory (HistoryColumn* destination, int maxColumns) noexcept;

private:
    static constexpr int maxChunk = 256;
    static constexpr int historyCapacity = 4096;

    struct Edges
    {
        double low = 0.0, high = 0.0;
        int bands = 3;
        double lowBandLow = 0.0, lowBandHigh = 0.0;   // with two bands, the Low band's edges, under low

        bool operator== (const Edges&) const = default;
    };

    static Edges edgesFor (const Targets& targets) noexcept;
    static Edges dualEdgesFor (const Targets& targets) noexcept;

    void processChunk (float* const* main, int numMain, const float* const* sidechain, int numSidechain, int numSamples) noexcept;
    void updateFilters() noexcept;
    void updateLowFilters() noexcept;
    void resetLow() noexcept;
    void pushHistory (const HistoryColumn& column) noexcept;
    void catchUpRightDetector() noexcept;
    void catchUpRightChannel() noexcept;

    // P6-DS-3: a bell's coefficients, built again only when its gain, frequency or Q differs from
    // the last sample's (the same expression, so the same values).
    struct BellCache
    {
        double gain = -1.0, warped = -1.0, q = -1.0;
        fancy::dsp::SvfCoefficients coefficients;
    };

    static const fancy::dsp::SvfCoefficients& bellFor (BellCache& cache, double gain, double warped, double q) noexcept;

    // DS-S2 (revision 3): the high shelf's SVF, its corner moved by the gain's fourth root so half
    // the cut in dB lands at Freq; built again only when its inputs move, as the bell's.
    static const fancy::dsp::SvfCoefficients& shelfFor (BellCache& cache, double gain, double warped, double q) noexcept;

    double rate = 48000.0;
    Targets current;

    // Settings that change the latency, as they're running now.
    int activeLookahead = lookaheadOff;
    bool activeLinear = false;
    bool activeShelf = false;
    bool activeDual = false;
    int activeReduce = reduceBoth;
    int holdOffSamples = 0;

    // Filters: one detector per channel, and the minimum-phase split per audio channel.
    fancy::dsp::SvfCoefficients coefficients;
    double warpedFreq = 0.4, bandQ = 1.414;
    std::array<fancy::dsp::Svf, 2> detectors, splits;
    std::array<std::array<fancy::dsp::Svf, 3>, 2> extraDetectors; // Phase 4 Wave 1: the slope's further stages
    fancy::dsp::Smoother logFreq, width;

    // Phase 4 Wave 2: the Low band. lowRunning stays true after Dual band goes off until Low's
    // reduction has fully released, so turning it off doesn't click.
    fancy::dsp::SvfCoefficients lowCoefficients;
    double lowWarpedFreq = 0.4, lowBandQ = 1.414;
    std::array<fancy::dsp::Svf, 2> lowDetectors, lowSplits;
    std::array<std::array<fancy::dsp::Svf, 3>, 2> lowExtraDetectors;
    fancy::dsp::Smoother lowLogFreq, lowWidth;
    std::array<double, 2> lowPeakDb { -200.0, -200.0 };
    std::array<int, 2> lowHoldLeft { 0, 0 };
    std::array<fancy::dsp::EnvelopeFollower, 2> lowFollowers;
    std::array<double, 2> lowBandSquare { 0.0, 0.0 };   // DS-S1 (revision 3)
    bool lowRunning = false;
    int filterCountdown = 0;

    // Levels.
    std::array<double, 2> peakDb { -200.0, -200.0 }, meanSquare { 0.0, 0.0 };
    std::array<int, 2> holdLeft { 0, 0 };
    double holdSamples = 48.0, fallPerSample = 0.0004, rmsCoefficient = 0.0004;

    // DS-S1 (revision 3): the band's mean square over 5 ms, and the full band's reference coefficient.
    std::array<double, 2> bandSquare { 0.0, 0.0 };
    double bandCoefficient = 0.004, fullCoefficient = 0.0004;
    BandEnergy bandEnergy;

    fancy::dsp::Ballistics ballistics, hissBallistics;
    std::array<double, 2> hissEnvelope { 0.0, 0.0 };
    double hissCoefficient = 0.001;
    std::array<fancy::dsp::EnvelopeFollower, 2> followers;

    // P6-DS-11 (revision 1): Threshold and Range, and the Low band's, smoothed as the suite's
    // other continuous parameters; settled, each is its target to the bit.
    fancy::dsp::Smoother threshold, range, lowThreshold, lowRange;

    // P6-DS-3: the filter design's inputs when it was last made; it's made again only when they move.
    double designedLogFreq = -1.0, designedWidth = -1.0, designedLowLogFreq = -1.0, designedLowWidth = -1.0;
    bool designedShelf = false;
    std::array<BellCache, 2> bells, lowBells, shelves;

    // P6-DS-6: while the two detectors have heard the same (L+R on a mono bus, or a mono or missing
    // sidechain) since the last reset, the left one runs and the right one's state is the left's,
    // copied when they part. The same for the two audio channels on a mono bus while their gains
    // are the same: rightBehind says the right channel's split, lines and crossover still need it.
    bool detectorsInSync = true, channelsInSync = true, rightBehind = false;

    // Delays: the lookahead, the linear split's raw path, the gain and the dry path for bypass.
    std::array<std::vector<float>, 2> lookaheadLines, rawLines, dryLines;
    std::array<std::vector<double>, 2> gainLines, lowGainLines;
    int lookaheadPosition = 0, rawPosition = 0, dryPosition = 0, gainPosition = 0;
    int lookaheadSize = 1, rawSize = 1, drySize = 1, gainSize = 1;

    fancy::dsp::LinearCrossover crossover;
    fancy::dsp::LinearCrossover2 crossover2;  // revision 2 (Phase 6 step 4)
    bool activeNewCrossover = false;           // which of the two the linear split runs on
    std::vector<double> bandScratch;
    std::array<std::vector<float>, 2> crossoverInput;
    Edges designedEdges { -1.0, -1.0, 0 };
    std::atomic<bool> designNeeded { true };
    bool synchronousDesign = false;

    fancy::dsp::Smoother outputGain, bypassMix, switchGain;

    // History.
    std::atomic<int> historyColumns { 510 };
    int columnFill = 0;
    float columnLevel = -200.0f, columnLowLevel = -200.0f, columnLowReduction = 0.0f;

    // P6-DS-5: the column's reduction kept as its smallest gain and converted once, which gives the
    // same value, since the conversion never rises as the gain does.
    double columnMinGain = 1.0;
    std::vector<HistoryColumn> history = std::vector<HistoryColumn> ((size_t) historyCapacity);
    std::atomic<int> historyWrite { 0 }, historyRead { 0 };

    std::atomic<float> reduction { 0.0f }, lowReduction { 0.0f };
};

} // namespace fancy::dsp
