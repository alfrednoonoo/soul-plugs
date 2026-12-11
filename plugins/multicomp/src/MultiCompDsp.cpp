#include "MultiCompDsp.h"

#include <fancy/dsp/Upward.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

using multicomp::CrossoverType;
using multicomp::maxBands;

namespace
{
constexpr double switchFadeMs = 2.0;
constexpr double switchSettleSeconds = 0.003;
constexpr double configDebounceSeconds = 0.05;
constexpr double parameterMs = 20.0;
constexpr double silenceFloor = 1.0e-30;
constexpr double maxAutoMakeupDb = 24.0;

double sanitise (float sample) noexcept
{
    return std::isfinite (sample) ? (double) sample : 0.0;
}

double levelDbOf (double meanSquare) noexcept
{
    return 10.0 * std::log10 (meanSquare);
}

double gainOf (double db) noexcept
{
    return std::pow (10.0, db / 20.0);
}

// S1's hold restarts on peaks within this of the envelope (Compression.h, setHoldTolerance): the
// model gives -114 to -126 dB THD at 40-55 Hz, 44.1 and 48 kHz, Attack 0; 0.01 dB lets ripple back.
constexpr double holdToleranceDb = 0.001;

// P6-MULTICOMP-1: the smallest mean square, from silenceFloor up, whose level the static curve
// compresses (a reduction above 0), found by bisection over the doubles themselves (positive
// doubles sort as their bit patterns do). The curve never falls as the level rises, so below it
// the reduction is exactly 0 and a mean-square compare stands in for the log10, to the bit.
// Infinity when no level is compressed (a 1:1 ratio). Up to 64 log10 calls: only when the
// settled threshold, ratio or knee change.
double quietBelowFor (double thresholdDb, double absSlope, double kneeDb) noexcept
{
    const auto compressed = [=] (double meanSquare)
    { return fancy::dsp::computeReduction (levelDbOf (meanSquare), thresholdDb, absSlope, kneeDb, false) > 0.0; };

    if (compressed (silenceFloor))
        return silenceFloor;

    const auto largest = std::numeric_limits<double>::max();

    if (! compressed (largest))
        return std::numeric_limits<double>::infinity();

    auto under = std::bit_cast<std::uint64_t> (silenceFloor);
    auto above = std::bit_cast<std::uint64_t> (largest);

    while (above - under > 1)
    {
        const auto middle = under + (above - under) / 2;

        if (compressed (std::bit_cast<double> (middle)))
            above = middle;
        else
            under = middle;
    }

    return std::bit_cast<double> (above);
}

// Phase 4 Wave 2 (item 24): the detector EQ's two Butterworth sections make 24 dB/oct.
constexpr double butterworth4a = 1.3065629648763766, butterworth4b = 0.54119610014619698;
constexpr double pi = 3.141592653589793;
} // namespace

double MultiCompDsp::slopeFor (double ratio) noexcept
{
    return ratio >= infiniteRatio ? 1.0 : 1.0 - 1.0 / ratio;
}

double MultiCompDsp::autoMakeupDb (const BandSpec& band) noexcept
{
    if (band.ratio <= 1.0)
        return 0.0;

    return std::min (maxAutoMakeupDb, 0.5 * fancy::dsp::computeReduction (0.0, band.thresholdDb, slopeFor (band.ratio), band.kneeDb, false));
}

void MultiCompDsp::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;

    mainCrossover.prepare (sampleRate, true);
    keyCrossover.prepare (sampleRate, false);
    linearCrossover.prepare (sampleRate);
    linearCrossover2.prepare (sampleRate);
    limiter.prepare (sampleRate);

    bands.assign ((size_t) (maxBands * 2 * maxChunk), 0.0);
    overshoots.assign ((size_t) (maxBands * maxChunk), 0.0);   // Phase 6 round 2 (S7)
    crestRelease = fancy::dsp::timeCoefficient (crestReleaseMs, sampleRate);
    keyBands.assign ((size_t) (maxBands * 2 * maxChunk), 0.0);

    for (auto& buffer : inputs)
        buffer.assign ((size_t) maxChunk, 0.0f);

    // Phase 3 Q2.6: room for the lookahead too.
    lookaheadLength = (int) std::ceil (maxLookaheadMs * 0.001 * sampleRate) + 1;

    for (auto& rings : lookaheadRings)
        for (auto& ring : rings)
            ring.assign ((size_t) lookaheadLength, 0.0);

    // Phase 4 Wave 2: each band's detector waits the difference to the largest lookahead.
    for (auto& state : bandStates)
    {
        for (auto& ring : state.detectorRing)
            ring.assign ((size_t) lookaheadLength, 0.0);

        for (auto* smoother : { &state.logHp, &state.logLp, &state.tilt })
            smoother->setTime (parameterMs, sampleRate);

        state.logHp.snapTo (std::log (detectorOffHpHz));
        state.logLp.snapTo (std::log (detectorOffLpHz));
        state.tilt.snapTo (0.0);
    }

    bypassLength = linearCrossover.getLatencySamples() + lookaheadLength + maxChunk + 1;

    for (int ch = 0; ch < 2; ++ch)
    {
        bypassDelay[ch].assign ((size_t) bypassLength, 0.0f);
        wetMix[ch].assign ((size_t) maxChunk, 0.0);
        dryMix[ch].assign ((size_t) maxChunk, 0.0);
        dynamicOut[ch].assign ((size_t) maxChunk, 0.0); // Phase 4 Wave 2
    }

    // Phase 4 Wave 2 (item 26).
    historyReduction.assign ((size_t) (maxBands * maxChunk), 0.0);
    historyFifo.assign ((size_t) historyCapacity, HistoryColumn {});
    samplesPerHistoryColumn = sampleRate * historySeconds / (double) historyColumns;
    historyCurrent = {};
    historyPosition = 0.0;

    gainsLR.assign ((size_t) (maxBands * 2 * maxChunk), 1.0);
    gainsMS.assign ((size_t) (maxBands * 2 * maxChunk), 1.0);
    bandPath.setTime (20.0, sampleRate);

    for (auto& state : bandStates)
        for (auto* smoother : { &state.threshold, &state.slope, &state.knee, &state.gainDb, &state.rms, &state.activeMix, &state.soloGain,
                                &state.upThreshold, &state.upSlope, &state.maxLift, &state.floor, &state.depth })
            smoother->setTime (parameterMs, sampleRate);

    for (auto* smoother : { &wet, &dry, &output })
        smoother->setTime (parameterMs, sampleRate);

    bypass.setTime (10.0, sampleRate);
    limiterAmount.setTime (10.0, sampleRate);
    switchGain.setTime (switchFadeMs, sampleRate);

    designNeeded.store (true);

    resetCore();
    rightInSync = true; // P6-MULTICOMP-5: the linear crossover was cleared too
}

