#include "GateDsp.h"

#include <fancy/dsp/Compression.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>

namespace
{
constexpr double butterworthQ = 0.70710678118654752;
constexpr double parameterMs = 20.0, filterMs = 30.0, preOpenSmoothingMs = 50.0;
constexpr double switchFadeMs = 5.0;
constexpr double highpassOffEdgeHz = 20.5, lowpassOffEdgeHz = 21900.0;
constexpr double sidechainSilentDb = -90.0, mainActiveDb = -60.0, sidechainWarningSeconds = 2.0;
constexpr int fixedVelocity = 100;

// Phase 6 round 2 (GATE-11): the Q of each second-order section of a Butterworth cascade of 2, 4
// and 8 poles.
constexpr double butterworthQs[3][4] {
    { 0.70710678118654752, 0.0, 0.0, 0.0 },
    { 0.54119610014619698, 1.30656296487637652, 0.0, 0.0 },
    { 0.50979557910415917, 0.60134488693504528, 0.89997622313641570, 2.56291544774150617 },
};

// GATE-10: the release's multiplier stays within these, and a hit moves the typical one an eighth
// of the way.
constexpr double hitMultiplierMin = 0.25, hitMultiplierMax = 4.0, hitTypicalStep = 1.0 / 8.0, hitDbPerDoubling = 6.0;

double sanitise (float sample) noexcept
{
    return std::isfinite (sample) ? (double) sample : 0.0;
}

int nextPowerOfTwo (int value) noexcept
{
    auto size = 1;

    while (size < value)
        size <<= 1;

    return size;
}

float whiteNoise (std::uint32_t& state) noexcept
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;

    return (float) ((double) state / 2147483648.0 - 1.0);
}

double peakDb (double peak) noexcept
{
    return 20.0 * std::log10 (std::max (peak, 1.0e-10));
}
} // namespace

// Machine ---------------------------------------------------------------------------------

GateDsp::Machine::Event GateDsp::Machine::stepOver (bool overOpen, bool overClose, double attackStep, double releaseStep, int holdSamples) noexcept
{
    // A re-trigger needs the level to have been under Threshold since the last opening.
    if (! overOpen)
        armed = true;

    const auto trigger = armed && overOpen;

    switch (state)
    {
        case closed:
            if (trigger)
            {
                state = opening;
                armed = false;
                return opened;
            }

            break;

        case closing:
            if (trigger)
            {
                state = opening;
                armed = false;
                return retriggered;
            }

            position -= releaseStep;

            if (position <= 0.0)
            {
                position = 0.0;
                state = closed;
                return shut;
            }

            break;

        case opening:
            position += attackStep;

            if (position >= 1.0)
            {
                position = 1.0;
                state = open;
            }

            break;

        case open:
            if (! overClose)
            {
                state = hold;
                holdLeft = holdSamples;
            }

            break;

        case hold:
            if (trigger)
            {
                state = open;
                armed = false;
            }
            else if (overClose)
            {
                state = open;
            }
            else if (--holdLeft <= 0)
            {
                state = closing;
            }

            break;
    }

    return none;
}

GateDsp::Machine::Event GateDsp::Machine::stepTransient (bool hit, double attackStep, double releaseStep, int holdSamples) noexcept
{
    // A hit opens it, or re-opens it from where it is, with no jump.
    if (hit)
    {
        const auto wasClosed = state == closed;
        state = opening;
        holdLeft = holdSamples;
        return wasClosed ? opened : retriggered;
    }

    switch (state)
    {
        case opening:
            position += attackStep;

            if (position >= 1.0)
            {
                position = 1.0;
                state = hold;
            }

            break;

        case open:
        case hold:
            // Hold runs out whatever the level, so a held sound can't keep it open.
            if (--holdLeft <= 0)
                state = closing;

            break;

        case closing:
            position -= releaseStep;

            if (position <= 0.0)
            {
                position = 0.0;
                state = closed;
                return shut;
            }

            break;

        case closed:
            break;
    }

    return none;
}

// Helpers ---------------------------------------------------------------------------------

double GateDsp::smallestMeanSquareAt (double thresholdDb) noexcept
{
    const auto passes = [thresholdDb] (double meanSquare) { return fancy::dsp::DetectorFilter::toDb (meanSquare) >= thresholdDb; };
    const auto infinity = std::numeric_limits<double>::infinity();

    // A mean square is never negative, so 0 passing means every one does.
    if (passes (0.0))
        return 0.0;

    if (! passes (infinity))
        return std::numeric_limits<double>::quiet_NaN();

    // Non-negative doubles sort as their bit patterns do. under fails, above passes.
    auto under = std::bit_cast<std::uint64_t> (0.0);
    auto above = std::bit_cast<std::uint64_t> (infinity);

    while (above - under > 1)
    {
        const auto middle = under + (above - under) / 2;

        if (passes (std::bit_cast<double> (middle)))
            above = middle;
        else
            under = middle;
    }

    return std::bit_cast<double> (above);
}

void GateDsp::SlidingMaximum::allocate (int capacityToUse)
{
    capacity = std::max (2, capacityToUse);
    values.assign ((size_t) capacity, 0.0);
    indices.assign ((size_t) capacity, 0);
    clear();
}

// The largest of the values pushed with an index within length of this one.
double GateDsp::SlidingMaximum::push (double value, std::int64_t index, int length) noexcept
{
    while (head != tail)
    {
        const auto last = (tail == 0 ? capacity : tail) - 1;

        if (values[(size_t) last] > value)
            break;

        tail = last;
    }

    values[(size_t) tail] = value;
    indices[(size_t) tail] = index;

    if (++tail == capacity)
        tail = 0;

    while (index - indices[(size_t) head] >= length)
        if (++head == capacity)
            head = 0;

    return values[(size_t) head];
}

int GateDsp::velocityFor (double peakDbValue) noexcept
{
    const auto amount = std::clamp ((peakDbValue + 60.0) / 60.0, 0.0, 1.0);
    return std::clamp (1 + (int) std::lround (amount * 126.0), 1, 127);
}

double GateDsp::noteLatenessMs (const Targets& targets) noexcept
{
    if (! targets.midi || ! targets.velocityFromLevel)
        return 0.0;

    if (! targets.lookahead)
        return targets.velocityWindowMs;

    // Phase 6 round 2 (GATE-14): Pre-open is limited to the lookahead's length.
    const auto length = targets.lookaheadLengthMs;
    return std::max (0.0, targets.velocityWindowMs - (length - std::min (targets.preOpenMs, length)));
}

// Setup -------------------------------------------------------------------------------------

void GateDsp::prepare (double sampleRate)
{
    rate = sampleRate;
    trigger.prepare (sampleRate);
    trigger.setPulse (true);
    lookaheadSamples = (int) std::lround (lookaheadMs * 0.001 * rate);
    activeLength = lookaheadSamples;
    ringSize = nextPowerOfTwo (lookaheadSamples + 8);
    ringMask = ringSize - 1;

    for (int ch = 0; ch < 2; ++ch)
    {
        audioRing[ch].assign ((size_t) ringSize, 0.0f);
        filteredRing[ch].assign ((size_t) ringSize, 0.0f);

        for (int band = 0; band < maxBands; ++band)
        {
            gainRing[band][ch].assign ((size_t) ringSize, 0.0f);
            bandRing[band][ch].assign ((size_t) ringSize, 0.0f);
        }
    }

    // Phase 4 Wave 3: the band stage.
    audioCrossover.prepare (sampleRate, true);
    detectorCrossover.prepare (sampleRate, true);

    for (auto& depth : depths)
        depth.setTime (parameterMs, rate);

    openRing.assign ((size_t) ringSize, 0.0f);

    // P6-GATE-2.
    heldWindow = std::max (1, (int) std::lround (heldLevelMs * 0.001 * rate));

    for (auto& band : heldLevels)
        for (auto& held : band)
            held.allocate (heldWindow + 2);

    for (auto* smoother : { &logHighpass, &logLowpass, &highpassBlend, &lowpassBlend, &rms })
        smoother->setTime (filterMs, rate);

    for (auto* smoother : { &wet, &dry, &noise, &output, &curveRange })
        smoother->setTime (parameterMs, rate);

    duckBlend.setTime (switchFadeMs / 5.0, rate);
    upBlend.setTime (switchFadeMs / 5.0, rate);

    bypass.setTime (10.0, rate);
    switchGain.setTime (switchFadeMs / 5.0, rate);
    preOpen.setTime (preOpenSmoothingMs, rate);

    reset();
}

