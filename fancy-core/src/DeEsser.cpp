#include <fancy/dsp/DeEsser.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace
{
constexpr double smoothingMs = 20.0, switchFadeMs = 10.0;
constexpr int filterInterval = 16;

double toDb (double gain) noexcept
{
    return gain > 1.0e-10 ? 20.0 * std::log10 (gain) : -200.0;
}

double fromDb (double db) noexcept
{
    return std::pow (10.0, db / 20.0);
}

// P6-DS-4: a NaN or an infinity from the host reads as silence, so it can't poison the filters.
float sanitise (float sample) noexcept
{
    return std::isfinite (sample) ? sample : 0.0f;
}
} // namespace

namespace fancy::dsp
{

double DeEsser::lookaheadMs (int choice) noexcept
{
    switch (choice)
    {
        case lookahead1: return 1.0;
        case lookahead2: return 2.0;
        case lookahead5: return 5.0;
        case lookahead10: return 10.0;
        case lookahead15: return 15.0;
        default:         return 0.0;
    }
}

double DeEsser::qForWidth (double octaves) noexcept
{
    const auto ratio = std::pow (2.0, octaves);
    return std::sqrt (ratio) / (ratio - 1.0);
}

DeEsser::Edges DeEsser::edgesFor (const Targets& targets) noexcept
{
    Edges edges;

    if (targets.shelf)
    {
        edges.low = std::clamp (targets.freqHz, minHz, maxHz);
        edges.high = 0.0;
        edges.bands = 2;
        return edges;
    }

    const auto half = std::pow (2.0, 0.5 * targets.widthOctaves);
    edges.high = std::min (targets.freqHz * half, 20000.0);
    edges.low = std::min (targets.freqHz / half, edges.high / 1.26);
    edges.bands = 3;
    return edges;
}

// Phase 4 Wave 2 (Decision 3 A): with two bands, five linear-phase bands (four with a High shelf),
// the Low band's upper edge held under the High band's lower edge so they never overlap.
DeEsser::Edges DeEsser::dualEdgesFor (const Targets& targets) noexcept
{
    auto edges = edgesFor (targets);
    const auto half = std::pow (2.0, 0.5 * targets.lowWidthOctaves);
    const auto lowHz = std::clamp (targets.lowFreqHz, lowMinHz, lowMaxHz);

    edges.lowBandHigh = std::min (lowHz * half, edges.low / 1.26);
    edges.lowBandLow = std::max (20.0, std::min (lowHz / half, edges.lowBandHigh / 1.26));
    edges.bands += 2;
    return edges;
}

void DeEsser::prepare (double sampleRate)
{
    rate = sampleRate;

    crossover.prepare (sampleRate);
    crossover2.prepare (sampleRate);

    // P6-DS-6: everything starts from silence, the crossover too, so the two channels are the same.
    channelsInSync = true;
    rightBehind = false;

    const auto maxLookahead = (int) std::lround (lookaheadMs (lookahead15) * 0.001 * sampleRate);
    const auto crossoverLatency = crossover.getLatencySamples();

    lookaheadSize = maxLookahead + 1;
    rawSize = crossoverLatency + 1;
    gainSize = crossoverLatency + 1;
    drySize = maxLookahead + crossoverLatency + 1;

    for (auto& line : lookaheadLines) line.assign ((size_t) lookaheadSize, 0.0f);
    for (auto& line : rawLines) line.assign ((size_t) rawSize, 0.0f);
    for (auto& line : dryLines) line.assign ((size_t) drySize, 0.0f);
    for (auto& line : gainLines) line.assign ((size_t) gainSize, 1.0);
    for (auto& line : lowGainLines) line.assign ((size_t) gainSize, 1.0);
    for (auto& buffer : crossoverInput) buffer.assign ((size_t) maxChunk, 0.0f);

    bandScratch.assign ((size_t) (5 * 2 * maxChunk), 0.0);

    holdSamples = 0.001 * sampleRate;
    fallPerSample = 20.0 / sampleRate;
    rmsCoefficient = fancy::dsp::timeCoefficient (50.0, sampleRate);
    bandCoefficient = fancy::dsp::timeCoefficient (bandEnergyMs, sampleRate);
    fullCoefficient = shortFullReference ? bandCoefficient : rmsCoefficient;
    hissCoefficient = fancy::dsp::timeCoefficient (hissEnvelopeMs, sampleRate);

    for (auto* smoother : { &logFreq, &width, &lowLogFreq, &lowWidth, &outputGain, &bypassMix, &threshold, &range, &lowThreshold, &lowRange })
        smoother->setTime (smoothingMs, sampleRate);

    switchGain.setTime (switchFadeMs / 5.0, sampleRate);

    reset();
}

int DeEsser::latencyFor (int lookahead, bool linear) const noexcept
{
    return (int) std::lround (lookaheadMs (lookahead) * 0.001 * rate) + (linear ? crossover.getLatencySamples() : 0);
}

void DeEsser::reset()
{
    for (auto* lines : { &lookaheadLines, &rawLines, &dryLines })
        for (auto& line : *lines)
            std::fill (line.begin(), line.end(), 0.0f);

    for (auto* lines : { &gainLines, &lowGainLines })
        for (auto& line : *lines)
            std::fill (line.begin(), line.end(), 1.0);

    lookaheadPosition = rawPosition = dryPosition = gainPosition = 0;

    for (auto& filter : detectors) filter.reset();
    for (auto& stages : extraDetectors) for (auto& filter : stages) filter.reset();
    for (auto& filter : splits) filter.reset();
    for (auto& follower : followers) follower.reset();
    resetLow();

    hissEnvelope = { 0.0, 0.0 };

    peakDb = { -200.0, -200.0 };
    filterCountdown = 0;
    meanSquare = { 0.0, 0.0 };
    bandSquare = { 0.0, 0.0 };
    bandEnergy = {};
    holdLeft = { 0, 0 };
    holdOffSamples = 0;

    // Every detector state above is cleared on both sides, so the two are the same. The audio
    // channels aren't: the linear crossover keeps its state, so their sync starts only in prepare.
    detectorsInSync = true;

    snapToTargets (current);
}

void DeEsser::snapToTargets (const Targets& targets) noexcept
{
    current = targets;

    activeLookahead = targets.lookahead;
    activeLinear = targets.linearPhase;
    activeShelf = targets.shelf;
    activeDual = targets.dual;
    activeReduce = targets.reduce;
    activeNewCrossover = targets.dspRevision >= 2;

    lowLogFreq.snapTo (std::log2 (std::clamp (targets.lowFreqHz, lowMinHz, lowMaxHz)));
    lowWidth.snapTo (targets.lowWidthOctaves);
    updateLowFilters();

    logFreq.snapTo (std::log2 (std::clamp (targets.freqHz, minHz, maxHz)));
    width.snapTo (targets.widthOctaves);
    outputGain.snapTo (targets.outputGain);
    bypassMix.snapTo (targets.bypass ? 1.0 : 0.0);
    threshold.snapTo (targets.thresholdDb);
    range.snapTo (targets.rangeDb);
    lowThreshold.snapTo (targets.lowThresholdDb);
    lowRange.snapTo (targets.lowRangeDb);
    switchGain.snapTo (1.0);
    updateFilters();

    crossover.setBandCount ((targets.dual ? dualEdgesFor (targets) : edgesFor (targets)).bands);
    crossover2.setBandCount ((targets.dual ? dualEdgesFor (targets) : edgesFor (targets)).bands);
    designNeeded.store (true, std::memory_order_release);

    if (synchronousDesign)
        updateLinearDesign (targets);
}

void DeEsser::continueFrom (const DeEsser& other) noexcept
{
    detectors = other.detectors;
    extraDetectors = other.extraDetectors;
    splits = other.splits;
    followers = other.followers;
    peakDb = other.peakDb;
    meanSquare = other.meanSquare;
    bandSquare = other.bandSquare;
    holdLeft = other.holdLeft;
    filterCountdown = other.filterCountdown;
    hissEnvelope = other.hissEnvelope;
    lowDetectors = other.lowDetectors;
    lowExtraDetectors = other.lowExtraDetectors;
    lowSplits = other.lowSplits;
    lowFollowers = other.lowFollowers;
    lowPeakDb = other.lowPeakDb;
    lowHoldLeft = other.lowHoldLeft;
    lowBandSquare = other.lowBandSquare;
    lowRunning = other.lowRunning;
    lowGainLines = other.lowGainLines;

    // The same sizes, so these copy without allocating.
    lookaheadLines = other.lookaheadLines;
    rawLines = other.rawLines;
    dryLines = other.dryLines;
    gainLines = other.gainLines;
    lookaheadPosition = other.lookaheadPosition;
    rawPosition = other.rawPosition;
    dryPosition = other.dryPosition;
    gainPosition = other.gainPosition;

    // P6-DS-6: the right side's state is only meaningful with these.
    detectorsInSync = other.detectorsInSync;
    channelsInSync = other.channelsInSync;
    rightBehind = other.rightBehind;
}

void DeEsser::updateFilters() noexcept
{
    const auto hz = std::exp2 (logFreq.getCurrent());
    bandQ = current.shelf ? 0.7071 : qForWidth (width.getCurrent());
    warpedFreq = std::tan (std::numbers::pi * hz / rate);
    coefficients.set (hz, bandQ, rate);

    designedLogFreq = logFreq.getCurrent();
    designedWidth = width.getCurrent();
    designedShelf = current.shelf;
}

void DeEsser::updateLowFilters() noexcept
{
    const auto hz = std::exp2 (lowLogFreq.getCurrent());
    lowBandQ = qForWidth (lowWidth.getCurrent());
    lowWarpedFreq = std::tan (std::numbers::pi * hz / rate);
    lowCoefficients.set (hz, lowBandQ, rate);

    designedLowLogFreq = lowLogFreq.getCurrent();
    designedLowWidth = lowWidth.getCurrent();
}

const fancy::dsp::SvfCoefficients& DeEsser::bellFor (BellCache& cache, double gain, double warped, double q) noexcept
{
    if (gain != cache.gain || warped != cache.warped || q != cache.q)
    {
        // The bell widens as it cuts deeper (Q times the square root of the gain), so Width marks
        // where the cut is half its depth in dB, as an EQ's bell does.
        auto& bell = cache.coefficients;
        bell.k = 1.0 / (q * std::sqrt (std::max (gain, 1.0e-6)));
        bell.a1 = 1.0 / (1.0 + warped * (warped + bell.k));
        bell.a2 = warped * bell.a1;
        bell.a3 = warped * bell.a2;

        cache.gain = gain;
        cache.warped = warped;
        cache.q = q;
    }

    return cache.coefficients;
}

// DS-S2 (revision 3): an SVF high shelf, LP + sqrt (g) k BP + g HP. Its corner is the band's moved
// by the gain's fourth root, so half the cut in dB lands at Freq (Simper's shelf).
const fancy::dsp::SvfCoefficients& DeEsser::shelfFor (BellCache& cache, double gain, double warped, double q) noexcept
{
    if (gain != cache.gain || warped != cache.warped || q != cache.q)
    {
        auto& shelf = cache.coefficients;
        const auto g = warped * std::sqrt (std::sqrt (std::max (gain, 1.0e-6)));
        shelf.k = 1.0 / q;
        shelf.a1 = 1.0 / (1.0 + g * (g + shelf.k));
        shelf.a2 = g * shelf.a1;
        shelf.a3 = g * shelf.a2;

        cache.gain = gain;
        cache.warped = warped;
        cache.q = q;
    }

    return cache.coefficients;
}

// P6-DS-6: the right detector takes the left one's state, which is what it would have reached
// hearing the same all along.
void DeEsser::catchUpRightDetector() noexcept
{
    detectors[1] = detectors[0];
    extraDetectors[1] = extraDetectors[0];
    hissEnvelope[1] = hissEnvelope[0];
    peakDb[1] = peakDb[0];
    holdLeft[1] = holdLeft[0];
    meanSquare[1] = meanSquare[0];
    bandSquare[1] = bandSquare[0];

    lowDetectors[1] = lowDetectors[0];
    lowExtraDetectors[1] = lowExtraDetectors[0];
    lowPeakDb[1] = lowPeakDb[0];
    lowHoldLeft[1] = lowHoldLeft[0];
    lowBandSquare[1] = lowBandSquare[0];
}

// P6-DS-6: the right audio channel takes the left one's split, lines and crossover state. The
// lines are the same size, so they copy without allocating.
void DeEsser::catchUpRightChannel() noexcept
{
    splits[1] = splits[0];
    lowSplits[1] = lowSplits[0];
    rawLines[1] = rawLines[0];
    gainLines[1] = gainLines[0];
    lowGainLines[1] = lowGainLines[0];
    if (activeNewCrossover)
        crossover2.copyLeftToRight();
    else
        crossover.copyLeftToRight();

    rightBehind = false;
}

void DeEsser::resetLow() noexcept
{
    for (auto& filter : lowDetectors) filter.reset();
    for (auto& stages : lowExtraDetectors) for (auto& filter : stages) filter.reset();
    for (auto& filter : lowSplits) filter.reset();
    for (auto& follower : lowFollowers) follower.reset();

    lowPeakDb = { -200.0, -200.0 };
    lowHoldLeft = { 0, 0 };
    lowBandSquare = { 0.0, 0.0 };
    lowRunning = false;
}

void DeEsser::updateLinearDesign (const Targets& targets) noexcept
{
    if (! targets.linearPhase)
        return;

    const auto edges = targets.dual ? dualEdgesFor (targets) : edgesFor (targets);
    const auto forced = designNeeded.exchange (false, std::memory_order_acq_rel);

    if (! forced && edges == designedEdges)
        return;

    // The crossover the wanted settings' revision selects; a change of revision forces a design.
    const double dualHz[] { edges.lowBandLow, edges.lowBandHigh, edges.low, edges.high };
    const double singleHz[] { edges.low, edges.high };
    const auto* hz = targets.dual ? dualHz : singleHz;

    if (targets.dspRevision >= 2)
        crossover2.design (hz, edges.bands);
    else
        crossover.design (hz, edges.bands);
    designedEdges = edges;
}

bool DeEsser::isDesignPending (const Targets& targets) const noexcept
{
    return targets.linearPhase && (designNeeded.load (std::memory_order_acquire) || (targets.dual ? dualEdgesFor (targets) : edgesFor (targets)) != designedEdges);
}

void DeEsser::process (float* const* main, int numMain, const float* const* sidechain, int numSidechain, int numSamples) noexcept
{
    for (int start = 0; start < numSamples; start += maxChunk)
    {
        float* mainPieces[2] { main[0] + start, numMain > 1 ? main[1] + start : nullptr };
        const float* sidePieces[2] { numSidechain > 0 ? sidechain[0] + start : nullptr, numSidechain > 1 ? sidechain[1] + start : nullptr };
        processChunk (mainPieces, numMain, sidePieces, numSidechain, std::min (maxChunk, numSamples - start));
    }
}

void DeEsser::processChunk (float* const* main, int numMain, const float* const* sidechain, int numSidechain, int numSamples) noexcept
{
    const auto settings = current;
    const auto revised = settings.dspRevision >= 1;   // Phase 6, P6-CORE-1: P6-DS-11
    const auto energyLevel = settings.dspRevision >= 3;   // Phase 6 round 2: DS-S1 and DS-S2
    auto* left = main[0];
    auto* right = numMain > 1 ? main[1] : nullptr;

    // Lookahead, the split filter and, with the linear split, the shape change the latency or
    // the crossover: they fade out, swap and fade back in.
    const auto wantsSwitch = settings.lookahead != activeLookahead || settings.linearPhase != activeLinear
                          || (activeLinear && settings.shelf != activeShelf) || (activeLinear && settings.dual != activeDual)
                          || settings.reduce != activeReduce
                          || (settings.linearPhase && (settings.dspRevision >= 2) != activeNewCrossover);

    if (wantsSwitch)
    {
        switchGain.setTarget (0.0);

        if (switchGain.isSettled())
        {
            activeLookahead = settings.lookahead;
            activeLinear = settings.linearPhase;
            activeShelf = settings.shelf;
            activeDual = settings.dual;
            activeNewCrossover = settings.dspRevision >= 2;

            // Phase 4 Wave 2, item 32: the split filters move between L and R and mid and side.
            if (settings.reduce != activeReduce)
            {
                activeReduce = settings.reduce;

                for (auto& filter : splits) filter.reset();
                for (auto& filter : lowSplits) filter.reset();
            }

            for (auto* lines : { &lookaheadLines, &rawLines, &dryLines })
                for (auto& line : *lines)
                    std::fill (line.begin(), line.end(), 0.0f);

            for (auto* lines : { &gainLines, &lowGainLines })
                for (auto& line : *lines)
                    std::fill (line.begin(), line.end(), 1.0);

            if (activeLinear)
            {
                if (activeNewCrossover)
                    crossover2.setBandCount ((settings.dual ? dualEdgesFor (settings) : edgesFor (settings)).bands);
                else
                    crossover.setBandCount ((settings.dual ? dualEdgesFor (settings) : edgesFor (settings)).bands);

                designNeeded.store (true, std::memory_order_release);
            }

            holdOffSamples = getLatencySamples();
        }
    }
    else
    {
        activeShelf = settings.shelf;
        activeDual = settings.dual;

        // A linear split has no output until its first filter arrives.
        if (holdOffSamples <= 0 && (! activeLinear || (activeNewCrossover ? crossover2.hasFilter() : crossover.hasFilter())))
            switchGain.setTarget (1.0);
    }

    if (synchronousDesign && activeLinear)
        updateLinearDesign (settings);

    ballistics.set (settings.attackMs, settings.releaseMs, false, false, false, rate);

    // Hiss mode (item 33): the reduction grows as the shelf closes, over Release, and shrinks
    // as it opens, over Attack: DS's ballistics with the two times swapped.
    const auto hiss = settings.hiss && settings.shelf;
    hissBallistics.set (settings.releaseMs, settings.attackMs, false, false, false, rate);
    logFreq.setTarget (std::log2 (std::clamp (settings.freqHz, minHz, maxHz)));
    width.setTarget (settings.widthOctaves);
    lowLogFreq.setTarget (std::log2 (std::clamp (settings.lowFreqHz, lowMinHz, lowMaxHz)));
    lowWidth.setTarget (settings.lowWidthOctaves);
    outputGain.setTarget (settings.outputGain);
    bypassMix.setTarget (settings.bypass ? 1.0 : 0.0);

    // P6-DS-11: revision 1 glides to a new Threshold or Range over 20 ms; revision 0 takes it at once.
    for (auto [smoother, value] : { std::pair { &threshold, settings.thresholdDb }, std::pair { &range, settings.rangeDb },
                                    std::pair { &lowThreshold, settings.lowThresholdDb }, std::pair { &lowRange, settings.lowRangeDb } })
    {
        if (revised)
            smoother->setTarget (value);
        else
            smoother->snapTo (value);
    }

    const auto twoDetectors = settings.detector == mainLR || settings.detector == sideLR;
    const auto lookaheadDelay = (int) std::lround (lookaheadMs (activeLookahead) * 0.001 * rate);
    const auto crossoverDelay = activeLinear ? crossover.getLatencySamples() : 0;

    // P6-DS-6: both detectors hear the same with L+R on a mono bus, or with a mono or missing
    // sidechain. While they have since the last reset, the left one runs for both.
    const auto sameInputs = settings.detector == mainLR ? right == nullptr : sidechain[1] == nullptr;
    const auto oneDetector = detectorsInSync && twoDetectors && sameInputs;

    if (detectorsInSync && ! oneDetector)
    {
        catchUpRightDetector();
        detectorsInSync = false;
    }

    // P6-DS-5: the history's column length, once a chunk.
    const auto columnLength = std::max (1, (int) (historySeconds * rate / historyColumns.load (std::memory_order_relaxed)));

    std::array<std::array<float, maxChunk>, 2> delayed {};
    std::array<std::array<double, maxChunk>, 2> gains {}, lowGains {};

    // The split filter's settings at each sample: step 2 runs after step 1 has moved them on,
    // and reading them there would tie the sound to where the host's blocks start.
    std::array<fancy::dsp::SvfCoefficients, maxChunk> splitCoefficients;
    std::array<double, maxChunk> splitWarped, splitQ, lowSplitWarped, lowSplitQ;
    auto chunkReduction = 0.0, chunkLowReduction = 0.0;

    // P6-DS-5: the meters' levels, the largest of the chunk, converted once at its end.
    auto chunkShownLevel = -std::numeric_limits<double>::infinity(), chunkShownLow = -std::numeric_limits<double>::infinity();
    auto lowShown = false;

    // The Low band runs while Dual band is on, and after until its reduction has let go.
    if (settings.dual)
        lowRunning = true;

    const auto lowInChunk = lowRunning;

    // 1. The detector and the gain, and the audio through the lookahead.
    for (int i = 0; i < numSamples; ++i)
    {
        if (--filterCountdown <= 0)
        {
            logFreq.next();
            width.next();

            for (int skip = 1; skip < filterInterval; ++skip)
            {
                logFreq.next();
                width.next();
            }

            // P6-DS-3: designed again only when its inputs have moved.
            if (logFreq.getCurrent() != designedLogFreq || width.getCurrent() != designedWidth || current.shelf != designedShelf)
                updateFilters();

            if (lowRunning)
            {
                for (int skip = 0; skip < filterInterval; ++skip)
                {
                    lowLogFreq.next();
                    lowWidth.next();
                }

                if (lowLogFreq.getCurrent() != designedLowLogFreq || lowWidth.getCurrent() != designedLowWidth)
                    updateLowFilters();
            }

            filterCountdown = filterInterval;
        }

        lowSplitWarped[(size_t) i] = lowWarpedFreq;
        lowSplitQ[(size_t) i] = lowBandQ;

        splitCoefficients[(size_t) i] = coefficients;
        splitWarped[(size_t) i] = warpedFreq;
        splitQ[(size_t) i] = bandQ;

        const auto thresholdDb = threshold.next();
        const auto rangeDb = range.next();
        const auto lowThresholdDb = lowThreshold.next();
        const auto lowRangeDb = lowRange.next();

        const auto l = (double) sanitise (left[i]);
        const auto r = right != nullptr ? (double) sanitise (right[i]) : l;
        const auto sl = sidechain[0] != nullptr ? (double) sanitise (sidechain[0][i]) : 0.0;
        const auto sr = sidechain[1] != nullptr ? (double) sanitise (sidechain[1][i]) : sl;

        std::array<double, 2> sources {};

        switch (settings.detector)
        {
            case mainLR:   sources = { l, r }; break;
            case mainMid:  sources[0] = 0.5 * (l + r); break;
            case mainSide: sources[0] = 0.5 * (l - r); break;
            case mainL:    sources[0] = l; break;
            case mainR:    sources[0] = r; break;
            case sideLR:   sources = { sl, sr }; break;
            case sideL:    sources[0] = sl; break;
            default:       sources[0] = sr; break;
        }

        std::array<double, 2> levels {}, fullLevels {};

        for (int c = 0; c < (twoDetectors && ! oneDetector ? 2 : 1); ++c)
        {
            const auto out = detectors[(size_t) c].tick (coefficients, sources[(size_t) c]);
            auto filtered = settings.shelf ? out.high : coefficients.k * out.band;

            // Phase 4 Wave 1: further identical stages for 24 and 48 dB/oct.
            for (int stage = 0; stage < std::min (settings.slopeStages, 4) - 1; ++stage)
            {
                const auto more = extraDetectors[(size_t) c][(size_t) stage].tick (coefficients, filtered);
                filtered = settings.shelf ? more.high : coefficients.k * more.band;
            }
            const auto magnitude = std::abs (filtered);

            // Hiss mode's detector: an envelope that rises at once and falls over 15 ms. Kept
            // running in every mode, so switching to Hiss starts from the signal, not silence.
            auto& envelope = hissEnvelope[(size_t) c];
            envelope = magnitude > envelope ? magnitude : envelope + (magnitude - envelope) * hissCoefficient;

            const auto source = sources[(size_t) c];
            auto bandDb = 0.0;

            if (energyLevel)
            {
                // DS-S1: the band's energy over 5 ms, so the level ends with the "s" and Release
                // sets how the cut lets go; offset so a Threshold means about what it meant.
                auto& square = bandSquare[(size_t) c];
                square += (filtered * filtered - square) * bandCoefficient;
                bandDb = 10.0 * std::log10 (square + 1.0e-30) + bandOffsetDb;

                // DSMINI-2: DS-Mini's Auto Amount reads these.
                bandEnergy.band += filtered * filtered;
                bandEnergy.full += source * source;
            }
            else
            {
                // Peak, held for 1 ms, then falling at 20 dB/s.
                const auto db = toDb (magnitude);

                if (db >= peakDb[(size_t) c])
                {
                    peakDb[(size_t) c] = db;
                    holdLeft[(size_t) c] = (int) holdSamples;
                }
                else if (holdLeft[(size_t) c] > 0)
                {
                    --holdLeft[(size_t) c];
                }
                else
                {
                    peakDb[(size_t) c] = std::max (db, peakDb[(size_t) c] - fallPerSample);
                }

                bandDb = peakDb[(size_t) c];
            }

            meanSquare[(size_t) c] += (source * source - meanSquare[(size_t) c]) * (energyLevel ? fullCoefficient : rmsCoefficient);
            const auto fullDb = std::max (fullBandFloorDb, 10.0 * std::log10 (meanSquare[(size_t) c] + 1.0e-30));

            if (hiss)
                levels[(size_t) c] = toDb (envelope);   // always absolute: it's about the level of the gaps
            else
                levels[(size_t) c] = settings.relative ? bandDb - fullDb : bandDb;
            fullLevels[(size_t) c] = fullDb;
        }

        if (energyLevel)
            ++bandEnergy.samples;

        if (oneDetector)
        {
            levels[1] = levels[0];
            fullLevels[1] = fullLevels[0];
        }

        if (! twoDetectors || settings.link)
            levels[0] = levels[1] = twoDetectors ? std::max (levels[0], levels[1]) : levels[0];

        std::array<double, 2> reductions {};

        for (size_t c = 0; c < 2; ++c)
        {
            // Hiss mode turns down 1 dB for each dB under Threshold; the de-esser, 8:1 over it.
            const auto target = hiss ? std::min (std::max (0.0, thresholdDb - levels[c]), -rangeDb)
                                     : std::min (fancy::dsp::computeReduction (levels[c], thresholdDb, ratioSlope, kneeDb, false), -rangeDb);
            reductions[c] = followers[c].follow (hiss ? hissBallistics : ballistics, std::max (0.0, target));
            chunkReduction = std::max (chunkReduction, reductions[c]);
        }

        // P6-DS-2: no reduction is a gain of exactly 1 (as pow gives); the same reduction, the same gain.
        gains[0][(size_t) i] = reductions[0] == 0.0 ? 1.0 : fromDb (-reductions[0]);
        gains[1][(size_t) i] = reductions[1] == reductions[0] ? gains[0][(size_t) i]
                                                              : (reductions[1] == 0.0 ? 1.0 : fromDb (-reductions[1]));

        // Phase 4 Wave 2: the Low band, detected from the same sources (Decision 2 A).
        if (lowRunning)
        {
            std::array<double, 2> lowLevels {};

            for (int c = 0; c < (twoDetectors && ! oneDetector ? 2 : 1); ++c)
            {
                const auto out = lowDetectors[(size_t) c].tick (lowCoefficients, sources[(size_t) c]);
                auto filtered = lowCoefficients.k * out.band;

                for (int stage = 0; stage < std::min (settings.slopeStages, 4) - 1; ++stage)
                    filtered = lowCoefficients.k * lowExtraDetectors[(size_t) c][(size_t) stage].tick (lowCoefficients, filtered).band;

                auto lowDb = 0.0;

                if (energyLevel)
                {
                    // DS-S1, as the High band's.
                    auto& square = lowBandSquare[(size_t) c];
                    square += (filtered * filtered - square) * bandCoefficient;
                    lowDb = 10.0 * std::log10 (square + 1.0e-30) + bandOffsetDb;
                }
                else
                {
                    const auto db = toDb (std::abs (filtered));

                    if (db >= lowPeakDb[(size_t) c])
                    {
                        lowPeakDb[(size_t) c] = db;
                        lowHoldLeft[(size_t) c] = (int) holdSamples;
                    }
                    else if (lowHoldLeft[(size_t) c] > 0)
                    {
                        --lowHoldLeft[(size_t) c];
                    }
                    else
                    {
                        lowPeakDb[(size_t) c] = std::max (db, lowPeakDb[(size_t) c] - fallPerSample);
                    }

                    lowDb = lowPeakDb[(size_t) c];
                }

                lowLevels[(size_t) c] = settings.relative ? lowDb - fullLevels[(size_t) c] : lowDb;
            }

            if (oneDetector)
                lowLevels[1] = lowLevels[0];

            if (! twoDetectors || settings.link)
                lowLevels[0] = lowLevels[1] = twoDetectors ? std::max (lowLevels[0], lowLevels[1]) : lowLevels[0];

            auto released = true;
            auto mostLowDb = 0.0;
            std::array<double, 2> lowReductions {};

            for (size_t c = 0; c < 2; ++c)
            {
                const auto target = settings.dual
                                        ? std::min (fancy::dsp::computeReduction (lowLevels[c], lowThresholdDb, ratioSlope, kneeDb, false), -lowRangeDb)
                                        : 0.0;
                const auto smoothed = lowFollowers[c].follow (ballistics, std::max (0.0, target));
                lowReductions[c] = smoothed;
                chunkLowReduction = std::max (chunkLowReduction, smoothed);
                mostLowDb = std::max (mostLowDb, smoothed);
                released = released && smoothed < 1.0e-6;
            }

            lowGains[0][(size_t) i] = lowReductions[0] == 0.0 ? 1.0 : fromDb (-lowReductions[0]);
            lowGains[1][(size_t) i] = lowReductions[1] == lowReductions[0] ? lowGains[0][(size_t) i]
                                                                           : (lowReductions[1] == 0.0 ? 1.0 : fromDb (-lowReductions[1]));

            // The display's values: the reduction straight from the followers (already in dB), and
            // the meter's level converted once a chunk.
            const auto shownLow = std::max (lowLevels[0], lowLevels[1]);
            chunkShownLow = std::max (chunkShownLow, shownLow);
            lowShown = true;
            columnLowLevel = std::max (columnLowLevel, (float) shownLow);
            columnLowReduction = std::max (columnLowReduction, (float) mostLowDb);

            // Off and let go: exactly unity from here, and the band stops.
            if (! settings.dual && released)
            {
                lowGains[0][(size_t) i] = lowGains[1][(size_t) i] = 1.0;
                resetLow();
            }
        }
        else
        {
            lowGains[0][(size_t) i] = lowGains[1][(size_t) i] = 1.0;
        }

        const auto shownLevel = std::max (levels[0], levels[1]);
        chunkShownLevel = std::max (chunkShownLevel, shownLevel);

        columnLevel = std::max (columnLevel, (float) shownLevel);
        columnMinGain = std::min (columnMinGain, std::min (gains[0][(size_t) i], gains[1][(size_t) i]));

        if (++columnFill >= columnLength)
        {
            // A gain of 1 gives -0 dB, which v1.7.4's column, starting from 0, never took.
            const auto columnReduction = std::max (0.0f, (float) (-20.0 * std::log10 (columnMinGain)));
            pushHistory ({ columnLevel, columnReduction, columnLowLevel, columnLowReduction });
            columnLevel = columnLowLevel = -200.0f;
            columnLowReduction = 0.0f;
            columnMinGain = 1.0;
            columnFill = 0;
        }

        // The audio, delayed by the lookahead; the detector isn't.
        const float input[2] { (float) l, (float) r };
        auto readPosition = lookaheadPosition - lookaheadDelay;

        if (readPosition < 0)
            readPosition += lookaheadSize;

        for (size_t c = 0; c < 2; ++c)
        {
            auto& line = lookaheadLines[c];
            line[(size_t) lookaheadPosition] = input[c];
            delayed[c][(size_t) i] = line[(size_t) readPosition];
        }

        if (++lookaheadPosition == lookaheadSize)
            lookaheadPosition = 0;
    }

    // The meters, as v1.7.4 reported them every sample: the conversion never falls as the level rises.
    if (numSamples > 0)
    {
        const auto shownGain = (float) fromDb (std::min (chunkShownLevel, 0.0));
        levelMeter.report (0, shownGain);
        levelMeter.report (1, shownGain);
    }

    if (lowShown)
    {
        const auto shownLowGain = (float) fromDb (std::min (chunkShownLow, 0.0));
        lowLevelMeter.report (0, shownLowGain);
        lowLevelMeter.report (1, shownLowGain);
    }

    // Phase 4 Wave 2, item 32: Reduce Mid or Side. The audio goes through as mid (channel 0)
    // and side (1); the channel that's cut takes the deeper of the two gains, the other gain is
    // exactly 1, so it passes untouched, and the two are joined again after the cut.
    const auto midSide = activeReduce != reduceBoth;
    const auto cutChannel = activeReduce == reduceSide ? 1 : 0;

    if (midSide)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const auto l = delayed[0][(size_t) i], r = delayed[1][(size_t) i];
            delayed[0][(size_t) i] = 0.5f * (l + r);
            delayed[1][(size_t) i] = 0.5f * (l - r);

            for (auto* g : { &gains, &lowGains })
            {
                const auto deepest = std::min ((*g)[0][(size_t) i], (*g)[1][(size_t) i]);
                (*g)[(size_t) cutChannel][(size_t) i] = deepest;
                (*g)[(size_t) (1 - cutChannel)][(size_t) i] = 1.0;
            }
        }
    }

    // P6-DS-6: on a mono bus (Reduce Both) the right channel isn't heard and its input is the
    // left's; while its gains have been the left's too since the last reset, it isn't run, and it
    // catches up when they part.
    auto sameChannels = channelsInSync && right == nullptr && ! midSide;

    for (int i = 0; i < numSamples && sameChannels; ++i)
        sameChannels = gains[0][(size_t) i] == gains[1][(size_t) i] && lowGains[0][(size_t) i] == lowGains[1][(size_t) i];

    if (! sameChannels)
    {
        if (rightBehind)
            catchUpRightChannel();

        channelsInSync = false;
    }

    const auto numAudioChannels = sameChannels ? 1 : 2;

    // 2. The split, then Listen, Output, the switch fade and bypass.
    if (activeLinear)
    {
        // P6-DS-1: only the bands that are cut: band 1, and with two bands band 3 (Low is band 1).
        const auto wanted = activeDual ? (1u << 1) | (1u << 3) : 1u << 1;

        if (activeNewCrossover)
        {
            crossover2.setWantedBands (wanted);
            crossover2.process (delayed[0].data(), delayed[1].data(), nullptr, nullptr, bandScratch.data(), nullptr, maxChunk, numSamples, sameChannels);
        }
        else
        {
            crossover.setWantedBands (wanted);
            crossover.process (delayed[0].data(), delayed[1].data(), nullptr, nullptr, bandScratch.data(), nullptr, maxChunk, numSamples, sameChannels);
        }
    }

    if (sameChannels)
        rightBehind = true;

    const auto totalLatency = lookaheadDelay + crossoverDelay;

    for (int i = 0; i < numSamples; ++i)
    {
        std::array<double, 2> outputs {};
        auto rawRead = rawPosition - crossoverDelay, gainRead = gainPosition - crossoverDelay;

        if (rawRead < 0)
            rawRead += rawSize;

        if (gainRead < 0)
            gainRead += gainSize;

        for (size_t c = 0; c < (size_t) numAudioChannels; ++c)
        {
            auto reference = (double) delayed[c][(size_t) i];
            auto gain = gains[c][(size_t) i];
            auto lowGain = lowGains[c][(size_t) i];
            double band, lowBand = 0.0;
            auto shelved = false;
            auto shelfOutput = 0.0;

            if (activeLinear)
            {
                // The raw signal and the gain wait for the crossover.
                auto& raw = rawLines[c];
                raw[(size_t) rawPosition] = (float) reference;
                reference = raw[(size_t) rawRead];

                auto& gainLine = gainLines[c];
                gainLine[(size_t) gainPosition] = gain;
                gain = gainLine[(size_t) gainRead];

                if (activeDual)
                {
                    // Five bands (four with a shelf): Low is band 1, High band 3.
                    auto& lowLine = lowGainLines[c];
                    lowLine[(size_t) gainPosition] = lowGain;
                    lowGain = lowLine[(size_t) gainRead];

                    band = bandScratch[(size_t) ((3 * 2 + (int) c) * maxChunk + i)];
                    lowBand = bandScratch[(size_t) ((1 * 2 + (int) c) * maxChunk + i)];
                }
                else
                {
                    band = bandScratch[(size_t) ((1 * 2 + (int) c) * maxChunk + i)];
                    lowGain = 1.0;
                }
            }
            else if (activeShelf && energyLevel)
            {
                // DS-S2: LP + sqrt (g) k BP + g HP, written as the input and the two differences,
                // so a gain of exactly 1 gives the input exactly.
                const auto& shelf = shelfFor (shelves[c], gain, splitWarped[(size_t) i], splitQ[(size_t) i]);
                const auto out = splits[c].tick (shelf, reference);
                band = 0.0;
                shelfOutput = reference + (std::sqrt (gain) - 1.0) * shelf.k * out.band + (gain - 1.0) * out.high;
                shelved = true;
            }
            else if (activeShelf)
            {
                band = splits[c].tick (splitCoefficients[(size_t) i], reference).high;
            }
            else
            {
                const auto& bell = bellFor (bells[c], gain, splitWarped[(size_t) i], splitQ[(size_t) i]);
                band = bell.k * splits[c].tick (bell, reference).band;
            }

            // At a gain of exactly 1, (gain - 1) is exactly 0 and the output is the input.
            auto processed = settings.wide ? reference * gain : (shelved ? shelfOutput : reference + (gain - 1.0) * band);

            // Phase 4 Wave 2: the Low band's cut, after the High band's (Split), or the deeper of
            // the two (Wide). Not run at all while the band is off.
            if (lowInChunk)
            {
                if (settings.wide)
                {
                    processed = reference * std::min (gain, lowGain);
                }
                else if (activeLinear)
                {
                    processed += (lowGain - 1.0) * lowBand;
                }
                else
                {
                    const auto& bell = bellFor (lowBells[c], lowGain, lowSplitWarped[(size_t) i], lowSplitQ[(size_t) i]);
                    lowBand = bell.k * lowSplits[c].tick (bell, processed).band;
                    processed += (lowGain - 1.0) * lowBand;
                }
            }
            outputs[c] = settings.listen ? reference - processed : processed;
        }

        if (midSide)
            outputs = { outputs[0] + outputs[1], outputs[0] - outputs[1] };

        if (activeLinear)
        {
            if (++rawPosition == rawSize)
                rawPosition = 0;

            if (++gainPosition == gainSize)
                gainPosition = 0;
        }

        const auto fade = switchGain.next();
        const auto out = outputGain.next();
        const auto bypass = bypassMix.next();

        // Written before it's read, so a latency of 0 reads this very sample.
        const auto dryLeft = sanitise (left[i]);
        dryLines[0][(size_t) dryPosition] = dryLeft;
        dryLines[1][(size_t) dryPosition] = right != nullptr ? sanitise (right[i]) : dryLeft;

        auto readPosition = dryPosition - totalLatency;

        if (readPosition < 0)
            readPosition += drySize;

        const float dry[2] { dryLines[0][(size_t) readPosition], dryLines[1][(size_t) readPosition] };

        if (++dryPosition == drySize)
            dryPosition = 0;

        const auto wetLeft = outputs[0] * out * fade;
        const auto wetRight = outputs[1] * out * fade;

        // Fully bypassed, the dry signal passes untouched.
        left[i] = bypass >= 1.0 ? dry[0] : (float) (wetLeft + ((double) dry[0] - wetLeft) * bypass);

        if (right != nullptr)
            right[i] = bypass >= 1.0 ? dry[1] : (float) (wetRight + ((double) dry[1] - wetRight) * bypass);

        if (holdOffSamples > 0)
            --holdOffSamples;
    }

    // The editor's meters.
    auto shown = reduction.load (std::memory_order_relaxed);
    const auto reductionDb = (float) chunkReduction;

    while (reductionDb > shown && ! reduction.compare_exchange_weak (shown, reductionDb, std::memory_order_relaxed))
    {
    }

    auto shownLow = lowReduction.load (std::memory_order_relaxed);
    const auto lowReductionDb = (float) chunkLowReduction;

    while (lowReductionDb > shownLow && ! lowReduction.compare_exchange_weak (shownLow, lowReductionDb, std::memory_order_relaxed))
    {
    }
}

void DeEsser::pushHistory (const HistoryColumn& column) noexcept
{
    const auto write = historyWrite.load (std::memory_order_relaxed);
    history[(size_t) write] = column;
    historyWrite.store ((write + 1) % historyCapacity, std::memory_order_release);
}

int DeEsser::popHistory (HistoryColumn* destination, int maxColumns) noexcept
{
    const auto write = historyWrite.load (std::memory_order_acquire);
    auto read = historyRead.load (std::memory_order_relaxed);
    auto count = 0;

    while (read != write && count < maxColumns)
    {
        destination[count++] = history[(size_t) read];
        read = (read + 1) % historyCapacity;
    }

    historyRead.store (read, std::memory_order_relaxed);
    return count;
}

} // namespace fancy::dsp