void MultiCompDsp::resetCore() noexcept
{
    mainCrossover.reset();
    keyCrossover.reset();
    limiter.reset();

    for (auto& state : bandStates)
    {
        state.follower.reset();
        state.upFollower.reset();
        state.meanSquare[0] = state.meanSquare[1] = 0.0;
        state.previousOutput[0] = state.previousOutput[1] = 0.0;

        // Phase 4 Wave 2.
        for (auto& ring : state.detectorRing)
            std::fill (ring.begin(), ring.end(), 0.0);

        for (auto* filters : { &state.hpFilters, &state.lpFilters })
            for (auto& channel : *filters)
                for (auto& section : channel)
                    section.reset();

        state.tiltX = {};
        state.tiltY = {};

        // Phase 6 round 2.
        for (auto* filters : { &state.inputHp, &state.inputLp })
            for (auto& channel : *filters)
                for (auto& section : channel)
                    section.reset();

        state.inputTiltX = {};
        state.inputTiltY = {};
        state.inputMeanSquare[0] = state.inputMeanSquare[1] = 0.0;
        state.peak = 0.0;
        state.optical.reset();
    }

    std::fill (overshoots.begin(), overshoots.end(), 0.0);

    for (auto& line : bypassDelay)
        std::fill (line.begin(), line.end(), 0.0f);

    for (auto& rings : lookaheadRings)
        for (auto& ring : rings)
            std::fill (ring.begin(), ring.end(), 0.0);

    bypassPosition = 0;
    lookaheadPosition = 0;

    // Phase 4 Wave 2.
    for (auto* cascades : { &cascadeLR, &cascadeMS })
        for (auto& cascade : *cascades)
            cascade.reset();

    shelfCount = -1;

    // P6-MULTICOMP-5: every per-channel state is now zero in both channels, apart from the linear
    // crossover's, which only prepare and applyConfig clear.
    rightInSync = rightInSync || activeConfig.crossover != CrossoverType::linear;
}

void MultiCompDsp::reset()
{
    resetCore();
}

MultiCompDsp::Config MultiCompDsp::configFor (const Targets& targets) const noexcept
{
    Config config;
    config.bands = std::clamp (targets.numBands, 1, maxBands);
    config.crossover = targets.crossover;
    config.limiter = targets.limitOutput;

    // Phase 6 step 4: revision 2's Linear phase is LinearCrossover2. A change goes through the
    // same fade and swap as any other crossover change.
    config.newLinear = targets.crossover == CrossoverType::linear && targets.dspRevision >= 2;

    // Phase 4 Wave 2 (item 23): the audio waits for the band that looks furthest ahead.
    config.lookahead = 0;

    for (int b = 0; b < config.bands; ++b)
    {
        const auto& band = targets.bands[(size_t) b];
        const auto ms = band.lookaheadMs >= 0.0 ? band.lookaheadMs : targets.lookaheadMs;
        config.lookahead = std::max (config.lookahead, std::clamp ((int) std::lround (ms * 0.001 * sampleRate), 0, lookaheadLength - 1));
    }

    // Phase 4 Wave 2 (item 25): the LR types' slopes, per crossover in use. Linear and Dynamic
    // phase keep their own shapes (Dynamic's detectors use LR 24).
    config.steepMask = 0;

    if (targets.crossover == CrossoverType::lr24 || targets.crossover == CrossoverType::lr48)
        for (int i = 0; i < config.bands - 1; ++i)
            if (targets.perCrossoverSlopes ? targets.steepSlopes[(size_t) i] : targets.crossover == CrossoverType::lr48)
                config.steepMask |= 1u << i;

    return config;
}

int MultiCompDsp::latencyOf (const Config& config) const noexcept
{
    return (config.crossover == CrossoverType::linear ? linearCrossover.getLatencySamples() : 0)
         + config.lookahead
         + (config.limiter ? limiter.getLatencySamples() : 0);
}

void MultiCompDsp::pushCrossovers() noexcept
{
    const auto count = activeConfig.bands - 1;

    for (int i = 0; i < count; ++i)
        crossoverHz[(size_t) i] = current.bands[(size_t) i].topHz;

    multicomp::sanitiseCrossovers (crossoverHz.data(), count);

    mainCrossover.setFrequencies (crossoverHz.data(), count);
    keyCrossover.setFrequencies (crossoverHz.data(), count);
}

void MultiCompDsp::setTargets (const Targets& targets) noexcept
{
    current = targets;

    pushCrossovers();

    const auto anySolo = std::any_of (targets.bands.begin(), targets.bands.begin() + activeConfig.bands,
                                      [] (const BandSpec& band) { return band.solo; });

    for (int b = 0; b < maxBands; ++b)
    {
        const auto& band = targets.bands[(size_t) b];
        auto& state = bandStates[(size_t) b];

        state.threshold.setTarget (band.thresholdDb);
        state.slope.setTarget (slopeFor (band.ratio));
        state.knee.setTarget (band.kneeDb);
        // Depth scales Auto make-up with the gain change it makes up for (Phase 2.1 U).
        state.gainDb.setTarget (band.gainDb + (band.autoMakeup ? autoMakeupDb (band) * targets.depth : 0.0));

        state.upThreshold.setTarget (band.upThresholdDb);
        state.upSlope.setTarget (1.0 - 1.0 / std::max (1.0, band.upRatio));
        state.maxLift.setTarget (band.maxLiftDb);
        state.floor.setTarget (band.floorDb);
        state.depth.setTarget (targets.depth);
        state.rms.setTarget (band.rmsMs);
        state.activeMix.setTarget (band.active ? 1.0 : 0.0);
        state.soloGain.setTarget ((! anySolo || band.solo) && ! band.mute ? 1.0 : 0.0);

        // Phase 4 Wave 2 (item 24).
        state.logHp.setTarget (std::log (std::clamp (band.detectorHpHz, detectorOffHpHz, detectorOffLpHz)));
        state.logLp.setTarget (std::log (std::clamp (band.detectorLpHz, detectorOffHpHz, detectorOffLpHz)));
        state.tilt.setTarget (std::clamp (band.detectorTilt, -maxTilt, maxTilt));

        if (band.attackMs != state.lastAttack || band.releaseMs != state.lastRelease
            || band.autoRelease != state.lastAuto || targets.attack90 != state.lastAttack90 || targets.time != state.lastTime)
        {
            // Time multiplies every attack and release (Phase 2.1 U). At 100 % it's exactly 1.
            state.ballistics.set (band.attackMs * targets.time, band.releaseMs * targets.time, targets.attack90, band.autoRelease, false, sampleRate);

            state.lastTime = targets.time;
            state.lastAttack = band.attackMs;
            state.lastRelease = band.releaseMs;
            state.lastAuto = band.autoRelease;
            state.lastAttack90 = targets.attack90;
            state.holdMs = -1.0;   // so the Optical follower's times are set again below
        }

        // Phase 6 round 2 (S1, revision 3): the release waits half the period of the band's lower
        // crossover, worked out again only when it moves. Before revision 3, no hold.
        const auto holdMs = targets.dspRevision >= 3 && b < activeConfig.bands ? holdMsFor (b, crossoverHz.data()) : 0.0;

        if (holdMs != state.holdMs)
        {
            state.ballistics.setHold (holdMs, sampleRate);
            state.ballistics.setHoldTolerance (holdMs > 0.0 ? holdToleranceDb : 0.0);
            state.optical.set (band.attackMs * targets.time, band.releaseMs * targets.time, targets.attack90, holdMs, sampleRate);
            state.holdMs = holdMs;
        }
    }

    // Phase 4 Wave 2, Decision 2 A: a shelf can't silence a band, so Solo and Mute use the LR 24
    // bands while they're in use.
    const auto anyMute = std::any_of (targets.bands.begin(), targets.bands.begin() + activeConfig.bands,
                                      [] (const BandSpec& band) { return band.mute; });
    bandPath.setTarget (anySolo || anyMute ? 1.0 : 0.0);

    wet.setTarget (targets.wetGain);
    dry.setTarget (targets.dryGain);
    output.setTarget (targets.outputGain);
    bypass.setTarget (targets.bypass ? 1.0 : 0.0);
    limiterAmount.setTarget (targets.limitOutput && ! targets.bypass ? 1.0 : 0.0);
}