void GateDsp::clearRings() noexcept
{
    for (int ch = 0; ch < 2; ++ch)
    {
        std::fill (audioRing[ch].begin(), audioRing[ch].end(), 0.0f);
        std::fill (filteredRing[ch].begin(), filteredRing[ch].end(), 0.0f);

        for (int band = 0; band < maxBands; ++band)
        {
            std::fill (gainRing[band][ch].begin(), gainRing[band][ch].end(), 0.0f);
            std::fill (bandRing[band][ch].begin(), bandRing[band][ch].end(), 0.0f);
        }
    }

    std::fill (openRing.begin(), openRing.end(), 0.0f);
}

void GateDsp::resetBands() noexcept
{
    for (int band = 0; band < maxBands; ++band)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            expanderDb[band][ch] = 0.0;
            transientLevel[band][ch] = transientAverage[band][ch] = 0.0;
            transientArmed[band][ch] = true;
            boostDb[band][ch] = heldBoostDb[band][ch] = 0.0;
            boostHoldLeft[band][ch] = 0;
            detectors[band][ch].reset();
            machines[band][ch].reset();
            cachedPosition[band][ch] = -1.0;
            cachedGain[band][ch] = 0.0;
            heldLevels[band][ch].clear();
            expanderHeldDb[band][ch] = 0.0;
            expanderHoldLeft[band][ch] = 0;
        }

        // Phase 6 round 2: the detector's cascades belong to band 0's detector.
        if (band == 0)
            resetSteep();

        bandReductions[(size_t) band].store (0.0f, std::memory_order_relaxed);
        bandOpen[(size_t) band].store (false, std::memory_order_relaxed);
    }

    audioCrossover.reset();
    detectorCrossover.reset();
    velocityBand = 0;
}

void GateDsp::reset()
{
    heldNotes = 0;
    numIncomingNotes = 0;
    trigger.reset();

    for (auto& bleed : bleedLevels)
        bleed.reset();

    clearRings();
    resetBands();

    // Every state is cleared, so the two channels' are the same (P6-GATE-4), the cuts start from
    // rest (P6-CORE-8), and the thresholds are found again (P6-GATE-7).
    rightInSync = true;
    highpassRested = lowpassRested = false;

    for (int band = 0; band < maxBands; ++band)
        openAtDb[band] = openAtMs[band] = closeAtDb[band] = closeAtMs[band] = std::numeric_limits<double>::quiet_NaN();

    hitPending = hitSeen = false;
    hitPeak = hitTypicalDb = 0.0;
    hitMultiplier = 1.0;
    lastNoteVelocity = 1.0f;

    queued = 0;
    noteSounding = false;
    velocityPending = false;
    lastOnTime = -1;
    silentSidechainSeconds = 0.0;
    sidechainMissing.store (false);
}

std::array<double, GateDsp::maxBands - 1> GateDsp::sanitisedCrossovers (const Targets& targets, int bands) noexcept
{
    auto hz = targets.crossoverHz;
    fancy::dsp::sanitiseCrossovers (hz.data(), std::clamp (bands, 1, (int) maxBands) - 1);
    return hz;
}

void GateDsp::configureCrossovers (const Targets& targets, int bands, bool snap) noexcept
{
    const auto count = std::clamp (bands, 1, (int) maxBands);
    const auto hz = sanitisedCrossovers (targets, count);

    for (auto* crossover : { &audioCrossover, &detectorCrossover })
    {
        crossover->setSteep (targets.crossoverLr48);
        crossover->setBandCount (count);
        crossover->setFrequencies (hz.data(), count - 1);

        if (snap)
            crossover->snap();
    }
}

void GateDsp::setTargets (const Targets& targets) noexcept
{
    current = targets;
    current.bands = std::clamp (targets.bands, 1, (int) maxBands);

    // Phase 4 Wave 3: the crossovers follow the bands in use, which change through the switch fade.
    configureCrossovers (targets, activeBands, false);

    for (int band = 0; band < maxBands; ++band)
        depths[(size_t) band].setTarget (std::clamp (targets.bandDepth[(size_t) band], 0.0, 1.0));

    trigger.setStep (targets.syncStepBeats);
    trigger.setShape (targets.syncShape);

    const auto limit = 0.45 * rate;

    logHighpass.setTarget (std::log (std::min (targets.highpassHz, limit)));
    logLowpass.setTarget (std::log (std::min (targets.lowpassHz, limit)));
    highpassBlend.setTarget (targets.highpassHz <= highpassOffEdgeHz ? 0.0 : 1.0);
    lowpassBlend.setTarget (targets.lowpassHz >= lowpassOffEdgeHz ? 0.0 : 1.0);
    rms.setTarget (targets.rmsMs);

    // Phase 6 round 2 (GATE-11): a new slope starts its cascades from rest.
    const auto slope = targets.detectorSlope >= 48 ? 48 : targets.detectorSlope >= 24 ? 24 : 12;

    if (slope != activeSlope)
    {
        activeSlope = slope;
        sections = slope == 48 ? 4 : slope == 24 ? 2 : 1;
        resetSteep();
        updateFilters();
    }

    wet.setTarget (targets.wetGain);
    dry.setTarget (targets.dryGain);
    noise.setTarget (targets.noiseGain);
    output.setTarget (targets.outputGain);
    bypass.setTarget (targets.bypass ? 1.0 : 0.0);
    preOpen.setTarget (std::clamp (targets.preOpenMs, 0.0, std::clamp (targets.lookaheadLengthMs, 0.0, lookaheadMs)) * 0.001 * rate);
    preOpenStale = true;
    curveRange.setTarget (targets.rangeDb <= rangeFloorDb ? 0.0 : std::pow (10.0, std::min (0.0, targets.rangeDb) / 20.0));
    duckBlend.setTarget (targets.duck ? 1.0 : 0.0);
    upBlend.setTarget (targets.upward ? 1.0 : 0.0);
}

void GateDsp::snapToTargets (const Targets& targets) noexcept
{
    setTargets (targets);

    for (auto* smoother : { &logHighpass, &logLowpass, &highpassBlend, &lowpassBlend, &rms, &wet, &dry, &noise, &output, &bypass, &preOpen,
                            &curveRange, &duckBlend, &upBlend })
        smoother->snapToTarget();

    for (auto& depth : depths)
        depth.snapToTarget();

    activeLookahead = targets.lookahead;
    activeLength = lengthFor (targets);
    holdOffSamples = 0;
    switchGain.snapTo (1.0);

    // Phase 4 Wave 3.
    if (current.bands != activeBands)
    {
        activeBands = current.bands;
        resetBands();
    }

    configureCrossovers (current, activeBands, true);
    shownBands.store (activeBands, std::memory_order_relaxed);

    for (auto& band : cachedPosition)
        band[0] = band[1] = -1.0;
    updateCurveRangeDb();

    updateFilters();
    rmsCoefficient = fancy::dsp::timeCoefficient (rms.getCurrent(), rate);
}

void GateDsp::updateFilters() noexcept
{
    highpassCoefficients.set (std::exp (logHighpass.getCurrent()), butterworthQ, rate);
    lowpassCoefficients.set (std::exp (logLowpass.getCurrent()), butterworthQ, rate);

    // Phase 6 round 2 (GATE-11): only the cascades need more.
    if (sections > 1)
    {
        const auto* qs = butterworthQs[sections == 4 ? 2 : 1];

        for (int s = 0; s < sections; ++s)
        {
            steepHighCoefficients[(size_t) s].set (std::exp (logHighpass.getCurrent()), qs[s], rate);
            steepLowCoefficients[(size_t) s].set (std::exp (logLowpass.getCurrent()), qs[s], rate);
        }
    }
}