void MultiCompDsp::applyConfig (const Config& config) noexcept
{
    activeConfig = config;
    activeLatency = latencyOf (config);

    mainCrossover.setType (config.crossover);
    keyCrossover.setType (config.crossover);
    mainCrossover.setBandCount (config.bands);
    keyCrossover.setBandCount (config.bands);

    // Phase 4 Wave 2 (item 25). Without per-crossover slopes the mask is what setType set.
    mainCrossover.setSlopes (config.steepMask);
    keyCrossover.setSlopes (config.steepMask);

    resetCore();

    pushCrossovers();
    mainCrossover.snap();
    keyCrossover.snap();

    if (config.crossover == CrossoverType::linear)
    {
        if (config.newLinear)
            linearCrossover2.setBandCount (config.bands);
        else
            linearCrossover.setBandCount (config.bands);

        designNeeded.store (true);
    }

    // P6-MULTICOMP-5: resetCore cleared the rest, and setBandCount the linear crossover in use.
    rightInSync = true;
}

void MultiCompDsp::snapToTargets (const Targets& targets) noexcept
{
    current = targets;

    wantedConfig = configFor (targets);
    wantedStableSamples = 0;
    holdSamples = 0;

    applyConfig (wantedConfig);
    setTargets (targets);

    if (wantedConfig.crossover == CrossoverType::linear)
        updateLinearDesign (targets);

    for (auto& state : bandStates)
    {
        for (auto* smoother : { &state.threshold, &state.slope, &state.knee, &state.gainDb, &state.rms, &state.activeMix, &state.soloGain,
                                &state.upThreshold, &state.upSlope, &state.maxLift, &state.floor, &state.depth,
                                &state.logHp, &state.logLp, &state.tilt })
            smoother->snapToTarget();

        state.rmsCoefficient = fancy::dsp::timeCoefficient (state.rms.getCurrent(), sampleRate);
    }

    for (int b = 0; b < maxBands; ++b)
        updateDetectorEq (b, true);

    for (auto* smoother : { &wet, &dry, &output, &bypass, &limiterAmount, &bandPath })
        smoother->snapToTarget();

    switchGain.snapTo (1.0);
}

bool MultiCompDsp::isDesignPending (const Targets& targets) const noexcept
{
    if (targets.crossover != CrossoverType::linear)
        return false;

    const auto count = std::clamp (targets.numBands, 1, maxBands);

    std::array<double, multicomp::maxCrossovers> hz {};

    for (int i = 0; i < count - 1; ++i)
        hz[(size_t) i] = targets.bands[(size_t) i].topHz;

    multicomp::sanitiseCrossovers (hz.data(), count - 1);

    return designNeeded.load (std::memory_order_acquire) || count != designedBands || hz != designedHz;
}

void MultiCompDsp::updateLinearDesign (const Targets& targets) noexcept
{
    if (targets.crossover != CrossoverType::linear)
        return;

    const auto count = std::clamp (targets.numBands, 1, maxBands);

    std::array<double, multicomp::maxCrossovers> hz {};

    for (int i = 0; i < count - 1; ++i)
        hz[(size_t) i] = targets.bands[(size_t) i].topHz;

    multicomp::sanitiseCrossovers (hz.data(), count - 1);

    const auto forced = designNeeded.exchange (false, std::memory_order_acq_rel);

    if (! forced && count == designedBands && hz == designedHz)
        return;

    // The crossover the wanted settings select; a change of revision forces a new design.
    if (targets.dspRevision >= 2)
        linearCrossover2.design (hz.data(), count);
    else
        linearCrossover.design (hz.data(), count);

    designedBands = count;
    designedHz = hz;
}

void MultiCompDsp::updateConfig (int numSamples) noexcept
{
    const auto wanted = configFor (current);

    if (wanted == wantedConfig)
    {
        wantedStableSamples += numSamples;
    }
    else
    {
        wantedConfig = wanted;
        wantedStableSamples = 0;
    }

    if (wantedConfig == activeConfig)
    {
        // A linear crossover has no output until its first filter arrives.
        const auto ready = activeConfig.crossover != CrossoverType::linear
                        || (activeConfig.newLinear ? linearCrossover2.hasFilter() : linearCrossover.hasFilter());

        if (! ready)
            return;

        if (holdSamples > 0)
            holdSamples -= numSamples;
        else
            switchGain.setTarget (1.0);

        return;
    }

    if (wantedStableSamples < (int) (configDebounceSeconds * sampleRate))
        return;

    switchGain.setTarget (0.0);

    if (switchGain.isSettled())
    {
        applyConfig (wantedConfig);

        // Stay silent until the empty delays have refilled and the filters have settled.
        holdSamples = activeLatency + juce::roundToInt (switchSettleSeconds * sampleRate);
    }
}

bool MultiCompDsp::needsKey() const noexcept
{
    if (current.detector >= sideLR)
        return true;

    return std::any_of (current.bands.begin(), current.bands.begin() + activeConfig.bands,
                        [] (const BandSpec& band) { return band.sidechain; });
}

double MultiCompDsp::liftFor (double levelDb, double thresholdDb, const BandSpec& band) noexcept
{
    return fancy::dsp::upward::liftFor (levelDb, thresholdDb, { band.upThresholdDb, band.upRatio, band.maxLiftDb, band.floorDb });
}

double MultiCompDsp::staticChangeDb (double levelDb, const BandSpec& band, double depth) noexcept
{
    const auto slope = slopeFor (band.ratio);
    auto reduction = fancy::dsp::computeReduction (levelDb, band.thresholdDb, std::abs (slope), band.kneeDb, false);

    if (slope < 0.0)
        reduction = -std::min (reduction, maxExpansionDb);

    const auto lift = band.upward ? liftFor (levelDb, band.thresholdDb, band) : 0.0;
    return depth * (lift - reduction);
}

double MultiCompDsp::holdMsFor (int band, const double* crossovers) noexcept
{
    return 500.0 / (band == 0 ? lowestHoldHz : std::max (lowestHoldHz, crossovers[band - 1]));
}

int MultiCompDsp::bandLookahead (int b) const noexcept
{
    const auto& band = current.bands[(size_t) b];
    const auto ms = band.lookaheadMs >= 0.0 ? band.lookaheadMs : current.lookaheadMs;
    return std::clamp ((int) std::lround (ms * 0.001 * sampleRate), 0, lookaheadLength - 1);
}

// Phase 4 Wave 2 (item 24): a first-order tilt, 0 dB at the band's centre fc, whose slope there
// is the tilt in dB/oct. A zero and a pole a factor R apart around fc give a slope at fc of
// 6.02 (R - 1) / (R + 1) dB/oct, so R = (6.02 + |tilt|) / (6.02 - |tilt|). Bilinear, warped at fc.
void MultiCompDsp::designTilt (BandState& state, double tilt, double bottomHz, double topHz) noexcept
{
    state.tiltDesigned = tilt;
    state.tiltBottomHz = bottomHz;
    state.tiltTopHz = topHz;

    constexpr double octaveDb = 6.020599913279624;
    const auto size = std::min (std::abs (tilt), maxTilt);
    const auto root = std::sqrt ((octaveDb + size) / (octaveDb - size));

    const auto fc = std::min (std::sqrt (bottomHz * topHz), 0.45 * sampleRate);
    const auto wc = 2.0 * pi * fc;
    const auto k = wc / std::tan (pi * fc / sampleRate);

    // Tilting up, the zero sits below fc and the pole above; tilting down, the other way round.
    const auto zero = tilt >= 0.0 ? wc / root : wc * root;
    const auto pole = tilt >= 0.0 ? wc * root : wc / root;
    const auto level = tilt >= 0.0 ? root : 1.0 / root; // 0 dB at fc

    state.tiltB0 = level * (k + zero) / (k + pole);
    state.tiltB1 = level * (zero - k) / (k + pole);
    state.tiltA1 = (pole - k) / (k + pole);
}

void MultiCompDsp::updateDetectorEq (int b, bool force) noexcept
{
    auto& state = bandStates[(size_t) b];

    const auto hpHz = std::exp (state.logHp.getCurrent());
    const auto lpHz = std::exp (state.logLp.getCurrent());

    const auto hpOn = hpHz > detectorOffHpHz * 1.0001;
    const auto lpOn = lpHz < detectorOffLpHz * 0.9999;

    if (hpOn)
    {
        const auto hz = std::min (hpHz, 0.45 * sampleRate);
        state.hpSections[0].set (hz, butterworth4a, sampleRate);
        state.hpSections[1].set (hz, butterworth4b, sampleRate);
    }
    else if (state.hpOn || force)
    {
        for (auto& channel : state.hpFilters)
            for (auto& section : channel)
                section.reset();

        for (auto& channel : state.inputHp)   // Phase 6 round 2 (S4)
            for (auto& section : channel)
                section.reset();
    }

    if (lpOn)
    {
        const auto hz = std::min (lpHz, 0.45 * sampleRate);
        state.lpSections[0].set (hz, butterworth4a, sampleRate);
        state.lpSections[1].set (hz, butterworth4b, sampleRate);
    }
    else if (state.lpOn || force)
    {
        for (auto& channel : state.lpFilters)
            for (auto& section : channel)
                section.reset();

        for (auto& channel : state.inputLp)   // Phase 6 round 2 (S4)
            for (auto& section : channel)
                section.reset();
    }

    state.hpOn = hpOn;
    state.lpOn = lpOn;

    // The tilt pivots on the band's centre, so it follows the crossovers too.
    const auto count = activeConfig.bands;
    const auto bottomHz = b == 0 ? multicomp::lowestHz : crossoverHz[(size_t) b - 1];
    const auto topHz = b >= count - 1 ? multicomp::highestHz : crossoverHz[(size_t) b];
    const auto tilt = state.tilt.getCurrent();
    const auto tiltOn = std::abs (tilt) > 1.0e-4;

    if (tiltOn)
    {
        if (force || ! state.tiltOn || tilt != state.tiltDesigned || bottomHz != state.tiltBottomHz || topHz != state.tiltTopHz)
            designTilt (state, tilt, std::max (bottomHz, multicomp::lowestHz), std::max (topHz, multicomp::lowestHz));
    }
    else if (state.tiltOn || force)
    {
        state.tiltX = {};
        state.tiltY = {};
        state.inputTiltX = {};   // Phase 6 round 2 (S4)
        state.inputTiltY = {};
    }

    state.tiltOn = tiltOn;
}

// P6-MULTICOMP-5: a mono bus is copied to both channels, and only the left is written back. With
// every band Stereo or Mid, and the right's state equal to the left's (rightInSync), the right
// then holds the left's numbers throughout (a Mid band's side is 0.5 (x - x) = 0), so its costly
// work can be skipped and the left's output is unchanged to the bit. A Left, Right or Side band
// makes the channels differ (and the linked limiter hears both).
bool MultiCompDsp::monoSafe (int numMain) const noexcept
{
    if (numMain != 1)
        return false;

    return std::all_of (current.bands.begin(), current.bands.begin() + activeConfig.bands,
                        [] (const BandSpec& band) { return band.channel == stereo || band.channel == mid; });
}