void GateDsp::resetSteep() noexcept
{
    for (int ch = 0; ch < 2; ++ch)
    {
        for (auto* cascade : { &steepHigh[ch], &steepLow[ch], &bleedBelow[ch], &bleedAbove[ch] })
            for (auto& section : *cascade)
                section.reset();

        bleedAboveLevels[ch].reset();
    }
}

int GateDsp::lengthFor (const Targets& targets) const noexcept
{
    return std::clamp ((int) std::lround (targets.lookaheadLengthMs * 0.001 * rate), 1, lookaheadSamples);
}

// Phase 6 round 2 (GATE-11, GATE-8). The cuts as the revised filterDetector runs them (a cut whose
// blend is 0 isn't run), each a cascade of `sections` second-order sections. With complement, below
// and above receive what lies under the Highpass and over the Lowpass: Butterworth low- and
// high-passes of the same order and corner, power-complementary to the cuts. At 12 dB/oct the
// SVF's other output is that filter.
double GateDsp::filterSteep (int ch, double in, double highBlend, double lowBlend, bool complement, double& below, double& above) noexcept
{
    auto& detector = detectors[0][ch];
    below = above = 0.0;
    auto afterHighPass = in;

    if (highBlend != 0.0)
    {
        double high;

        if (sections == 1)
        {
            const auto outputs = detector.highPass.tick (highpassCoefficients, in);
            high = outputs.high;
            below = outputs.low;
        }
        else
        {
            high = in;

            for (int s = 0; s < sections; ++s)
                high = steepHigh[ch][(size_t) s].tick (steepHighCoefficients[(size_t) s], high).high;

            if (complement)
            {
                below = in;

                for (int s = 0; s < sections; ++s)
                    below = bleedBelow[ch][(size_t) s].tick (steepHighCoefficients[(size_t) s], below).low;
            }
        }

        below *= highBlend;
        afterHighPass = in + (high - in) * highBlend;
    }

    if (lowBlend == 0.0)
        return afterHighPass;

    double low;

    if (sections == 1)
    {
        const auto outputs = detector.lowPass.tick (lowpassCoefficients, afterHighPass);
        low = outputs.low;
        above = outputs.high;
    }
    else
    {
        low = afterHighPass;

        for (int s = 0; s < sections; ++s)
            low = steepLow[ch][(size_t) s].tick (steepLowCoefficients[(size_t) s], low).low;

        if (complement)
        {
            above = afterHighPass;

            for (int s = 0; s < sections; ++s)
                above = bleedAbove[ch][(size_t) s].tick (steepLowCoefficients[(size_t) s], above).high;
        }
    }

    above *= lowBlend;
    return afterHighPass + (low - afterHighPass) * lowBlend;
}

// Gain --------------------------------------------------------------------------------------

void GateDsp::updateCurveRangeDb() noexcept
{
    const auto gain = curveRange.getCurrent();
    curveRangeDb = gain >= 1.0 ? 0.0 : std::max (curveFloorDb, 20.0 * std::log10 (std::max (gain, 1.0e-12)));

    // Phase 6 round 2 (GATE-S3): the curve runs to -80 dB, less as much as the Range's gain is
    // under -80 dB, so the floor is the Range's own gain, 0 at -inf, and moves without a step.
    revisedRangeDb = gain >= 1.0 ? 0.0 : std::max (rangeFloorDb, 20.0 * std::log10 (std::max (gain, 1.0e-12)));
    revisedSubtract = std::max (0.0, std::pow (10.0, rangeFloorDb / 20.0) - gain);
}

void GateDsp::revisedCurve (int band, double& rangeDb, double& subtract) const noexcept
{
    rangeDb = revisedRangeDb;
    subtract = revisedSubtract;

    // A band whose share of the Range is under all of it gets the plain curve at its share.
    if (activeBands > 1)
    {
        const auto depth = depths[(size_t) band].getCurrent();
        rangeDb = revisedRangeDb * depth;

        if (depth < 1.0)
            subtract = 0.0;
    }
}

double GateDsp::revisedFloor (int band) const noexcept
{
    double rangeDb, subtract;
    revisedCurve (band, rangeDb, subtract);
    return (rangeDb == 0.0 ? 1.0 : std::pow (10.0, rangeDb / 20.0)) - subtract;
}

double GateDsp::gainFor (double position, int band, bool rising) noexcept
{
    // Phase 4 Wave 3: a band's Range is its share of the Range knob's depth in dB (-inf counts as
    // curveFloorDb). One band is the whole depth, exactly as before.
    const auto multiband = activeBands > 1;
    const auto depth = multiband ? depths[(size_t) band].getCurrent() : 1.0;
    const auto range = multiband ? curveRangeDb * depth : curveRangeDb;
    const auto blend = duckBlend.getCurrent();

    // Fully shut at -inf is exact silence, not -120 dB.
    if (curveRange.isSettled() && curveRange.getCurrent() <= 0.0 && duckBlend.isSettled()
        && (! multiband || (depth >= 1.0 && depths[(size_t) band].isSettled()))
        && ((blend == 0.0 && position <= 0.0) || (blend == 1.0 && position >= 1.0)))
        return 0.0;

    const auto shaped = 0.5 - 0.5 * std::cos (std::numbers::pi * position);
    const auto toGain = [] (double db) { return db == 0.0 ? 1.0 : std::pow (10.0, db / 20.0); };

    // Phase 6 round 2 (GATE-S1, S3): opening (or ducking) in linear gain, closing (or recovering)
    // in dB as before, on the -80 dB curve less its floor at -inf. Both meet at the ends.
    if (current.dspRevision >= 2)
    {
        double revisedRange, subtract;
        revisedCurve (band, revisedRange, subtract);
        const auto shutGain = toGain (revisedRange) - subtract;

        const auto revisedGate = blend < 1.0 ? (rising ? shutGain + (1.0 - shutGain) * shaped : toGain (revisedRange * (1.0 - shaped)) - subtract * (1.0 - shaped)) : 0.0;
        const auto revisedDuck = blend > 0.0 ? (rising ? 1.0 - (1.0 - shutGain) * shaped : toGain (revisedRange * shaped) - subtract * shaped) : 0.0;

        return std::max (0.0, revisedGate + (revisedDuck - revisedGate) * blend);
    }

    const auto gateGain = blend < 1.0 ? toGain (range * (1.0 - shaped)) : 0.0;
    const auto duckGain = blend > 0.0 ? toGain (range * shaped) : 0.0;

    return gateGain + (duckGain - gateGain) * blend;
}

// Phase 6 round 2 (GATE-S1): a retrigger during the release goes on from the gain it has, on the
// opening curve: the position whose opening gain is the closing curve's gain here.
void GateDsp::reopenFromRelease (Machine& machine, int band) noexcept
{
    if (machine.position <= 0.0 || machine.position >= 1.0)
        return;

    const auto shutGain = revisedFloor (band);

    if (shutGain >= 1.0)
        return;

    const auto gain = gainFor (machine.position, band, false);
    const auto ducking = duckBlend.getCurrent() >= 0.5;
    const auto share = std::clamp (ducking ? (1.0 - gain) / (1.0 - shutGain) : (gain - shutGain) / (1.0 - shutGain), 0.0, 1.0);

    machine.position = std::acos (1.0 - 2.0 * share) / std::numbers::pi;
}

// MIDI --------------------------------------------------------------------------------------

void GateDsp::schedule (std::int64_t time, bool on, int velocity) noexcept
{
    if (queued >= maxQueuedEvents)
        return;

    // Kept in time order.
    auto index = queued;

    while (index > 0 && queue[(size_t) index - 1].time > time)
    {
        queue[(size_t) index] = queue[(size_t) index - 1];
        --index;
    }

    queue[(size_t) index] = { time, on, activeNote, activeChannel, velocity };
    ++queued;
}