void MultiCompDsp::compressBand (int b, int numSamples, bool keyAvailable, bool mono) noexcept
{
    const auto& spec = current.bands[(size_t) b];
    auto& state = bandStates[(size_t) b];

    auto* left = bandBuffer (bands, b, 0);
    auto* right = bandBuffer (bands, b, 1);

    const auto* keyLeft = bandBuffer (keyBands, b, 0);
    const auto* keyRight = bandBuffer (keyBands, b, 1);

    const auto listensToKey = current.detector >= sideLR || spec.sidechain;
    const auto channelMode = current.detector % 3; // both, left or right
    const auto lookahead = activeConfig.lookahead;
    const auto channel = spec.channel;
    auto& ringLeft = lookaheadRings[(size_t) b][0];
    auto& ringRight = lookaheadRings[(size_t) b][1];

    // Phase 4 Wave 2 (item 23): the audio waits the largest lookahead and this band's detector
    // waits the difference, so it reads its own amount ahead. Equal lookaheads leave it undelayed.
    // A Feedback detector reads the band's output, which is already where the audio is.
    const auto delaysDetector = listensToKey || ! spec.feedback;
    const auto detectorDelay = std::clamp (lookahead - bandLookahead (b), 0, lookahead);
    auto& detectorRingLeft = state.detectorRing[0];
    auto& detectorRingRight = state.detectorRing[1];

    // Phase 4 Wave 2 (item 24): off and settled, the detector EQ isn't run.
    updateDetectorEq (b, false);

    // P6-MULTICOMP-5: on a mono bus, unless the detector hears the (stereo) sidechain, the right
    // detector EQ would only repeat the left's. When it runs again it starts from the left's state,
    // which is the state it would have had.
    const auto rightEqSkipped = mono && ! listensToKey;

    if (! rightEqSkipped && state.rightEqBehind)
    {
        state.hpFilters[1] = state.hpFilters[0];
        state.lpFilters[1] = state.lpFilters[0];
        state.tiltX[1] = state.tiltX[0];
        state.tiltY[1] = state.tiltY[0];

        // Phase 6 round 2 (S4): the input path's copy likewise.
        state.inputHp[1] = state.inputHp[0];
        state.inputLp[1] = state.inputLp[0];
        state.inputTiltX[1] = state.inputTiltX[0];
        state.inputTiltY[1] = state.inputTiltY[0];
    }

    state.rightEqBehind = rightEqSkipped;
    const auto eqMoving = ! state.logHp.isSettled() || ! state.logLp.isSettled() || ! state.tilt.isSettled();

    auto inputPeak = 0.0;
    auto peakReduction = 0.0;

    auto* wetLeft = wetMix[0].data();
    auto* wetRight = wetMix[1].data();
    auto* dryLeft = dryMix[0].data();
    auto* dryRight = dryMix[1].data();

    // Phase 4 Wave 2.
    const auto dynamic = isDynamic();
    double* dynamicLR[2] { bandBuffer (gainsLR, b, 0), bandBuffer (gainsLR, b, 1) };
    double* dynamicMS[2] { bandBuffer (gainsMS, b, 0), bandBuffer (gainsMS, b, 1) };

    // Phase 6 (P6-CORE-1): revision 1's change, P6-MULTICOMP-9.
    const auto revised = current.dspRevision >= 1;

    // Phase 6 round 2 (docs/phase6-design/multicomp.md). S4 (revision 3): Feedback detect also
    // hears the band's own input, at the slope squared, so it settles at the ratio shown. S6:
    // Crest; S7: Adaptive, reading the band below's overshoot; S8: Optical.
    const auto feedForward = current.dspRevision >= 3 && spec.feedback && ! listensToKey;
    const auto crestOn = spec.crestDb < crestOffDb;
    const auto crestFactor = crestOn ? std::pow (10.0, -spec.crestDb / 10.0) : 0.0;   // on the mean square
    const auto adaptiveOn = b > 0 && spec.adaptive > 0.0;
    const auto* below = adaptiveOn ? overshoots.data() + (size_t) ((b - 1) * maxChunk) : nullptr;
    auto* overshootOut = overshoots.data() + (size_t) (b * maxChunk);

    if (! crestOn)
        state.peak = 0.0;

    // P6-MULTICOMP-11: targets change only between chunks, so smoothers settled now stay so for
    // the whole chunk, and their values are read once. A settled next() returns the same value.
    fancy::dsp::Smoother* const smoothers[] { &state.threshold, &state.slope, &state.knee, &state.gainDb, &state.activeMix, &state.soloGain,
                                              &state.depth, &state.upThreshold, &state.upSlope, &state.maxLift, &state.floor };
    const auto settled = std::none_of (std::begin (smoothers), std::end (smoothers), [] (const auto* s) { return s->isSmoothing(); });

    auto thresholdDb = state.threshold.getCurrent();
    auto slope = state.slope.getCurrent();
    auto kneeDb = state.knee.getCurrent();
    auto gainDb = state.gainDb.getCurrent();
    auto activeMix = state.activeMix.getCurrent();
    auto soloGain = state.soloGain.getCurrent();
    auto depth = state.depth.getCurrent();
    auto upThresholdDb = state.upThreshold.getCurrent();
    auto upSlope = state.upSlope.getCurrent();
    auto maxLiftDb = state.maxLift.getCurrent();
    auto floorDb = state.floor.getCurrent();

    // P6-MULTICOMP-1: with the curve's settings settled and Upward off (the lift reads the level),
    // a mean square below quietBelow means a target of exactly 0, without the log10.
    const auto quietTest = ! spec.upward && state.threshold.isSettled() && state.slope.isSettled() && state.knee.isSettled();

    if (quietTest && (thresholdDb != state.quietThresholdDb || std::abs (slope) != state.quietSlope || kneeDb != state.quietKneeDb))
    {
        state.quietThresholdDb = thresholdDb;
        state.quietSlope = std::abs (slope);
        state.quietKneeDb = kneeDb;
        state.quietBelow = quietBelowFor (thresholdDb, std::abs (slope), kneeDb);
    }

    // P6-COMP-2 (MultiComp's share): the rings' positions advance and wrap by comparison, not %.
    // Both delays are under the ring's length, so the reads are the old % to the integer.
    auto ringWrite = lookaheadPosition;

    for (int i = 0; i < numSamples; ++i, ringWrite = ringWrite + 1 == lookaheadLength ? 0 : ringWrite + 1)
    {
        if (! settled)
        {
            thresholdDb = state.threshold.next();
            slope = state.slope.next();
            kneeDb = state.knee.next();
            gainDb = state.gainDb.next();
            activeMix = state.activeMix.next();
            soloGain = state.soloGain.next();
            depth = state.depth.next();
            upThresholdDb = state.upThreshold.next();
            upSlope = state.upSlope.next();
            maxLiftDb = state.maxLift.next();
            floorDb = state.floor.next();
        }

        if (! state.rms.isSettled())
            state.rmsCoefficient = fancy::dsp::timeCoefficient (state.rms.next(), sampleRate);

        // P6-MULTICOMP-5: on a mono bus the crossover didn't run the right channel.
        const auto inLeft = left[i], inRight = mono ? left[i] : right[i];

        inputPeak = std::max ({ inputPeak, std::abs (inLeft), std::abs (inRight) });

        // Phase 3 Q2.6: the detectors read the band now; its audio comes Lookahead later.
        auto audioLeft = inLeft, audioRight = inRight;

        if (lookahead > 0)
        {
            const auto write = ringWrite;
            const auto read = write >= lookahead ? write - lookahead : write + lookaheadLength - lookahead;

            ringLeft[(size_t) write] = inLeft;
            ringRight[(size_t) write] = inRight;
            audioLeft = ringLeft[(size_t) read];
            audioRight = ringRight[(size_t) read];
        }

        double sourceLeft, sourceRight;

        if (listensToKey)
        {
            sourceLeft = keyAvailable ? keyLeft[i] : 0.0;
            sourceRight = keyAvailable ? keyRight[i] : 0.0;
        }
        else if (spec.feedback)
        {
            sourceLeft = state.previousOutput[0];
            sourceRight = state.previousOutput[1];
        }
        else
        {
            sourceLeft = inLeft;
            sourceRight = inRight;
        }

        // Phase 4 Wave 2 (item 23). The ring is kept filled whenever there's lookahead, so a
        // change to this band's own amount reads real history.
        if (lookahead > 0 && delaysDetector)
        {
            const auto write = ringWrite;

            detectorRingLeft[(size_t) write] = sourceLeft;
            detectorRingRight[(size_t) write] = sourceRight;

            if (detectorDelay > 0)
            {
                const auto read = write >= detectorDelay ? write - detectorDelay : write + lookaheadLength - detectorDelay;
                sourceLeft = detectorRingLeft[(size_t) read];
                sourceRight = detectorRingRight[(size_t) read];
            }
        }

        // Phase 4 Wave 2 (item 24): the detector EQ, on what the detector hears only.
        if (eqMoving)
        {
            state.logHp.next();
            state.logLp.next();
            state.tilt.next();
            updateDetectorEq (b, false);
        }

        if (state.hpOn || state.lpOn || state.tiltOn)
        {
            double* sources[] { &sourceLeft, &sourceRight };

            for (int ch = 0; ch < (rightEqSkipped ? 1 : 2); ++ch)
            {
                auto x = *sources[ch];

                if (state.hpOn)
                    for (int section = 0; section < 2; ++section)
                        x = state.hpFilters[(size_t) ch][(size_t) section].tick (state.hpSections[(size_t) section], x).high;

                if (state.lpOn)
                    for (int section = 0; section < 2; ++section)
                        x = state.lpFilters[(size_t) ch][(size_t) section].tick (state.lpSections[(size_t) section], x).low;

                if (state.tiltOn)
                {
                    const auto y = state.tiltB0 * x + state.tiltB1 * state.tiltX[(size_t) ch] - state.tiltA1 * state.tiltY[(size_t) ch];
                    state.tiltX[(size_t) ch] = x;
                    state.tiltY[(size_t) ch] = y;
                    x = y;
                }

                *sources[ch] = x;
            }

            if (rightEqSkipped)
                sourceRight = sourceLeft;
        }

        const auto detectorLeft = channelMode == 2 ? sourceRight : sourceLeft;
        const auto detectorRight = channelMode == 1 ? sourceLeft : sourceRight;

        double loudest;

        if (channel == MultiCompDsp::stereo)
        {
            state.meanSquare[0] += state.rmsCoefficient * (detectorLeft * detectorLeft - state.meanSquare[0]);
            state.meanSquare[1] += state.rmsCoefficient * (detectorRight * detectorRight - state.meanSquare[1]);

            // The louder channel sets the gain, so the band's stereo image holds.
            loudest = std::max ({ state.meanSquare[0], state.meanSquare[1], silenceFloor });
        }
        else
        {
            // Phase 3 Q2.6: one channel of the band, and the detector reads that channel.
            const auto detector = channel == MultiCompDsp::left  ? detectorLeft
                                : channel == MultiCompDsp::right ? detectorRight
                                : channel == MultiCompDsp::mid   ? 0.5 * (detectorLeft + detectorRight)
                                                   : 0.5 * (detectorLeft - detectorRight);

            state.meanSquare[0] += state.rmsCoefficient * (detector * detector - state.meanSquare[0]);
            loudest = std::max (state.meanSquare[0], silenceFloor);
        }

        // Phase 6 round 2 (S6): the peak, rising at once and falling over 30 ms, less Crest dB.
        if (crestOn)
        {
            const auto peakNow = channel == MultiCompDsp::stereo ? std::max (std::abs (detectorLeft), std::abs (detectorRight))
                               : channel == MultiCompDsp::left   ? std::abs (detectorLeft)
                               : channel == MultiCompDsp::right  ? std::abs (detectorRight)
                               : channel == MultiCompDsp::mid    ? std::abs (0.5 * (detectorLeft + detectorRight))
                                                                 : std::abs (0.5 * (detectorLeft - detectorRight));

            state.peak = std::max (peakNow, state.peak * (1.0 - crestRelease));
            loudest = std::max (loudest, state.peak * state.peak * crestFactor);
        }

        // Below 1:1 the slope is negative. The follower works on the size of the change, so
        // that attack still means the change starting. P6-MULTICOMP-1: under the quiet level the
        // curve gives exactly 0, and the level (only Upward reads it otherwise) isn't needed.
        auto level = 0.0;
        auto target = 0.0;
        auto levelKnown = false;

        // Phase 6 round 2 (S7): the threshold rises by Adaptive x the band below's overshoot. A
        // higher threshold only lowers the curve, so the quiet test still holds.
        const auto effectiveThreshold = adaptiveOn ? thresholdDb + std::min (maxAdaptiveDb, spec.adaptive * below[i]) : thresholdDb;

        if (! quietTest || loudest >= state.quietBelow)
        {
            level = levelDbOf (loudest);
            levelKnown = true;
            target = fancy::dsp::computeReduction (level, effectiveThreshold, std::abs (slope), kneeDb, false);
        }

        overshootOut[i] = levelKnown && level > effectiveThreshold ? level - effectiveThreshold : 0.0;   // S7, for the band above

        // Phase 6 round 2 (S4): the band's input through its own copy of the detector EQ and RMS,
        // read where the audio is (the output the loop hears is there too).
        auto inputLevel = 0.0;

        if (feedForward)
        {
            auto x0 = audioLeft, x1 = audioRight;

            if (state.hpOn || state.lpOn || state.tiltOn)
            {
                double* xs[] { &x0, &x1 };

                for (int ch = 0; ch < (rightEqSkipped ? 1 : 2); ++ch)
                {
                    auto x = *xs[ch];

                    if (state.hpOn)
                        for (int section = 0; section < 2; ++section)
                            x = state.inputHp[(size_t) ch][(size_t) section].tick (state.hpSections[(size_t) section], x).high;

                    if (state.lpOn)
                        for (int section = 0; section < 2; ++section)
                            x = state.inputLp[(size_t) ch][(size_t) section].tick (state.lpSections[(size_t) section], x).low;

                    if (state.tiltOn)
                    {
                        const auto y = state.tiltB0 * x + state.tiltB1 * state.inputTiltX[(size_t) ch] - state.tiltA1 * state.inputTiltY[(size_t) ch];
                        state.inputTiltX[(size_t) ch] = x;
                        state.inputTiltY[(size_t) ch] = y;
                        x = y;
                    }

                    *xs[ch] = x;
                }

                if (rightEqSkipped)
                    x1 = x0;
            }

            const auto inLeftDetector = channelMode == 2 ? x1 : x0;
            const auto inRightDetector = channelMode == 1 ? x0 : x1;
            double inputLoudest;

            if (channel == MultiCompDsp::stereo)
            {
                state.inputMeanSquare[0] += state.rmsCoefficient * (inLeftDetector * inLeftDetector - state.inputMeanSquare[0]);
                state.inputMeanSquare[1] += state.rmsCoefficient * (inRightDetector * inRightDetector - state.inputMeanSquare[1]);
                inputLoudest = std::max ({ state.inputMeanSquare[0], state.inputMeanSquare[1], silenceFloor });
            }
            else
            {
                const auto x = channel == MultiCompDsp::left  ? inLeftDetector
                             : channel == MultiCompDsp::right ? inRightDetector
                             : channel == MultiCompDsp::mid   ? 0.5 * (inLeftDetector + inRightDetector)
                                                              : 0.5 * (inLeftDetector - inRightDetector);
                state.inputMeanSquare[0] += state.rmsCoefficient * (x * x - state.inputMeanSquare[0]);
                inputLoudest = std::max (state.inputMeanSquare[0], silenceFloor);
            }

            inputLevel = levelDbOf (inputLoudest);

            // Downward only: an expander's (slope below 0) loop is left as it was.
            if (slope > 0.0)
                target += fancy::dsp::computeReduction (inputLevel, effectiveThreshold, slope * slope, kneeDb, false);
        }

        // Phase 6 round 2 (S8): Optical's own attack, two-stage release and memory, each follower
        // carried on from the other's value so switching doesn't jump.
        double change;

        if (spec.optical)
        {
            change = std::min (state.optical.follow (target), maxExpansionDb * 2.0);
            state.follower.envelope = change;
        }
        else
        {
            change = std::min (state.follower.follow (state.ballistics, target), maxExpansionDb * 2.0);
            state.optical.fast = state.optical.slow = 0.5 * change;
        }
        const auto reduction = slope < 0.0 ? -std::min (change, maxExpansionDb) : change;

        // Phase 2.1 U: the upward part, with its own follower on the band's ballistics. With
        // Upward off and Depth at 100 % this is the existing gain, to the bit.
        auto lift = 0.0;

        if (spec.upward || state.upFollower.envelope != 0.0)
        {
            auto liftTarget = 0.0;

            if (spec.upward && feedForward)
            {
                // Phase 6 round 2 (S4, as Comp's): the lift from the output at Up ratio's slope plus
                // the lift from the input at the slope squared; Max lift caps the sum, and the
                // Floor reads the input.
                const auto upThreshold = std::min (upThresholdDb, thresholdDb);
                const auto term = [upThreshold] (double levelDb, double s) { return levelDb < upThreshold ? (upThreshold - levelDb) * s : 0.0; };

                if (inputLevel >= floorDb)
                {
                    const auto lifted = std::min (maxLiftDb, term (level, upSlope) + term (inputLevel, upSlope * upSlope));
                    liftTarget = lifted * std::clamp ((inputLevel - floorDb) / fancy::dsp::upward::floorFadeDb, 0.0, 1.0);
                }
            }
            else if (spec.upward)
            {
                BandSpec upward;
                upward.upThresholdDb = upThresholdDb;
                upward.upRatio = upSlope < 1.0 ? 1.0 / (1.0 - upSlope) : 1.0e9;
                upward.maxLiftDb = maxLiftDb;
                upward.floorDb = floorDb;
                liftTarget = liftFor (level, thresholdDb, upward);
            }

            lift = state.upFollower.follow (state.ballistics, liftTarget);

            if (! spec.upward && lift < 1.0e-6)
                lift = state.upFollower.envelope = 0.0;
        }

        const auto totalDb = depth == 1.0 && lift == 0.0 ? gainDb - reduction : gainDb + depth * (lift - reduction);
        const auto gain = totalDb == 0.0 ? 1.0 : gainOf (totalDb);

        double compressedLeft, compressedRight;

        switch (channel)
        {
            case MultiCompDsp::left:  compressedLeft = audioLeft * gain; compressedRight = audioRight; break;
            case MultiCompDsp::right: compressedLeft = audioLeft; compressedRight = audioRight * gain; break;

            case MultiCompDsp::mid:
            case MultiCompDsp::side:
            {
                auto m = 0.5 * (audioLeft + audioRight);
                auto s = 0.5 * (audioLeft - audioRight);
                (channel == MultiCompDsp::mid ? m : s) *= gain;
                compressedLeft = m + s;
                compressedRight = m - s;
                break;
            }

            case MultiCompDsp::stereo:
            default:    compressedLeft = audioLeft * gain; compressedRight = audioRight * gain; break;
        }

        state.previousOutput[0] = compressedLeft;
        state.previousOutput[1] = compressedRight;

        // P6-MULTICOMP-9 (revision 1): Feedback hears the band after its gain change but before
        // its Gain and make-up, so they don't move where compression starts. At 0 dB of Gain the
        // two are the same gain (0 - r is -r exactly).
        if (revised && spec.feedback && gainDb != 0.0)
        {
            const auto changeDb = depth == 1.0 && lift == 0.0 ? -reduction : depth * (lift - reduction);
            const auto feedbackGain = changeDb == 0.0 ? 1.0 : gainOf (changeDb);

            switch (channel)
            {
                case MultiCompDsp::left:  state.previousOutput[0] = audioLeft * feedbackGain; state.previousOutput[1] = audioRight; break;
                case MultiCompDsp::right: state.previousOutput[0] = audioLeft; state.previousOutput[1] = audioRight * feedbackGain; break;

                case MultiCompDsp::mid:
                case MultiCompDsp::side:
                {
                    auto m = 0.5 * (audioLeft + audioRight);
                    auto s = 0.5 * (audioLeft - audioRight);
                    (channel == MultiCompDsp::mid ? m : s) *= feedbackGain;
                    state.previousOutput[0] = m + s;
                    state.previousOutput[1] = m - s;
                    break;
                }

                case MultiCompDsp::stereo:
                default:    state.previousOutput[0] = audioLeft * feedbackGain; state.previousOutput[1] = audioRight * feedbackGain; break;
            }
        }

        // Phase 4 Wave 2: the band's gain for the shelves, with Active's mix.
        if (dynamic)
        {
            const auto effective = 1.0 + (gain - 1.0) * activeMix;
            const auto index = (size_t) i;

            dynamicLR[0][index] = channel == MultiCompDsp::stereo || channel == MultiCompDsp::left ? effective : 1.0;
            dynamicLR[1][index] = channel == MultiCompDsp::stereo || channel == MultiCompDsp::right ? effective : 1.0;
            dynamicMS[0][index] = channel == MultiCompDsp::mid ? effective : 1.0;
            dynamicMS[1][index] = channel == MultiCompDsp::side ? effective : 1.0;
        }

        peakReduction = std::max (peakReduction, reduction * activeMix);

        if (recordingHistory)
            historyReduction[(size_t) (b * maxChunk + i)] = reduction * activeMix;

        wetLeft[i] += (audioLeft + (compressedLeft - audioLeft) * activeMix) * soloGain;
        wetRight[i] += (audioRight + (compressedRight - audioRight) * activeMix) * soloGain;

        dryLeft[i] += audioLeft;
        dryRight[i] += audioRight;
    }

    state.input.report (0, (float) inputPeak);
    state.input.report (1, (float) inputPeak);

    auto stored = state.gainReduction.load (std::memory_order_relaxed);
    const auto newPeak = (float) peakReduction;

    while (newPeak > stored && ! state.gainReduction.compare_exchange_weak (stored, newPeak, std::memory_order_relaxed))
    {
    }
}

// Phase 4 Wave 2: the input, delayed as the bands' audio is, through the bands' gains as shelves:
// an L/R cascade for Stereo, Left and Right bands, then an M/S one, run only while a band is Mid
// or Side.
void MultiCompDsp::processDynamic (int numSamples, int lookahead, bool mono) noexcept
{
    const auto count = activeConfig.bands;

    if (shelfCount != count - 1 || ! std::equal (crossoverHz.begin(), crossoverHz.begin() + std::max (0, count - 1), shelfHz.begin()))
    {
        shelfCount = count - 1;
        std::copy (crossoverHz.begin(), crossoverHz.end(), shelfHz.begin());

        for (auto* cascades : { &cascadeLR, &cascadeMS })
            for (auto& cascade : *cascades)
                cascade.setCrossovers (shelfHz.data(), shelfCount, sampleRate);
    }

    const auto usesMS = std::any_of (current.bands.begin(), current.bands.begin() + count,
                                     [] (const BandSpec& band) { return band.channel == mid || band.channel == side; });

    double gains[multicomp::maxBands];

    // P6-COMP-2 (MultiComp's share): the lookahead is under the ring's length.
    auto readPosition = bypassPosition >= lookahead ? bypassPosition - lookahead : bypassPosition + bypassLength - lookahead;

    for (int i = 0; i < numSamples; ++i, readPosition = readPosition + 1 == bypassLength ? 0 : readPosition + 1)
    {
        double x[2] { (double) bypassDelay[0][(size_t) readPosition], (double) bypassDelay[1][(size_t) readPosition] };

        // P6-MULTICOMP-5: on a mono bus (Stereo and Mid bands) the right's input and gains are the
        // left's, so its L/R shelves would give the same number.
        for (int ch = 0; ch < (mono ? 1 : 2); ++ch)
        {
            for (int b = 0; b < count; ++b)
                gains[b] = bandBuffer (gainsLR, b, ch)[i];

            x[ch] = cascadeLR[(size_t) ch].process (x[ch], gains);
        }

        if (mono)
            x[1] = x[0];

        if (usesMS)
        {
            double ms[2] { 0.5 * (x[0] + x[1]), 0.5 * (x[0] - x[1]) };

            for (int ch = 0; ch < 2; ++ch)
            {
                for (int b = 0; b < count; ++b)
                    gains[b] = bandBuffer (gainsMS, b, ch)[i];

                ms[ch] = cascadeMS[(size_t) ch].process (ms[ch], gains);
            }

            x[0] = ms[0] + ms[1];
            x[1] = ms[0] - ms[1];
        }

        dynamicOut[0][(size_t) i] = x[0];
        dynamicOut[1][(size_t) i] = x[1];
    }
}