void GateDsp::midiEvent (Machine::Event event, std::int64_t detectorTime) noexcept
{
    // Where the change is heard: Pre-open ahead of the delayed audio with Lookahead on.
    const auto heardOffset = activeLookahead ? (std::int64_t) (activeLength - (int) std::lround (preOpen.getCurrent())) : 0;
    const auto heard = detectorTime + heardOffset;

    if (event == Machine::opened || event == Machine::retriggered)
    {
        if (noteSounding || velocityPending)
        {
            schedule (std::max (heard, lastOnTime + 1), false, 0);
            noteSounding = false;
            velocityPending = false;
        }

        activeNote = current.note;
        activeChannel = current.channel;

        if (current.velocityFromLevel)
        {
            velocityPending = true;
            velocityPeak = 0.0;
            velocityHeard = heard;
            velocityDue = detectorTime + (std::int64_t) std::max (1L, std::lround (current.velocityWindowMs * 0.001 * rate));
        }
        else
        {
            schedule (heard, true, fixedVelocity);
            lastOnTime = heard;
            noteSounding = true;
        }
    }
    else if (event == Machine::shut)
    {
        // A note still waiting for its velocity goes out first, then its note-off.
        if (velocityPending)
        {
            const auto onTime = std::max (velocityHeard, velocityDue);
            schedule (onTime, true, velocityFor (peakDb (velocityPeak)));
            lastOnTime = onTime;
            velocityPending = false;
            noteSounding = true;
        }

        if (noteSounding)
        {
            schedule (std::max (heard, lastOnTime + 1), false, 0);
            noteSounding = false;
        }
    }
}

void GateDsp::flushEvents (juce::MidiBuffer* midi, std::int64_t blockStart, int numSamples) noexcept
{
    auto sent = 0;

    while (sent < queued && queue[(size_t) sent].time < blockStart + numSamples)
    {
        const auto& event = queue[(size_t) sent];
        const auto offset = (int) std::clamp<std::int64_t> (event.time - blockStart, 0, numSamples - 1);

        if (midi != nullptr)
        {
            if (event.on)
                midi->addEvent (juce::MidiMessage::noteOn (event.channel, event.note, (juce::uint8) event.velocity), offset);
            else
                midi->addEvent (juce::MidiMessage::noteOff (event.channel, event.note), offset);
        }

        ++sent;
    }

    if (sent > 0)
    {
        std::copy (queue.begin() + sent, queue.begin() + queued, queue.begin());
        queued -= sent;
    }
}

// History -----------------------------------------------------------------------------------

// P6-GATE-1: the column's values in dB, converted once. The conversions never fall as the level
// or the gain rises, so they are the largest level and the smallest gain of the column's samples,
// as v1.7.4 took them one sample at a time (a gain of 0 counts as -120 dB, as it did).
void GateDsp::pushHistory() noexcept
{
    const auto levelDb = std::max (-200.0f, (float) fancy::dsp::DetectorFilter::toDb (columnMeanSquare));
    auto gainDb = 0.0f;

    if (columnShut)
        gainDb = std::min (gainDb, -120.0f);

    if (columnSmallestGain < std::numeric_limits<double>::infinity())
        gainDb = std::min (gainDb, (float) (20.0 * std::log10 (columnSmallestGain)));

    const auto write = historyWrite.load (std::memory_order_relaxed);

    if (write - historyRead.load (std::memory_order_acquire) < historyCapacity)
    {
        history[(size_t) (write & (historyCapacity - 1))] = { levelDb, gainDb };
        historyWrite.store (write + 1, std::memory_order_release);
    }

    columnFill = 0;
    columnMeanSquare = 0.0;
    columnSmallestGain = std::numeric_limits<double>::infinity();
    columnShut = false;
}

// The detector's cuts. Revision 1 (P6-CORE-8) doesn't run a cut whose blend is exactly 0, which
// leaves the output as it was (the blend takes none of it); the cut restarts from rest when its
// blend leaves 0 (process()).
double GateDsp::filterDetector (fancy::dsp::DetectorFilter& detector, double in, double highBlend, double lowBlend, bool revised) noexcept
{
    if (! revised)
        return detector.filter (in, highpassCoefficients, lowpassCoefficients, highBlend, lowBlend);

    const auto afterHighPass = highBlend == 0.0 ? in : in + (detector.highPass.tick (highpassCoefficients, in).high - in) * highBlend;

    if (lowBlend == 0.0)
        return afterHighPass;

    return afterHighPass + (detector.lowPass.tick (lowpassCoefficients, afterHighPass).low - afterHighPass) * lowBlend;
}

int GateDsp::popHistory (HistoryColumn* destination, int maxColumns) noexcept
{
    auto read = historyRead.load (std::memory_order_relaxed);
    const auto available = historyWrite.load (std::memory_order_acquire) - read;
    const auto count = std::min (available, maxColumns);

    for (int i = 0; i < count; ++i)
        destination[i] = history[(size_t) ((read + i) & (historyCapacity - 1))];

    historyRead.store (read + count, std::memory_order_release);
    return count;
}

// Process -----------------------------------------------------------------------------------

void GateDsp::setIncomingNotes (const IncomingNote* notes, int count) noexcept
{
    numIncomingNotes = std::clamp (count, 0, (int) maxIncomingNotes);

    for (int i = 0; i < numIncomingNotes; ++i)
        incomingNotes[(size_t) i] = notes[i];
}