// Phase 4 Wave 2 (item 26): each column is the largest reduction of every band in its span.
// The leftover fraction carries over, so columns keep exact time on average.
void MultiCompDsp::recordHistory (int numSamples) noexcept
{
    const auto count = activeConfig.bands;

    for (int i = 0; i < numSamples; ++i)
    {
        for (int b = 0; b < count; ++b)
            historyCurrent.reductionDb[(size_t) b] = std::max (historyCurrent.reductionDb[(size_t) b], (float) historyReduction[(size_t) (b * maxChunk + i)]);

        historyPosition += 1.0;

        if (historyPosition >= samplesPerHistoryColumn)
        {
            const auto write = historyWrite.load (std::memory_order_relaxed);
            const auto next = (write + 1) % historyCapacity;

            // A full FIFO (no reader for a while) drops the column rather than overrun the reader.
            if (next != historyRead.load (std::memory_order_acquire))
            {
                historyFifo[(size_t) write] = historyCurrent;
                historyWrite.store (next, std::memory_order_release);
            }

            historyCurrent = {};
            historyPosition -= samplesPerHistoryColumn;
        }
    }
}

int MultiCompDsp::popHistory (HistoryColumn* destination, int maxColumns) noexcept
{
    const auto write = historyWrite.load (std::memory_order_acquire);
    auto read = historyRead.load (std::memory_order_relaxed);
    auto count = 0;

    while (read != write && count < maxColumns)
    {
        destination[count++] = historyFifo[(size_t) read];
        read = (read + 1) % historyCapacity;
    }

    historyRead.store (read, std::memory_order_release);
    return count;
}

void MultiCompDsp::process (float* const* main, int numMain, const float* const* sidechain, int numSidechain, int numSamples) noexcept
{
    for (int done = 0; done < numSamples;)
    {
        const auto chunk = std::min (numSamples - done, maxChunk);
        processChunk (main, numMain, sidechain, numSidechain, done, chunk);
        done += chunk;
    }
}

void MultiCompDsp::processChunk (float* const* main, int numMain, const float* const* sidechain, int numSidechain, int offset, int numSamples) noexcept
{
    updateConfig (numSamples);

    if (synchronousDesign)
        updateLinearDesign (current);

    const auto keyAvailable = numSidechain > 0 && needsKey();

    // P6-MULTICOMP-5: a mono bus runs the crossovers, the right detector EQ, the L/R shelves and the
    // mix on the left only. Back in stereo, their right channels take the left's state first: the
    // state they would have had with the copy, so a switch mid-stream renders as before too.
    const auto mono = rightInSync && monoSafe (numMain);

    if (! mono && monoActive)
    {
        mainCrossover.copyChannelState (0, 1);
        if (activeConfig.newLinear)
            linearCrossover2.copyLeftToRight();
        else
            linearCrossover.copyLeftToRight();

        cascadeLR[1] = cascadeLR[0];
    }

    monoActive = mono;

    if (! mono)
        rightInSync = false;

    // P6-COMP-2 (MultiComp's share): positions wrap by comparison, not %.
    auto writePosition = bypassPosition;

    for (int i = 0; i < numSamples; ++i, writePosition = writePosition + 1 == bypassLength ? 0 : writePosition + 1)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto in = sanitise (main[std::min (ch, numMain - 1)][offset + i]);

            inputs[ch][(size_t) i] = (float) in;
            bypassDelay[ch][(size_t) writePosition] = (float) in;

            if (keyAvailable)
                inputs[ch + 2][(size_t) i] = (float) sanitise (sidechain[std::min (ch, numSidechain - 1)][offset + i]);
        }
    }

    if (activeConfig.crossover == CrossoverType::linear && activeConfig.newLinear)
    {
        linearCrossover2.process (inputs[0].data(), inputs[1].data(), inputs[2].data(), inputs[3].data(),
                                  bands.data(), keyAvailable ? keyBands.data() : nullptr, maxChunk, numSamples, mono);
    }
    else if (activeConfig.crossover == CrossoverType::linear)
    {
        linearCrossover.process (inputs[0].data(), inputs[1].data(), inputs[2].data(), inputs[3].data(),
                                 bands.data(), keyAvailable ? keyBands.data() : nullptr, maxChunk, numSamples, mono);
    }
    else
    {
        mainCrossover.process (inputs[0].data(), inputs[1].data(), bands.data(), maxChunk, numSamples, mono ? 1 : 2);

        if (keyAvailable)
            keyCrossover.process (inputs[2].data(), inputs[3].data(), keyBands.data(), maxChunk, numSamples);
    }

    for (int ch = 0; ch < 2; ++ch)
    {
        std::fill_n (wetMix[ch].begin(), numSamples, 0.0);
        std::fill_n (dryMix[ch].begin(), numSamples, 0.0);
    }

    recordingHistory = historyActive.load (std::memory_order_relaxed); // Phase 4 Wave 2

    for (int b = 0; b < activeConfig.bands; ++b)
        compressBand (b, numSamples, keyAvailable, mono);

    if (recordingHistory)
        recordHistory (numSamples);

    lookaheadPosition = (lookaheadPosition + numSamples) % lookaheadLength;

    if (isDynamic())
        processDynamic (numSamples, activeConfig.lookahead, mono);

    // The bypass path waits as long as the bands: the crossover and the lookahead.
    const auto crossoverLatency = (activeConfig.crossover == CrossoverType::linear ? linearCrossover.getLatencySamples() : 0)
                                + activeConfig.lookahead;

    // The crossover and lookahead latency is under the ring's length (prepare sizes it so).
    auto readPosition = bypassPosition >= crossoverLatency ? bypassPosition - crossoverLatency
                                                           : bypassPosition + bypassLength - crossoverLatency;

    for (int i = 0; i < numSamples; ++i, readPosition = readPosition + 1 == bypassLength ? 0 : readPosition + 1)
    {
        const auto wetGain = wet.next();
        const auto dryGain = dry.next();
        const auto outputGain = output.next();
        const auto bypassAmount = bypass.next();
        const auto limit = limiterAmount.next();
        const auto fade = switchGain.next();

        double out[2];

        // Phase 4 Wave 2: in Dynamic phase the wet signal is the shelved input and Dry is the
        // input itself, blended to the LR 24 bands while a band is soloed or muted.
        const auto path = isDynamic() ? bandPath.next() : 1.0;

        for (int ch = 0; ch < (mono ? 1 : 2); ++ch)
        {
            const auto delayed = (double) bypassDelay[ch][(size_t) readPosition];
            auto mixed = (wetMix[ch][(size_t) i] * wetGain + dryMix[ch][(size_t) i] * dryGain) * outputGain;

            if (path < 1.0)
            {
                const auto shelved = (dynamicOut[ch][(size_t) i] * wetGain + delayed * dryGain) * outputGain;
                mixed = path <= 0.0 ? shelved : shelved + (mixed - shelved) * path;
            }

            out[ch] = bypassAmount >= 1.0 ? delayed : mixed + (delayed - mixed) * bypassAmount;
        }

        // P6-MULTICOMP-5: the linked limiter hears both, as it did with the copy.
        if (mono)
            out[1] = out[0];

        if (activeConfig.limiter)
            limiter.process (out[0], out[1], limit);

        for (int ch = 0; ch < numMain; ++ch)
            main[ch][offset + i] = (float) (out[ch] * fade);
    }

    bypassPosition = (bypassPosition + numSamples) % bypassLength;
}