void GateDsp::process (float* const* main, int numMain, const float* const* sidechain, int numSidechain, int numSamples, juce::MidiBuffer* midi) noexcept
{
    using fancy::dsp::DetectorFilter;

    const auto blockStart = now;
    const auto settings = current;
    const auto revised = settings.dspRevision >= 1;   // Phase 6, P6-CORE-1: P6-GATE-2 and 3, P6-CORE-8
    const auto revision2 = settings.dspRevision >= 2;   // Phase 6 round 2: GATE-S1, S2, S3, GATE-8

    const auto minimumFade = std::max (1, (int) std::min (32.0, std::round (0.0005 * rate)));
    const auto attackSamples = std::max ((double) minimumFade, settings.attackMs * 0.001 * rate);
    const auto releaseSamples = std::max ((double) minimumFade, settings.releaseMs * 0.001 * rate);
    const auto holdSamples = (int) std::lround (settings.holdMs * 0.001 * rate);
    const auto openDb = settings.thresholdDb;
    const auto closeDb = settings.thresholdDb + settings.hysteresisDb;
    const auto usesSidechain = settings.detector >= sideLR && settings.detector <= sideR;
    const auto channelMode = settings.detector % 3;

    // Phase 4 Wave 1: each is skipped entirely at its default.
    const auto midSide = settings.detector == mid || settings.detector == side;
    const auto hostSyncing = settings.detector == hostSync;

    // Phase 4 Wave 2, v1.7.1. The MIDI trigger and Host sync bypass the detector, so Transient
    // has no effect with them. Ratio is Gate mode's, on the Level detector.
    const auto transienting = settings.transient && ! settings.midiIn && ! hostSyncing;
    const auto expanding = settings.ratio < infiniteRatio && ! settings.duck && ! settings.upward && ! transienting;
    const auto upSlope = settings.upRatio - 1.0;
    const auto transientAttack = 1.0 - std::exp (-1.0 / (0.001 * rate));
    const auto transientRelease = 1.0 - std::exp (-1.0 / (0.020 * rate));
    const auto transientAverageStep = 1.0 - std::exp (-1.0 / (0.050 * rate));
    const auto expanderSlope = settings.ratio - 1.0;
    const auto expanderFloorDb = settings.rangeDb <= rangeFloorDb ? curveFloorDb : settings.rangeDb;
    const auto expanderAttack = 1.0 - std::exp (-1.0 / attackSamples);
    const auto expanderRelease = 1.0 - std::exp (-1.0 / releaseSamples);
    auto nextNote = 0;

    // Phase 6 round 2 (GATE-10): Hit decay scales the machine's release by each hit's multiplier.
    const auto hitDecaying = settings.hitDecay > 0.0;
    const auto hitWindow = (std::int64_t) std::max (1L, std::lround (settings.velocityWindowMs * 0.001 * rate));

    // GATE-S5: the expander's soft knee, skipped at 0 dB.
    const auto kneeDb = std::max (0.0, settings.kneeDb);

    // P6-GATE-2 and 3 (revision 1): the Level detector's machine and the expander hear the held
    // level, and their own Hold is shortened by the held window, so the total is max (Hold, 25 ms).
    // Not for the MIDI trigger or Host sync's pulse, which aren't levels.
    const auto holdingLevel = revised && ! settings.midiIn && ! hostSyncing && ! transienting;
    const auto machineHold = holdingLevel ? std::max (0, holdSamples - heldWindow) : holdSamples;

    if (! settings.midiIn)
        heldNotes = 0;
    const auto numChannels = std::min (numMain, 2);

    // P6-GATE-4: on a mono bus whose detector hears the same on both channels, only the left is
    // worked out and the right takes its values, as v1.7.4's right came out the same to the bit.
    // That holds only while the right's state has stayed the left's, from the last reset; once a
    // block isn't mono, the crossovers' right channels (skipped while mono) catch up, and every
    // later block runs both channels.
    if (rightInSync && ! (numMain == 1 && (! usesSidechain || numSidechain <= 1)))
    {
        audioCrossover.copyChannelState (0, 1);
        detectorCrossover.copyChannelState (0, 1);
        rightInSync = false;
    }

    const auto mono = rightInSync;
    const auto workedChannels = mono ? 1 : 2;

    // Lookahead and (Phase 4 Wave 3) the band count change through a fade out, a swap and a fade
    // back in, as deliberate settings; and (Phase 6 round 2, GATE-14) the lookahead's length.
    const auto wantedLength = lengthFor (settings);

    if (settings.lookahead != activeLookahead || settings.bands != activeBands || (settings.lookahead && wantedLength != activeLength))
    {
        switchGain.setTarget (0.0);

        if (switchGain.isSettled())
        {
            // A sounding note ends here, so the change can't leave one stuck.
            if (noteSounding || velocityPending)
            {
                schedule (std::max (now, lastOnTime + 1), false, 0);
                noteSounding = false;
                velocityPending = false;
            }

            activeLookahead = settings.lookahead;
            activeLength = wantedLength;
            clearRings();
            holdOffSamples = activeLookahead ? activeLength : 0;

            if (settings.bands != activeBands)
            {
                activeBands = settings.bands;
                resetBands();
                configureCrossovers (settings, activeBands, true);
                shownBands.store (activeBands, std::memory_order_relaxed);
            }
        }
    }
    else if (holdOffSamples <= 0)
    {
        switchGain.setTarget (1.0);
    }

    // Phase 4 Wave 3: one band is the gate as it was. With more, the detector's Lowpass, Highpass
    // and De-bleed are out (decision 3 A): each band's detector is already its band.
    const auto numBands = activeBands;
    const auto multiband = numBands > 1;
    const auto deBleeding = settings.deBleed > 0.0 && ! hostSyncing && ! multiband;

    // P6-GATE-7: each band's thresholds as mean squares, found again only when they move. The
    // machine compares mean squares unless the threshold moves every sample (De-bleed) or the
    // level is the MIDI trigger's.
    const auto linearCompare = ! deBleeding && ! settings.midiIn;
    double bandOpenDbs[maxBands], bandCloseDbs[maxBands];

    for (int band = 0; band < numBands; ++band)
    {
        bandOpenDbs[band] = multiband ? openDb + settings.bandOffsetDb[(size_t) band] : openDb;
        bandCloseDbs[band] = multiband ? closeDb + settings.bandOffsetDb[(size_t) band] : closeDb;

        // Upward has no hysteresis: it boosts while the level is over Threshold.
        const auto closeAt = settings.upward ? bandOpenDbs[band] : bandCloseDbs[band];

        if (linearCompare && ! transienting)
        {
            if (! (openAtDb[band] == bandOpenDbs[band]))
            {
                openAtDb[band] = bandOpenDbs[band];
                openAtMs[band] = smallestMeanSquareAt (bandOpenDbs[band]);
            }

            if (! (closeAtDb[band] == closeAt))
            {
                closeAtDb[band] = closeAt;
                closeAtMs[band] = smallestMeanSquareAt (closeAt);
            }
        }
    }

    // P6-GATE-1: the meters keep the smallest gain (0 apart) and convert it once, at the end.
    auto smallestGain = std::numeric_limits<double>::infinity();
    auto shutSeen = false;
    double bandSmallestGain[maxBands] { smallestGain, smallestGain, smallestGain };
    bool bandShutSeen[maxBands] {};

    const auto noteGain = [] (double gain, double& smallest, bool& shut)
    {
        if (gain > 0.0)
            smallest = std::min (smallest, gain);
        else
            shut = true;
    };

    // P6-GATE-1 and 13: the column length, once a block.
    const auto columnSamples = std::max (1, (int) (historySeconds * rate / historyColumns.load (std::memory_order_relaxed)));

    auto mainPeak = 0.0, sidechainPeak = 0.0;
    const auto delay = activeLookahead ? activeLength : 0;

    for (int i = 0; i < numSamples; ++i)
    {
        if (! logHighpass.isSettled() || ! logLowpass.isSettled())
        {
            logHighpass.next();
            logLowpass.next();
            updateFilters();
        }

        if (! rms.isSettled())
            rmsCoefficient = fancy::dsp::timeCoefficient (rms.next(), rate);

        const auto highBlend = highpassBlend.next();
        const auto lowBlend = lowpassBlend.next();

        // P6-CORE-8 (revision 1): a cut coming back from fully off starts from rest.
        if (revised)
        {
            if (highBlend == 0.0)
            {
                highpassRested = true;
            }
            else if (highpassRested)
            {
                detectors[0][0].highPass.reset();
                detectors[0][1].highPass.reset();

                for (int ch = 0; ch < 2; ++ch)   // Phase 6 round 2: the cascades too
                    for (auto* cascade : { &steepHigh[ch], &bleedBelow[ch] })
                        for (auto& section : *cascade)
                            section.reset();

                highpassRested = false;
            }

            if (lowBlend == 0.0)
            {
                lowpassRested = true;
            }
            else if (lowpassRested)
            {
                detectors[0][0].lowPass.reset();
                detectors[0][1].lowPass.reset();

                for (int ch = 0; ch < 2; ++ch)
                    for (auto* cascade : { &steepLow[ch], &bleedAbove[ch] })
                        for (auto& section : *cascade)
                            section.reset();

                lowpassRested = false;
            }
        }

        // P6-GATE-13: rounded only when it moves.
        if (preOpenStale || preOpen.isSmoothing())
        {
            preOpenRounded = (int) std::lround (preOpen.next());
            preOpenStale = false;
        }

        const auto preOpenSamples = preOpenRounded;
        auto curveMoving = ! curveRange.isSettled() || ! duckBlend.isSettled();
        if (! curveRange.isSettled())
        {
            curveRange.next();
            updateCurveRangeDb();
        }

        duckBlend.next();
        const auto upAmount = upBlend.next();

        if (multiband)
        {
            for (int band = 0; band < numBands; ++band)
            {
                auto& depth = depths[(size_t) band];

                if (! depth.isSettled())
                {
                    depth.next();
                    curveMoving = true;
                }
            }
        }

        double in[2], key[2];

        for (int ch = 0; ch < 2; ++ch)
        {
            in[ch] = sanitise (main[std::min (ch, numMain - 1)][i]);
            key[ch] = numSidechain > 0 ? sanitise (sidechain[std::min (ch, numSidechain - 1)][i]) : 0.0;

            mainPeak = std::max (mainPeak, std::abs (in[ch]));
            sidechainPeak = std::max (sidechainPeak, std::abs (key[ch]));
        }

        const auto* source = usesSidechain ? key : in;
        double detectorIn[2] { channelMode == 2 ? source[1] : source[0], channelMode == 1 ? source[0] : source[1] };

        if (midSide)
            detectorIn[0] = detectorIn[1] = settings.detector == mid ? 0.5 * (in[0] + in[1]) : 0.5 * (in[0] - in[1]);

        // filtered[band][ch] is what each band's detector hears; heardDetector what Preview plays.
        // meanSquare[band][ch] is its level as a mean square (P6-GATE-7: in dB only where needed).
        double filtered[maxBands][2] {}, meanSquare[maxBands][2] {}, heardDetector[2];
        double bandAudio[maxBands * 2] {};

        // Phase 4 Wave 2: Host sync's pulse goes straight in, past the filters (they're for audio).
        // One sample at a time, so the grid lands to the sample whatever the block size.
        if (hostSyncing)
        {
            float pulse = 0.0f;
            trigger.process (&pulse, 1);
            detectorIn[0] = detectorIn[1] = (double) pulse;
        }

        // Phase 6 round 2: what lies outside the detector's band, for revision 2's De-bleed (GATE-8).
        double below[2] {}, above[2] {};
        const auto complementary = revision2 && deBleeding;

        if (! multiband)
        {
            for (int ch = 0; ch < workedChannels; ++ch)
            {
                if (hostSyncing)
                    filtered[0][ch] = detectorIn[ch];
                else if (sections > 1 || complementary)   // GATE-11's cascades, or GATE-8
                    filtered[0][ch] = filterSteep (ch, detectorIn[ch], highBlend, lowBlend, complementary, below[ch], above[ch]);
                else
                    filtered[0][ch] = filterDetector (detectors[0][ch], detectorIn[ch], highBlend, lowBlend, revised);

                meanSquare[0][ch] = detectors[0][ch].nextMeanSquare (filtered[0][ch], rmsCoefficient);
                heardDetector[ch] = filtered[0][ch];
            }

            if (mono)
            {
                if (sections > 1)
                {
                    steepHigh[1] = steepHigh[0];
                    steepLow[1] = steepLow[0];
                    bleedBelow[1] = bleedBelow[0];
                    bleedAbove[1] = bleedAbove[0];
                }

                below[1] = below[0];
                above[1] = above[0];
                detectors[0][1] = detectors[0][0];
                filtered[0][1] = filtered[0][0];
                meanSquare[0][1] = meanSquare[0][0];
                heardDetector[1] = heardDetector[0];
            }
        }
        else
        {
            // Phase 4 Wave 3: the audio and the detector split at the same crossovers. Host sync's
            // pulse isn't audio, so every band hears all of it and they open together.
            const float audioIn[2] { (float) in[0], (float) in[1] };
            audioCrossover.process (&audioIn[0], &audioIn[1], bandAudio, 1, 1, workedChannels);

            double detectorBands[maxBands * 2] {};

            if (! hostSyncing)
            {
                const float keyIn[2] { (float) detectorIn[0], (float) detectorIn[1] };
                detectorCrossover.process (&keyIn[0], &keyIn[1], detectorBands, 1, 1, workedChannels);
            }

            for (int band = 0; band < numBands; ++band)
            {
                if (mono)
                {
                    bandAudio[band * 2 + 1] = bandAudio[band * 2];
                    detectorBands[band * 2 + 1] = detectorBands[band * 2];
                }

                for (int ch = 0; ch < workedChannels; ++ch)
                {
                    filtered[band][ch] = hostSyncing ? detectorIn[ch] : detectorBands[band * 2 + ch];
                    meanSquare[band][ch] = detectors[band][ch].nextMeanSquare (filtered[band][ch], rmsCoefficient);
                }

                if (mono)
                {
                    detectors[band][1] = detectors[band][0];
                    filtered[band][1] = filtered[band][0];
                    meanSquare[band][1] = meanSquare[band][0];
                }
            }

            heardDetector[0] = detectorIn[0];
            heardDetector[1] = detectorIn[1];
        }

        const auto numMachines = settings.link ? 1 : 2;

        // The MIDI trigger: a held note opens the gate, its release closes it.
        if (settings.midiIn)
        {
            while (nextNote < numIncomingNotes && incomingNotes[(size_t) nextNote].offset <= i)
            {
                heldNotes = incomingNotes[(size_t) nextNote].on ? heldNotes + 1 : std::max (0, heldNotes - 1);

                if (incomingNotes[(size_t) nextNote].on)
                    lastNoteVelocity = incomingNotes[(size_t) nextNote].velocity;
                ++nextNote;
            }
        }

        const auto writeAt = (int) (now & ringMask);
        auto historyMeanSquare = 0.0, historyGain = 0.0, openPosition = 0.0;

        for (int band = 0; band < numBands; ++band)
        {
            // dB of the larger mean square is the larger dB, to the bit, since toDb never falls.
            const auto loudestMs = std::max (meanSquare[band][0], meanSquare[band][1]);
            const auto loudest = [&] { return DetectorFilter::toDb (loudestMs); };
            const auto levelOf = [&] (int ch) { return DetectorFilter::toDb (meanSquare[band][ch]); };
            const auto bandOpenDb = bandOpenDbs[band];
            const auto bandCloseDb = bandCloseDbs[band];

            // De-bleed: the threshold rises by how much louder the sound outside the detector's band
            // is than inside it, scaled by De-bleed.
            double raise[2] { 0.0, 0.0 };

            if (deBleeding)
            {
                double outside[2];

                for (int ch = 0; ch < workedChannels; ++ch)
                {
                    // Phase 6 round 2 (GATE-8, revision 2): the complementary outputs' level, not
                    // the input less the filtered, which counted a tone near the corner as bleed.
                    if (complementary)
                        outside[ch] = DetectorFilter::toDb (bleedLevels[ch].nextMeanSquare (below[ch], rmsCoefficient)
                                                            + bleedAboveLevels[ch].nextMeanSquare (above[ch], rmsCoefficient));
                    else
                        outside[ch] = bleedLevels[ch].levelDb (detectorIn[ch] - filtered[0][ch], rmsCoefficient);
                }

                if (mono)
                {
                    bleedLevels[1] = bleedLevels[0];
                    bleedAboveLevels[1] = bleedAboveLevels[0];
                    outside[1] = outside[0];
                }

                const auto loudestDb = loudest();

                for (int ch = 0; ch < 2; ++ch)
                    raise[ch] = settings.deBleed * std::max (0.0, settings.link ? std::max (outside[0], outside[1]) - loudestDb : outside[ch] - levelOf (ch));
            }

            // P6-GATE-2 (revision 1): each machine's held level, for the machine and the expander.
            double heldMs[2] {};

            // GATE-10: the release, scaled by the last hit's multiplier.
            const auto releaseStep = hitDecaying ? 1.0 / (releaseSamples * hitMultiplier) : 1.0 / releaseSamples;

            for (int m = 0; m < numMachines; ++m)
            {
                Machine::Event event;
                const auto wasClosing = machines[band][m].state == Machine::closing;

                if (transienting)
                {
                    // Transient: a hit is a rise of Rise dB over the level's own 50 ms average, with
                    // the level over Threshold as a floor. It re-arms once the rise has passed.
                    const auto x = settings.link ? std::max (std::abs (filtered[band][0]), std::abs (filtered[band][1])) : std::abs (filtered[band][m]);
                    auto& follower = transientLevel[band][m];
                    follower += (x - follower) * (x > follower ? transientAttack : transientRelease);
                    transientAverage[band][m] += (x - transientAverage[band][m]) * transientAverageStep;

                    const auto followerDb = 20.0 * std::log10 (std::max (follower, 1.0e-15));
                    const auto riseDb = followerDb - 20.0 * std::log10 (std::max (transientAverage[band][m], 1.0e-15));

                    if (riseDb < 0.5 * settings.riseDb)
                        transientArmed[band][m] = true;

                    const auto hit = transientArmed[band][m] && riseDb >= settings.riseDb && followerDb >= bandOpenDb + raise[m];

                    if (hit)
                        transientArmed[band][m] = false;

                    event = machines[band][m].stepTransient (hit, 1.0 / attackSamples, releaseStep, holdSamples);
                }
                else
                {
                    // Upward has no hysteresis: it boosts while the level is over Threshold.
                    const auto closeAt = settings.upward ? bandOpenDb : bandCloseDb;
                    auto heardMs = settings.link ? loudestMs : meanSquare[band][m];

                    if (holdingLevel)
                        heardMs = heldMs[m] = heldLevels[band][m].push (heardMs, now, heldWindow);

                    if (settings.midiIn)
                    {
                        const auto heard = heldNotes > 0 ? 200.0 : -400.0;
                        event = machines[band][m].step (heard, bandOpenDb + raise[m], closeAt + raise[m], 1.0 / attackSamples, releaseStep, machineHold);
                    }
                    else if (! linearCompare)
                    {
                        event = machines[band][m].step (DetectorFilter::toDb (heardMs), bandOpenDb + raise[m], closeAt + raise[m],
                                                        1.0 / attackSamples, releaseStep, machineHold);
                    }
                    else
                    {
                        event = machines[band][m].stepOver (heardMs >= openAtMs[band], heardMs >= closeAtMs[band],
                                                            1.0 / attackSamples, releaseStep, machineHold);
                    }
                }

                // Phase 6 round 2 (GATE-S1): a retrigger in the release opens on from its gain.
                if (revision2 && event == Machine::retriggered && wasClosing)
                    reopenFromRelease (machines[band][m], band);

                // GATE-10: each opening's hit is measured over the Velocity window (or, with the
                // MIDI trigger, is the note's velocity), one hit at a time across the bands.
                if (hitDecaying && m == 0 && (event == Machine::opened || event == Machine::retriggered) && ! hitPending)
                {
                    hitPending = true;
                    hitPeak = 0.0;
                    hitDue = now + (settings.midiIn ? 0 : hitWindow);
                }

                // MIDI follows the linked state, or the left channel's when unlinked. With bands
                // (decision 4 A), the note starts as the first band opens and ends as the last closes.
                if (m == 0 && settings.midi && event != Machine::none)
                {
                    auto othersOpen = false;

                    for (int other = 0; other < numBands; ++other)
                        if (other != band && machines[other][0].state != Machine::closed)
                            othersOpen = true;

                    if (! othersOpen)
                    {
                        if (event != Machine::shut)
                            velocityBand = band;

                        midiEvent (event, now);
                    }
                }
            }

            // The gain curve, written into the rings with the detector's timing.
            for (int ch = 0; ch < workedChannels; ++ch)
            {
                auto& machine = machines[band][settings.link ? 0 : ch];
                auto& position = cachedPosition[band][ch];
                auto& gain = cachedGain[band][ch];

                if (machine.position != position || curveMoving)
                {
                    position = machine.position;
                    gain = gainFor (machine.position, band, machine.state == Machine::opening);
                }

                // Ratio below inf: an expander, the level falling (ratio - 1) dB for each dB under
                // Threshold, never deeper than Range, on Attack and Release (Gate mode only).
                if (expanding)
                {
                    double heard;

                    if (settings.midiIn)
                        heard = heldNotes > 0 ? 200.0 : -400.0;
                    else if (holdingLevel)
                        heard = DetectorFilter::toDb (heldMs[settings.link ? 0 : ch]);
                    else
                        heard = settings.link ? loudest() : levelOf (ch);

                    const auto floorDb = multiband ? expanderFloorDb * std::clamp (settings.bandDepth[(size_t) band], 0.0, 1.0) : expanderFloorDb;
                    const auto under = heard - (bandOpenDb + raise[settings.link ? 0 : ch]);
                    auto target = std::max (floorDb, std::min (0.0, under * expanderSlope));

                    // Phase 6 round 2 (GATE-S5): Comp's quadratic knee turned over, W dB wide around
                    // Threshold; value and slope continuous at both edges.
                    if (kneeDb > 0.0 && under > -0.5 * kneeDb)
                    {
                        const auto past = under - 0.5 * kneeDb;
                        target = std::max (floorDb, under < 0.5 * kneeDb ? -expanderSlope * past * past / (2.0 * kneeDb) : 0.0);
                    }

                    // P6-GATE-3 (revision 1): Hold keeps the target at its largest, as Upward's.
                    if (holdingLevel)
                    {
                        if (target >= expanderHeldDb[band][ch])
                        {
                            expanderHeldDb[band][ch] = target;
                            expanderHoldLeft[band][ch] = machineHold;
                        }
                        else if (expanderHoldLeft[band][ch] > 0)
                        {
                            --expanderHoldLeft[band][ch];
                            target = expanderHeldDb[band][ch];
                        }
                        else
                        {
                            expanderHeldDb[band][ch] = target;
                        }
                    }

                    auto& expander = expanderDb[band][ch];
                    expander += (target - expander) * (target > expander ? expanderAttack : expanderRelease);

                    // P6-GATE-5: pow (10, 0) is exactly 1.
                    gain = expander == 0.0 ? 1.0 : std::pow (10.0, expander / 20.0);
                    position = -1.0;
                }

                // Upward: above Threshold the level is raised by (level - Threshold) x (Up ratio - 1)
                // dB, at most Boost, on Attack and Release, and held for Hold once it drops under.
                // With Transient, each hit is lifted by Boost along the machine's curve.
                if (upAmount > 0.0)
                {
                    const auto index = settings.link ? 0 : ch;
                    double upDb;

                    if (transienting)
                    {
                        upDb = settings.boostDb * (0.5 - 0.5 * std::cos (std::numbers::pi * machine.position));
                    }
                    else
                    {
                        auto heard = settings.midiIn ? (heldNotes > 0 ? 200.0 : -400.0) : (settings.link ? loudest() : levelOf (ch));

                        const auto over = heard - (bandOpenDb + raise[index]);
                        double want;

                        if (over >= 0.0)
                        {
                            want = std::min (settings.boostDb, over * upSlope);
                            heldBoostDb[band][ch] = want;
                            boostHoldLeft[band][ch] = holdSamples;
                        }
                        else if (boostHoldLeft[band][ch] > 0)
                        {
                            --boostHoldLeft[band][ch];
                            want = heldBoostDb[band][ch];
                        }
                        else
                        {
                            want = 0.0;
                        }

                        auto& boost = boostDb[band][ch];
                        boost += (want - boost) * (want > boost ? expanderAttack : expanderRelease);
                        upDb = boost;
                    }

                    const auto upGain = std::pow (10.0, upDb / 20.0);
                    gain = upAmount >= 1.0 ? upGain : gain + (upGain - gain) * upAmount;
                    position = -1.0;
                }

                gainRing[band][ch][(size_t) writeAt] = (float) gain;

                if (multiband)
                    bandRing[band][ch][(size_t) writeAt] = (float) bandAudio[band * 2 + ch];
            }

            if (mono)
            {
                cachedPosition[band][1] = cachedPosition[band][0];
                cachedGain[band][1] = cachedGain[band][0];
                expanderDb[band][1] = expanderDb[band][0];
                expanderHeldDb[band][1] = expanderHeldDb[band][0];
                expanderHoldLeft[band][1] = expanderHoldLeft[band][0];
                boostDb[band][1] = boostDb[band][0];
                heldBoostDb[band][1] = heldBoostDb[band][0];
                boostHoldLeft[band][1] = boostHoldLeft[band][0];
                gainRing[band][1][(size_t) writeAt] = gainRing[band][0][(size_t) writeAt];

                if (multiband)
                    bandRing[band][1][(size_t) writeAt] = bandRing[band][0][(size_t) writeAt];
            }

            // The light, the history, the Noise fader and the Gain meter follow the most open band
            // (decision 4 A); at one band, that band.
            historyMeanSquare = std::max (historyMeanSquare, loudestMs);
            historyGain = band == 0 ? cachedGain[0][0] : std::max (historyGain, cachedGain[band][0]);
            openPosition = std::max (openPosition, machines[band][0].position);
        }

        // P6-GATE-13: one cos for the most open band; the curve never falls as the position rises.
        auto openAmount = 0.5 - 0.5 * std::cos (std::numbers::pi * openPosition);

        // Phase 6 round 2 (GATE-S2): Noise follows the gate's own gain, 0 shut and 1 open (in Duck,
        // the duck's depth), the most open band's; the expander and Upward keep the open amount.
        if (revision2 && ! expanding && upAmount <= 0.0)
        {
            const auto ducking = duckBlend.getCurrent() >= 0.5;
            openAmount = 0.0;

            for (int band = 0; band < numBands; ++band)
            {
                const auto shutGain = revisedFloor (band);

                if (shutGain >= 1.0)
                    continue;

                const auto gain = cachedGain[band][0];
                const auto amount = ducking ? (1.0 - gain) / (1.0 - shutGain) : (gain - shutGain) / (1.0 - shutGain);
                openAmount = std::max (openAmount, std::clamp (amount, 0.0, 1.0));
            }
        }

        // GATE-10: the hit's peak, from the full-band detector, then its multiplier.
        if (hitPending)
        {
            if (settings.midiIn)
                hitPeak = std::pow (10.0, (60.0 * (double) lastNoteVelocity - 60.0) / 20.0);
            else if (multiband)
                hitPeak = std::max ({ hitPeak, std::abs (detectorIn[0]), std::abs (detectorIn[1]) });
            else
                hitPeak = std::max ({ hitPeak, std::abs (filtered[0][0]), std::abs (filtered[0][1]) });

            if (now + 1 >= hitDue)
            {
                const auto hitDb = peakDb (hitPeak);

                if (! hitSeen)
                {
                    hitTypicalDb = hitDb;
                    hitSeen = true;
                }

                hitMultiplier = std::clamp (std::exp2 (settings.hitDecay * (hitDb - hitTypicalDb) / hitDbPerDoubling), hitMultiplierMin, hitMultiplierMax);
                hitTypicalDb += (hitDb - hitTypicalDb) * hitTypicalStep;
                hitPending = false;
            }
        }

        if (velocityPending)
        {
            velocityPeak = std::max ({ velocityPeak, std::abs (filtered[velocityBand][0]), std::abs (filtered[velocityBand][1]) });

            if (now + 1 >= velocityDue)
            {
                const auto onTime = std::max (velocityHeard, now + 1);
                schedule (onTime, true, velocityFor (peakDb (velocityPeak)));
                lastOnTime = onTime;
                velocityPending = false;
                noteSounding = true;
            }
        }

        for (int ch = 0; ch < 2; ++ch)
        {
            audioRing[ch][(size_t) writeAt] = (float) in[ch];
            filteredRing[ch][(size_t) writeAt] = (float) heardDetector[ch];
        }

        openRing[(size_t) writeAt] = (float) openAmount;

        // The audio from the lookahead ago, with the gain from Pre-open after it.
        const auto audioAt = (int) ((now - delay) & ringMask);
        const auto gainAt = (int) ((now - (activeLookahead ? std::max (0, delay - preOpenSamples) : 0)) & ringMask);

        const auto wetGain = wet.next();
        const auto dryGain = dry.next();
        const auto noiseGain = noise.next();
        const auto outputGain = output.next();
        const auto bypassAmount = bypass.next();
        const auto fade = switchGain.next();

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto delayed = (double) audioRing[ch][(size_t) audioAt];
            double processed, gain;

            if (! multiband)
            {
                gain = (double) gainRing[0][ch][(size_t) gainAt];

                if (settings.preview)
                {
                    processed = (double) filteredRing[ch][(size_t) audioAt] * outputGain;
                }
                else
                {
                    const auto noiseSample = noiseGain > 0.0 ? (double) whiteNoise (noiseState[ch]) * (double) openRing[(size_t) gainAt] * noiseGain : 0.0;
                    processed = (delayed * gain * wetGain + delayed * dryGain + noiseSample) * outputGain;
                }

                noteGain (gain, bandSmallestGain[0], bandShutSeen[0]);
            }
            else
            {
                // Each band gated and summed; Dry is the bands summed ungated, the crossover's
                // all-pass, so Wet and Dry stay in phase.
                auto wetSum = 0.0, drySum = 0.0;
                gain = 0.0;

                for (int band = 0; band < numBands; ++band)
                {
                    const auto bandSample = (double) bandRing[band][ch][(size_t) audioAt];
                    const auto bandGain = (double) gainRing[band][ch][(size_t) gainAt];

                    wetSum += bandSample * bandGain;
                    drySum += bandSample;
                    gain = std::max (gain, bandGain);
                    noteGain (bandGain, bandSmallestGain[band], bandShutSeen[band]);
                }

                if (settings.preview)
                {
                    processed = (double) filteredRing[ch][(size_t) audioAt] * outputGain;
                }
                else
                {
                    const auto noiseSample = noiseGain > 0.0 ? (double) whiteNoise (noiseState[ch]) * (double) openRing[(size_t) gainAt] * noiseGain : 0.0;
                    processed = (wetSum * wetGain + drySum * dryGain + noiseSample) * outputGain;
                }
            }

            const auto mixed = bypassAmount >= 1.0 ? delayed : processed + (delayed - processed) * bypassAmount;
            main[ch][i] = (float) (mixed * fade);

            noteGain (gain, smallestGain, shutSeen);
        }

        // History, at the base rate: the column's loudest level and its most closed gain.
        columnMeanSquare = std::max (columnMeanSquare, historyMeanSquare);

        if (historyGain > 0.0)
            columnSmallestGain = std::min (columnSmallestGain, historyGain);
        else
            columnShut = true;

        if (++columnFill >= columnSamples)
            pushHistory();

        if (holdOffSamples > 0)
            --holdOffSamples;

        ++now;
    }

    // MIDI off: let the sounding note go.
    if (! settings.midi && (noteSounding || velocityPending))
    {
        schedule (std::max (now - 1, lastOnTime + 1), false, 0);
        noteSounding = false;
        velocityPending = false;
    }

    flushEvents (midi, blockStart, numSamples);

    // P6-GATE-1: the most attenuation, from the smallest gain: a gain of 0 is 120 dB, and the
    // value never goes over 120, as before.
    const auto reductionOf = [] (double smallest, bool shut)
    {
        auto peak = shut ? 120.0 : 0.0;

        if (smallest < std::numeric_limits<double>::infinity())
            peak = std::max (peak, -20.0 * std::log10 (smallest));

        return (float) std::min (peak, 120.0);
    };

    // Lights and meters: open while any band is opening or open, else hold while any band holds.
    auto shownLight = (int) lightClosed;

    for (int band = 0; band < numBands; ++band)
    {
        const auto state = machines[band][0].state;

        if (state == Machine::opening || state == Machine::open)
            shownLight = lightOpen;
        else if (state == Machine::hold && shownLight == lightClosed)
            shownLight = lightHold;

        bandOpen[(size_t) band].store (state != Machine::closed, std::memory_order_relaxed);

        auto storedBand = bandReductions[(size_t) band].load (std::memory_order_relaxed);
        const auto newBandPeak = reductionOf (bandSmallestGain[band], bandShutSeen[band]);

        while (newBandPeak > storedBand && ! bandReductions[(size_t) band].compare_exchange_weak (storedBand, newBandPeak, std::memory_order_relaxed))
        {
        }
    }

    light.store (shownLight, std::memory_order_relaxed);

    auto stored = reduction.load (std::memory_order_relaxed);
    const auto newPeak = reductionOf (smallestGain, shutSeen);

    while (newPeak > stored && ! reduction.compare_exchange_weak (stored, newPeak, std::memory_order_relaxed))
    {
    }

    // A sidechain source with nothing on it, while the main input plays.
    const auto blockSeconds = (double) numSamples / rate;

    if (usesSidechain && peakDb (sidechainPeak) < sidechainSilentDb && peakDb (mainPeak) > mainActiveDb)
        silentSidechainSeconds += blockSeconds;
    else if (! usesSidechain || peakDb (sidechainPeak) >= sidechainSilentDb)
        silentSidechainSeconds = 0.0;

    sidechainMissing.store (silentSidechainSeconds >= sidechainWarningSeconds, std::memory_order_relaxed);
}
