#include "CompDsp.h"

#include <fancy/dsp/Upward.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace
{
constexpr double butterworthQ = 0.70710678118654752;
constexpr double switchFadeMs = 2.0;
constexpr double switchSettleSeconds = 0.003;
constexpr double configDebounceSeconds = 0.05;
constexpr double highPassOffHz = 20.5;
constexpr double lowPassOffHz = 23900.0;
constexpr double minDetectorAverageMs = 0.1;

// Phase 3 Q2.5 (docs/comp.md).
constexpr double parameterMs = 20.0;
constexpr double characterFadeMs = 10.0;
constexpr double emphasisDb = 4.0;          // Warm tilts the lows up into the curve, Bright the highs
constexpr double characterDcHz = 5.0;
constexpr double autoAverageMs = 3000.0;
constexpr double autoGateMs = 5.0;
constexpr double autoGatePower = 1.0e-6;    // -60 dBFS: below it the long-term level holds,
constexpr double autoRelativeGate = 1.0e-4; // and 40 dB under the long-term level, so a pause doesn't drag it down
constexpr double autoOffsetMs = 50.0;
constexpr int autoUpdateSamples = 16;
constexpr int eqUpdateSamples = 16;

// Phase 6 round 2 (docs/phase6-design/comp.md), revision 2.
constexpr double autoReleaseHoldMs = 16.0;  // P6-COMP-S2
constexpr double crestAverageMs = 300.0;    // P6-COMP-S4: the recent average a hit is judged against
constexpr double crestFloorDb = 1.0;        // and its weight: 0 at 1 dB of crest or less,
constexpr double crestSpanDb = 4.0;         // 1 at 5 dB or more

// Phase 4 Wave 1 (docs/comp.md).
constexpr double listenFadeMs = 10.0;

// Phase 4 Wave 2 (docs/comp.md, item 13): Butterworth sections for 12, 24 and 48 dB/oct, all at
// the cut's frequency, so its -3 dB point stays put.
constexpr int cutStages (int slope) noexcept
{
    return slope == CompDsp::slope48 ? 4 : slope == CompDsp::slope24 ? 2 : 1;
}

constexpr double cutQ[3][4] { { butterworthQ, 0.0, 0.0, 0.0 },
                              { 0.54119610014619698, 1.3065629648763766, 0.0, 0.0 },
                              { 0.50979557910415917, 0.60134488693504529, 0.89997622313641570, 2.5629154477415055 } };

using fancy::dsp::timeCoefficient;

double dbToGain (double db) noexcept
{
    return std::pow (10.0, db / 20.0);
}

double slopeFor (double ratio) noexcept
{
    return ratio >= CompDsp::infiniteRatio ? 1.0 : 1.0 - 1.0 / ratio;
}

// P6-COMP-S1 with Upward (revision 2, feedback): the lift from the output at Up ratio's slope plus
// the lift from the input at the slope squared, which settles at the lift feed-forward gives.
// Max lift and Floor apply to the sum; the Floor reads the input, the signal's own level.
double blendedLift (double outputLevelDb, double inputLevelDb, double thresholdDb, double upThresholdDb, double upSlope,
                    double maxLiftDb, double floorDb) noexcept
{
    const auto upThreshold = std::min (upThresholdDb, thresholdDb);

    if (inputLevelDb < floorDb)
        return 0.0;

    const auto term = [upThreshold] (double levelDb, double slope) { return levelDb < upThreshold ? (upThreshold - levelDb) * slope : 0.0; };
    const auto lift = std::min (maxLiftDb, term (outputLevelDb, upSlope) + term (inputLevelDb, upSlope * upSlope));
    const auto fade = std::clamp ((inputLevelDb - floorDb) / fancy::dsp::upward::floorFadeDb, 0.0, 1.0);
    return lift * fade;
}

double sanitise (float sample) noexcept
{
    return std::isfinite (sample) ? (double) sample : 0.0;
}
} // namespace

CompDsp::CompDsp() = default;
CompDsp::~CompDsp() = default;

double CompDsp::computeReduction (double levelDb, double thresholdDb, double slope, double kneeDb, bool weird) noexcept
{
    return fancy::dsp::computeReduction (levelDb, thresholdDb, slope, kneeDb, weird);
}

// Character -------------------------------------------------------------------

void CompDsp::CharacterStage::prepare (int type, double rate) noexcept
{
    namespace sat = fancy::dsp::saturation;

    curve = sat::Curve {};
    curve.tape = 0.0;

    if (type == bright)
    {
        // Sature's transistor knee: symmetric, so odd harmonics.
        curve.soft = 0.0;
        curve.transistor = 1.0;
    }
    else
    {
        // Sature's soft curve with Tube's later negative half: even harmonics from the start.
        curve.soft = 1.0;
        curve.negativeLimit = sat::tubeNegativeLimit;
    }

    const auto tilt = type == bright ? emphasisDb : -emphasisDb;
    emphasis.set (tilt, rate);
    deEmphasis.set (-tilt, rate);

    blockDc = type == warm;
    dcCoefficient = std::exp (-2.0 * std::numbers::pi * characterDcHz / rate);

    reset();
}

void CompDsp::CharacterStage::reset() noexcept
{
    pre.reset();
    post.reset();
    adaa.reset();
    previousU = 0.0;
    dcInput = dcOutput = 0.0;
}

// The stage adds what the curve changes, rather than replacing the signal: the curve's output
// minus its own linear part (the ADAA's two-sample average). Quiet material then passes
// untouched, without the ADAA's half-sample average, and only the added part lags.
double CompDsp::CharacterStage::process (double x, double driveGain, double amount) noexcept
{
    const auto u = driveGain * pre.process (emphasis, x);
    const auto shaped = adaa.process (curve, u, false, 0.0);
    const auto linear = 0.5 * (u + previousU);
    previousU = u;

    auto added = post.process (deEmphasis, (shaped - linear) / driveGain);

    if (blockDc)
    {
        // One-pole DC blocker on the added part: Warm's asymmetry makes DC on loud signals.
        const auto y = added - dcInput + dcCoefficient * dcOutput;
        dcInput = added;
        dcOutput = y;
        added = y;
    }

    return x + amount * added;
}

CompDsp::Oversampler* CompDsp::oversamplerFor (const Config& config, bool sidechainPath) const noexcept
{
    if (config.oversampling == off)
        return nullptr;

    const auto index = (size_t) ((config.oversampling - 1) * 2 + (config.minimumPhase ? 1 : 0));
    return sidechainPath ? keyOversamplers[index].get() : mainOversamplers[index].get();
}

int CompDsp::factorOf (const Config& config) const noexcept
{
    return 1 << config.oversampling;
}

int CompDsp::latencyOf (const Config& config) const noexcept
{
    auto latency = config.preCompSamples;

    if (config.oversampling != off)
        latency += oversamplerLatencies[(size_t) ((config.oversampling - 1) * 2 + (config.minimumPhase ? 1 : 0))];

    if (config.limiter)
        latency += limiter.getLatencySamples();

    return latency;
}

CompDsp::Config CompDsp::configFor (const Targets& targets) const noexcept
{
    Config config;
    config.oversampling = targets.oversampling;
    config.minimumPhase = targets.minimumPhase;
    config.limiter = targets.limitOutput;
    config.linkMode = targets.linkMode;
    config.preCompSamples = (int) std::lround (targets.preCompMs * 0.001 * sampleRate);
    return config;
}

void CompDsp::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    trigger.prepare (newSampleRate); // Phase 4 Wave 2, at the base rate

    const auto build = [] (int stages, bool minimumPhase)
    {
        auto oversampler = std::make_unique<Oversampler> (2);
        oversampler->setUsingIntegerLatency (true);

        for (int stage = 0; stage < stages; ++stage)
        {
            const auto transition = stage == 0 ? 0.06f : 0.12f;
            const auto stopband = -100.0f + 10.0f * (float) stage;

            oversampler->addOversamplingStage (minimumPhase ? Oversampler::filterHalfBandPolyphaseIIR
                                                            : Oversampler::filterHalfBandFIREquiripple,
                                               transition, stopband, transition, stopband);
        }

        oversampler->initProcessing ((size_t) maxChunk);
        return oversampler;
    };

    int maxOversamplerLatency = 0;

    for (int stages = 1; stages <= maxStages; ++stages)
    {
        for (int phase = 0; phase < 2; ++phase)
        {
            const auto index = (size_t) ((stages - 1) * 2 + phase);

            mainOversamplers[index] = build (stages, phase == 1);
            keyOversamplers[index] = build (stages, phase == 1);
            oversamplerLatencies[index] = juce::roundToInt (mainOversamplers[index]->getLatencyInSamples());
            maxOversamplerLatency = std::max (maxOversamplerLatency, oversamplerLatencies[index]);
        }
    }

    limiter.prepare (sampleRate);

    mainBuffer.setSize (2, maxChunk);
    keyBuffer.setSize (2, maxChunk);

    const auto maxPreComp = (int) std::ceil (maxPreCompMs * 0.001 * sampleRate);

    dryLength = maxPreComp + maxOversamplerLatency + maxChunk + 1;
    preCompLength = maxPreComp * maxFactor + maxChunk * maxFactor + 1;

    for (auto& state : channels)
    {
        state.dryDelay.assign ((size_t) dryLength, 0.0f);
        state.preCompDelay.assign ((size_t) preCompLength, 0.0f);
    }

    wet.setTime (20.0, sampleRate);
    dry.setTime (20.0, sampleRate);
    output.setTime (20.0, sampleRate);
    bypass.setTime (10.0, sampleRate);
    limiterAmount.setTime (10.0, sampleRate);
    switchGain.setTime (switchFadeMs, sampleRate);
    removedMix.setTime (listenFadeMs, sampleRate);

    reset();
}

void CompDsp::setNewSmootherTimes() noexcept
{
    for (auto* smoother : { &upThreshold, &upSlope, &maxLift, &upFloor, &drive })
        smoother->setTime (parameterMs, internalRate);

    for (auto& band : eqSmoothers)
        for (auto* smoother : { &band.logFrequency, &band.gain, &band.q })
            smoother->setTime (parameterMs, internalRate);

    characterAmount.setTime (characterFadeMs, internalRate);
    rangeLimit.setTime (parameterMs, internalRate);
    removedAmount.setTime (listenFadeMs, internalRate);
    autoOffset.setTime (autoOffsetMs, internalRate);

    longTermCoefficient = timeCoefficient (autoAverageMs, internalRate);
    gateCoefficient = timeCoefficient (autoGateMs, internalRate);

    // Phase 6 round 2 (revision 2).
    follow.setTime (parameterMs, internalRate);                          // P6-COMP-S5
    crestCoefficient = timeCoefficient (crestAverageMs, internalRate);  // P6-COMP-S4

    for (auto& state : channels)
        state.crestWeightUsed = -1.0; // the fast coefficient is worked out again at the new rate
}

void CompDsp::setNewTargets (const Targets& targets) noexcept
{
    upThreshold.setTarget (targets.upThresholdDb);
    upSlope.setTarget (1.0 - 1.0 / std::max (1.0, targets.upRatio));
    maxLift.setTarget (targets.maxLiftDb);
    upFloor.setTarget (targets.floorDb);
    drive.setTarget (targets.driveDb);
    follow.setTarget (std::clamp (targets.characterFollow, 0.0, 1.0)); // P6-COMP-S5

    for (size_t b = 0; b < (size_t) numDetectorBands; ++b)
    {
        // Phase 4 Wave 2: Off fades the band out as 0 dB does, in the shape it had.
        const auto type = targets.eqTypes[b];

        eqSmoothers[b].logFrequency.setTarget (std::log (targets.eq[b].frequencyHz));
        eqSmoothers[b].gain.setTarget (type == bandOff ? 0.0 : targets.eq[b].gainDb);
        eqSmoothers[b].q.setTarget (targets.eq[b].q);

        if (type != bandOff && type != eqShapes[b])
        {
            eqShapes[b] = type;
            eqNeedsUpdate = true;
        }

        // P6-COMP-3: the per-sample loop runs only while one of them moves.
        for (const auto* smoother : { &eqSmoothers[b].logFrequency, &eqSmoothers[b].gain, &eqSmoothers[b].q })
            eqSmoothing = eqSmoothing || smoother->isSmoothing();
    }

    if (! targets.autoThreshold)
        autoOffset.setTarget (0.0);

    // Range: a cap on the reduction. Switching it on starts at its value; moves are smoothed.
    const auto wantRange = targets.rangeDb > 0.0;

    if (wantRange && ! rangeOn)
        rangeLimit.snapTo (targets.rangeDb);

    rangeOn = wantRange;

    if (wantRange)
        rangeLimit.setTarget (targets.rangeDb);

    removedAmount.setTarget (targets.listenRemoved ? 1.0 : 0.0);
    removedMix.setTarget (targets.listenRemoved ? 1.0 : 0.0);

    // Character: a change of Type or Position fades the stage out, switches, and fades in.
    const auto wanted = targets.character;

    if (wanted != activeCharacter || (wanted != characterOff && targets.characterPost != activeCharacterPost))
        characterAmount.setTarget (0.0);
    else
        characterAmount.setTarget (activeCharacter == characterOff ? 0.0 : 1.0);
}

void CompDsp::activateCharacter() noexcept
{
    activeCharacter = current.character;
    activeCharacterPost = current.characterPost;

    for (auto& state : channels)
        state.character.prepare (activeCharacter, internalRate);

    characterAmount.setTarget (activeCharacter == characterOff ? 0.0 : 1.0);
}

void CompDsp::updateEqCoefficients() noexcept
{
    namespace matched = fancy::dsp::matched;

    for (size_t b = 0; b < (size_t) numDetectorBands; ++b)
    {
        const auto gainDb = eqSmoothers[b].gain.getCurrent();
        const auto active = gainDb != 0.0;

        if (! active)
        {
            // A band at 0 dB is skipped entirely, and starts again from rest.
            if (eqActive[b])
                for (auto& state : channels)
                    state.eq[b] = {};

            eqActive[b] = false;
            continue;
        }

        matched::BandSpec spec;
        spec.type = eqShapes[b] == bandLowShelf ? matched::BandType::lowShelf
                  : eqShapes[b] == bandHighShelf ? matched::BandType::highShelf
                                                 : matched::BandType::band;
        spec.frequencyHz = std::exp (eqSmoothers[b].logFrequency.getCurrent());
        spec.gainDb = gainDb;
        spec.q = eqSmoothers[b].q.getCurrent();
        spec.order = 2;
        spec.on = true;

        const auto filter = matched::design (spec, internalRate);
        eqSections[b] = filter.numSections > 0 ? filter.sections[0] : matched::Section {};
        eqActive[b] = true;
    }
}

void CompDsp::InputPath::reset() noexcept
{
    detector.reset();
    eq.fill ({});
    follower.reset();

    for (auto& section : highPassExtra)
        section.reset();

    for (auto& section : lowPassExtra)
        section.reset();
}

template <typename Path>
double CompDsp::filterEq (Path& state, double x) noexcept
{
    for (size_t b = 0; b < (size_t) numDetectorBands; ++b)
    {
        if (! eqActive[b])
            continue;

        const auto& s = eqSections[b];
        auto& z = state.eq[b];

        const auto y = s.b0 * x + z.z1;
        z.z1 = s.b1 * x - s.a1 * y + z.z2;
        z.z2 = s.b2 * x - s.a2 * y;
        x = y;
    }

    return x;
}

// Phase 4 Wave 2: Highpass then Lowpass, each a cascade at its slope. At 12 dB/oct both, this is
// DetectorFilter::filter itself, so the path stays as it was to the bit.
template <typename Path>
double CompDsp::filterCuts (Path& state, double x, double highPassBlend, double lowPassBlend) noexcept
{
    if (activeHighPassSlope == slope12 && activeLowPassSlope == slope12)
        return state.detector.filter (x, highPassStages[0], lowPassStages[0], highPassBlend, lowPassBlend);

    auto high = state.detector.highPass.tick (highPassStages[0], x).high;

    for (int k = 1; k < cutStages (activeHighPassSlope); ++k)
        high = state.highPassExtra[(size_t) k - 1].tick (highPassStages[(size_t) k], high).high;

    const auto afterHighPass = x + (high - x) * highPassBlend;
    auto low = state.detector.lowPass.tick (lowPassStages[0], afterHighPass).low;

    for (int k = 1; k < cutStages (activeLowPassSlope); ++k)
        low = state.lowPassExtra[(size_t) k - 1].tick (lowPassStages[(size_t) k], low).low;

    return afterHighPass + (low - afterHighPass) * lowPassBlend;
}

// P6-CORE-8 (revision 1): filterCuts with a cut at a blend of exactly 0 left out. Its sections
// don't run, so they rest, and compress resets them when the cut comes back. While a cut is off
// the output is filterCuts' to the bit (x + (h - x) * 0 is x); it differs only once a cut that
// was off comes back, starting from rest rather than from a state that kept running.
template <typename Path>
double CompDsp::filterCutsResting (Path& state, double x, double highPassBlend, double lowPassBlend) noexcept
{
    auto afterHighPass = x;

    if (highPassBlend != 0.0)
    {
        auto high = state.detector.highPass.tick (highPassStages[0], x).high;

        for (int k = 1; k < cutStages (activeHighPassSlope); ++k)
            high = state.highPassExtra[(size_t) k - 1].tick (highPassStages[(size_t) k], high).high;

        afterHighPass = x + (high - x) * highPassBlend;
    }

    if (lowPassBlend == 0.0)
        return afterHighPass;

    auto low = state.detector.lowPass.tick (lowPassStages[0], afterHighPass).low;

    for (int k = 1; k < cutStages (activeLowPassSlope); ++k)
        low = state.lowPassExtra[(size_t) k - 1].tick (lowPassStages[(size_t) k], low).low;

    return afterHighPass + (low - afterHighPass) * lowPassBlend;
}

void CompDsp::setCutCoefficients (bool highPass, double frequencyHz) noexcept
{
    const auto slope = highPass ? activeHighPassSlope : activeLowPassSlope;
    auto& stages = highPass ? highPassStages : lowPassStages;

    for (int k = 0; k < cutStages (slope); ++k)
        stages[(size_t) k].set (frequencyHz, cutQ[slope][k], internalRate);
}

// A new slope takes effect at once, its added sections starting from rest.
void CompDsp::setCutSlopes (int highPassSlope, int lowPassSlope) noexcept
{
    highPassSlope = juce::jlimit ((int) slope12, (int) slope48, highPassSlope);
    lowPassSlope = juce::jlimit ((int) slope12, (int) slope48, lowPassSlope);

    if (highPassSlope != activeHighPassSlope)
    {
        activeHighPassSlope = highPassSlope;

        for (auto& state : channels)
        {
            for (auto& section : state.highPassExtra)
                section.reset();

            for (auto& section : state.input.highPassExtra)
                section.reset();
        }

        setCutCoefficients (true, std::exp (logHighPass.getCurrent()));
    }

    if (lowPassSlope != activeLowPassSlope)
    {
        activeLowPassSlope = lowPassSlope;

        for (auto& state : channels)
        {
            for (auto& section : state.lowPassExtra)
                section.reset();

            for (auto& section : state.input.lowPassExtra)
                section.reset();
        }

        setCutCoefficients (false, std::exp (logLowPass.getCurrent()));
    }
}

void CompDsp::resetCore()
{
    trigger.reset();

    for (auto& oversampler : mainOversamplers)
        if (oversampler != nullptr)
            oversampler->reset();

    for (auto& oversampler : keyOversamplers)
        if (oversampler != nullptr)
            oversampler->reset();

    for (auto& state : channels)
    {
        state.detector.reset();
        state.follower.reset();
        state.optical.reset();
        state.previousOutput = 0.0;
        std::fill (state.dryDelay.begin(), state.dryDelay.end(), 0.0f);
        std::fill (state.preCompDelay.begin(), state.preCompDelay.end(), 0.0f);

        state.upFollower.reset();
        state.character.reset();
        state.eq.fill ({});

        for (auto& section : state.highPassExtra)
            section.reset();

        for (auto& section : state.lowPassExtra)
            section.reset();

        // Phase 6 round 2 (revision 2).
        state.input.reset();
        state.crestMeanSquare = 0.0;
        state.crestWeight = 1.0;
        state.crestWeightUsed = -1.0;
        state.lastReduction = 0.0;
    }

    inputPathRunning = false;

    // Auto threshold starts from the reference, so its offset begins at 0 dB.
    longTermPower = std::pow (10.0, autoReferenceDb / 10.0);
    gatePower = 0.0;
    autoCountdown = 0;
    autoOffset.snapTo (0.0);
    autoOffsetDisplay.store (0.0f, std::memory_order_relaxed);

    history.restart();
    haveLastBeat = false;

    highPassResting = lowPassResting = true; // the sections were just reset

    limiter.reset();
    dryPosition = 0;
    preCompPosition = 0;
}

void CompDsp::reset()
{
    resetCore();
}

void CompDsp::updateBallistics() noexcept
{
    ballistics.set (current.attackMs, current.releaseMs, current.attack90, current.autoRelease, current.linearRelease, internalRate);

    // Hold is the reduction's only: the lift keeps the same times without it.
    upBallistics = ballistics;
    upBallistics.hold = 0;
    ballistics.setHold (current.holdMs, internalRate);

    // P6-COMP-S2 (revision 2): Auto release holds at least 16 ms; the lift's times keep none.
    ballistics.setAutoReleaseHold (current.dspRevision >= 2 ? autoReleaseHoldMs : 0.0, internalRate);

    // Revision 2 with Auto release: the hold restarts on peaks within 0.001 dB of the envelope,
    // so a short Attack, whose envelope sits on each peak, doesn't let S2's hold run out mid-cycle
    // (model, Attack 0.1 ms, 55 Hz at 48 kHz: -62 dB THD without it, -126 with it). With Auto
    // off, Hold is as in revision 1, to the bit; revisions 0 and 1 keep none.
    ballistics.setHoldTolerance (current.dspRevision >= 2 && current.autoRelease ? 0.001 : 0.0);

    for (auto& state : channels)
        state.crestWeightUsed = -1.0; // P6-COMP-S4: Release may have moved

    // Phase 4 Wave 2: Optical's times, copied into each channel's follower as it runs.
    opticalTimes.set (current.attackMs, current.releaseMs, current.attack90, current.holdMs, internalRate);
}

void CompDsp::setTargets (const Targets& targets)
{
    current = targets;

    trigger.setStep (targets.syncStepBeats);
    trigger.setShape (targets.syncShape);

    threshold.setTarget (targets.thresholdDb);
    slope.setTarget (slopeFor (targets.ratio));
    knee.setTarget (targets.kneeDb);
    // Auto make-up with Range on counts only what Range lets Comp take off (Decision 1 A).
    if (! targets.autoMakeup)
        makeup.setTarget (0.0);
    else if (targets.rangeDb > 0.0)
        makeup.setTarget (0.5 * std::min (targets.rangeDb, slopeFor (targets.ratio) * -targets.thresholdDb));
    else
        makeup.setTarget (0.5 * slopeFor (targets.ratio) * -targets.thresholdDb);
    rms.setTarget (targets.rmsMs);
    previewAmount.setTarget (targets.previewFilter ? 1.0 : 0.0);

    const auto limit = 0.45 * internalRate;

    logLowPass.setTarget (std::log (std::min (targets.lowpassHz, limit)));
    logHighPass.setTarget (std::log (std::min (targets.highpassHz, limit)));
    lowPassAmount.setTarget (targets.lowpassHz >= lowPassOffHz ? 0.0 : 1.0);
    highPassAmount.setTarget (targets.highpassHz <= highPassOffHz ? 0.0 : 1.0);

    wet.setTarget (targets.wetGain);
    dry.setTarget (targets.dryGain);
    output.setTarget (targets.outputGain);
    bypass.setTarget (targets.bypass ? 1.0 : 0.0);
    limiterAmount.setTarget (targets.limitOutput && ! targets.bypass ? 1.0 : 0.0);

    setNewTargets (targets);
    updateBallistics();
    setCutSlopes (targets.highPassSlope, targets.lowPassSlope); // Phase 4 Wave 2
}

void CompDsp::applyConfig (const Config& config)
{
    activeConfig = config;
    activeLatency = latencyOf (config);
    internalRate = sampleRate * (double) factorOf (config);

    for (auto* smoother : { &threshold, &slope, &knee, &makeup, &rms, &previewAmount, &lowPassAmount, &highPassAmount, &logLowPass, &logHighPass })
        smoother->setTime (20.0, internalRate);

    // At high frequencies an instantaneous level swings the envelope follower through a sharp
    // sawtooth on every half cycle. Its harmonics pass the oversampled Nyquist and fold into
    // the gain, where no later filter can reach them. A short average keeps the level steady.
    maxDetectorCoefficient = config.oversampling == off ? 1.0 : timeCoefficient (minDetectorAverageMs, internalRate);

    setNewSmootherTimes();
    history.prepare (internalRate);
    resetCore();
    setTargets (current);

    setCutCoefficients (false, std::exp (logLowPass.getCurrent()));
    setCutCoefficients (true, std::exp (logHighPass.getCurrent()));
    rmsCoefficient = timeCoefficient (rms.getCurrent(), internalRate);

    // The rate changed: the character's filters and the detector EQ follow it.
    for (auto& state : channels)
        state.character.prepare (activeCharacter, internalRate);

    updateEqCoefficients();
}

void CompDsp::snapToTargets (const Targets& targets)
{
    current = targets;

    wantedConfig = configFor (targets);
    wantedStableSamples = 0;
    holdSamples = 0;

    // Character goes straight to its Type and Position.
    activeCharacter = targets.character;
    activeCharacterPost = targets.characterPost;

    applyConfig (wantedConfig);

    for (auto* smoother : { &threshold, &slope, &knee, &makeup, &rms, &previewAmount, &lowPassAmount, &highPassAmount, &logLowPass, &logHighPass,
                            &wet, &dry, &output, &bypass, &limiterAmount,
                            &upThreshold, &upSlope, &maxLift, &upFloor, &drive, &follow, &characterAmount,
                            &rangeLimit, &removedAmount, &removedMix })
        smoother->snapToTarget();

    for (auto& band : eqSmoothers)
        for (auto* smoother : { &band.logFrequency, &band.gain, &band.q })
            smoother->snapToTarget();

    driveGain = dbToGain (drive.getCurrent());
    eqNeedsUpdate = false;
    eqCountdown = 0;
    updateEqCoefficients();

    rmsCoefficient = timeCoefficient (targets.rmsMs, internalRate);

    switchGain.snapTo (1.0);

    setCutCoefficients (false, std::exp (logLowPass.getCurrent()));
    setCutCoefficients (true, std::exp (logHighPass.getCurrent()));
}

void CompDsp::updateConfig (int numSamples)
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

void CompDsp::compress (float* const* signal, const float* const* key, int numSamples)
{
    const auto factor = factorOf (activeConfig);
    const auto preCompDelay = activeConfig.preCompSamples * factor;

    // Phase 4 Wave 2 (docs/comp.md, item 14): in the M/S modes the two channels are mid and side
    // from here to the end of the sample, and turn back into left and right there.
    const auto mode = activeConfig.linkMode;
    const auto midSide = mode != linkStereo;

    // Phase 6 (P6-CORE-1): revision 1's changes, P6-COMP-5 and P6-CORE-8.
    const auto revised = current.dspRevision >= 1;

    // Revision 2 (docs/phase6-design/comp.md). P6-COMP-S1: feedback from a main detector input
    // adds the feed-forward term, read from the input by a second detector path, which starts
    // from rest when the term comes on. P6-COMP-S4: Auto release's fast stage chosen by crest.
    const auto round2 = current.dspRevision >= 2;
    const auto mainDetector = current.detector == mainLR || current.detector == mainL || current.detector == mainR
                           || current.detector == mid || current.detector == side;
    const auto feedForwardTerm = round2 && current.feedback && mainDetector;
    const auto crestOn = round2 && current.autoRelease && ! current.optical;

    if (feedForwardTerm && ! inputPathRunning)
        for (auto& state : channels)
            state.input.reset();

    inputPathRunning = feedForwardTerm;

    double peakReduction[2] { 0.0, 0.0 };
    auto peakLift = 0.0;
    auto historyIn = 0.0, historyOut = 0.0;
    double historyReduction[2] { 0.0, 0.0 };
    auto lastLevel = -100.0;

    // P6-COMP-2: the pre-comp delay's positions wrap by comparison, not %. The delay never
    // exceeds the buffer, so these are the old (w + length - delay) % length to the integer.
    auto writePosition = preCompPosition;

    for (int i = 0; i < numSamples; ++i, writePosition = writePosition + 1 == preCompLength ? 0 : writePosition + 1)
    {
        if (! logLowPass.isSettled())
            setCutCoefficients (false, std::exp (logLowPass.next()));

        if (! logHighPass.isSettled())
            setCutCoefficients (true, std::exp (logHighPass.next()));

        const auto thresholdDb = threshold.next();
        const auto slopeNow = slope.next();
        const auto kneeDb = knee.next();
        const auto makeupDb = makeup.next();

        // P6-COMP-1: the same dB value gives the same gain, so the pow runs only when it moves.
        if (makeupDb != makeupGainDb)
        {
            makeupGainDb = makeupDb;
            makeupGainCached = makeupDb == 0.0 ? 1.0 : std::pow (10.0, makeupDb / 20.0);
        }

        const auto makeupGain = makeupGainCached;
        const auto preview = previewAmount.next();
        const auto lowPassBlend = lowPassAmount.next();
        const auto highPassBlend = highPassAmount.next();

        if (! rms.isSettled())
            rmsCoefficient = timeCoefficient (rms.next(), internalRate);

        // Phase 3 Q2.5 parameters. Settled smoothers cost a comparison each.
        const auto upThresholdDb = upThreshold.next();
        const auto upSlopeNow = upSlope.next();
        const auto maxLiftDb = maxLift.next();
        const auto floorDb = upFloor.next();

        if (! drive.isSettled())
            driveGain = dbToGain (drive.next());

        // P6-COMP-S5: Follow GR adds drive by the reduction; at 0 the shared drive gain is used.
        const auto followNow = follow.next();
        const auto driveFor = [&] (double reductionDb)
        {
            return followNow > 0.0 && reductionDb > 0.0 ? dbToGain (std::min (maxFollowDriveDb, drive.getCurrent() + followNow * reductionDb))
                                                        : driveGain;
        };

        auto eqMoving = false;

        // P6-COMP-3: settled smoothers don't move, so the loop is skipped once all have landed.
        if (eqSmoothing)
        {
            for (auto& band : eqSmoothers)
            {
                band.logFrequency.next();
                band.gain.next();
                band.q.next();
                eqMoving = eqMoving || ! band.logFrequency.isSettled() || ! band.gain.isSettled() || ! band.q.isSettled();
            }

            eqSmoothing = eqMoving;
        }

        if (eqMoving)
        {
            // Coefficients every 16 samples while a band moves (§4.2), and once more when it lands.
            if (--eqCountdown <= 0)
            {
                updateEqCoefficients();
                eqCountdown = eqUpdateSamples;
            }

            eqNeedsUpdate = true;
        }
        else if (eqNeedsUpdate)
        {
            updateEqCoefficients();
            eqNeedsUpdate = false;
            eqCountdown = 0;
        }

        // Character switches Type or Position once it has faded out.
        if (activeCharacter != current.character || (current.character != characterOff && activeCharacterPost != current.characterPost))
            if (characterAmount.isSettled() && characterAmount.getCurrent() == 0.0)
                activateCharacter();

        const auto characterMix = characterAmount.next();
        const auto characterOn = activeCharacter != characterOff && characterMix != 0.0;

        if (midSide)
        {
            const auto left = (double) signal[0][i], right = (double) signal[1][i];
            signal[0][i] = (float) (0.5 * (left + right));
            signal[1][i] = (float) (0.5 * (left - right));
        }

        // Pre: a saturator before the compressor, so the detector hears it (Decision 1 A).
        if (characterOn && ! activeCharacterPost)
            for (int ch = 0; ch < 2; ++ch)
                signal[ch][i] = (float) channels[(size_t) ch].character.process ((double) signal[ch][i], driveFor (channels[(size_t) ch].lastReduction),
                                                                                 characterMix);

        auto mainLeft = current.feedback ? channels[0].previousOutput : (double) signal[0][i];
        auto mainRight = current.feedback ? channels[1].previousOutput : (double) signal[1][i];

        if (midSide)
        {
            // Back to left and right, so every Detector input keeps its meaning.
            const auto m = mainLeft, s = mainRight;
            mainLeft = m + s;
            mainRight = m - s;
        }
        const auto keyLeft = (double) key[0][i];
        const auto keyRight = (double) key[1][i];

        double detector[2];

        switch (current.detector)
        {
            case mainL:   detector[0] = detector[1] = mainLeft; break;
            case mainR:   detector[0] = detector[1] = mainRight; break;
            case sideLR:  detector[0] = keyLeft; detector[1] = keyRight; break;
            case sideL:   detector[0] = detector[1] = keyLeft; break;
            case sideR:   detector[0] = detector[1] = keyRight; break;
            case mid:     detector[0] = detector[1] = 0.5 * (mainLeft + mainRight); break;
            case side:    detector[0] = detector[1] = 0.5 * (mainLeft - mainRight); break;
            case hostSync: detector[0] = keyLeft; detector[1] = keyRight; break; // Phase 4 Wave 2
            case mainLR:
            default:      detector[0] = mainLeft; detector[1] = mainRight; break;
        }

        // The two-channel inputs are heard as mid and side in the M/S modes; a one-channel
        // input drives whichever channels the mode compresses.
        const auto pairIsMidSide = midSide && (current.detector == mainLR || current.detector == sideLR);

        if (pairIsMidSide)
        {
            const auto a = detector[0], b = detector[1];
            detector[0] = 0.5 * (a + b);
            detector[1] = 0.5 * (a - b);
        }

        // P6-CORE-8 (revision 1): a cut coming back from fully off starts from rest, as the EQ
        // bands do, rather than from a state left running unheard.
        if (revised)
        {
            if (highPassBlend == 0.0)
            {
                highPassResting = true;
            }
            else if (highPassResting)
            {
                for (auto& state : channels)
                {
                    state.detector.highPass.reset();
                    state.input.detector.highPass.reset();

                    for (auto& section : state.highPassExtra)
                        section.reset();

                    for (auto& section : state.input.highPassExtra)
                        section.reset();
                }

                highPassResting = false;
            }

            if (lowPassBlend == 0.0)
            {
                lowPassResting = true;
            }
            else if (lowPassResting)
            {
                for (auto& state : channels)
                {
                    state.detector.lowPass.reset();
                    state.input.detector.lowPass.reset();

                    for (auto& section : state.lowPassExtra)
                        section.reset();

                    for (auto& section : state.input.lowPassExtra)
                        section.reset();
                }

                lowPassResting = false;
            }
        }

        double level[2];
        double filtered[2];

        for (int ch = 0; ch < 2; ++ch)
        {
            auto& state = channels[(size_t) ch];

            // Phase 4 Wave 2: the virtual kick skips the detector's filters and EQ, which are for audio.
            if (current.detector == hostSync)
            {
                filtered[ch] = detector[ch];
            }
            else
            {
                filtered[ch] = revised ? filterCutsResting (state, detector[ch], highPassBlend, lowPassBlend)
                                       : filterCuts (state, detector[ch], highPassBlend, lowPassBlend);
                filtered[ch] = filterEq (state, filtered[ch]);
            }
            level[ch] = state.detector.levelDb (filtered[ch], std::min (rmsCoefficient, maxDetectorCoefficient));
        }

        const double ownLevel[2] { level[0], level[1] }; // P6-COMP-S4: each channel's before linking

        if (current.linkChannels)
        {
            const auto loudest = std::max (level[0], level[1]);

            level[0] += (loudest - level[0]) * current.linkAmount;
            level[1] += (loudest - level[1]) * current.linkAmount;
        }

        // P6-COMP-S1 (revision 2): the input's level, as the detector would read it without
        // feedback: the main signal after Character Pre, through its own cuts, EQ and RMS.
        double inputLevel[2] { -400.0, -400.0 };

        if (feedForwardTerm)
        {
            auto inLeft = (double) signal[0][i], inRight = (double) signal[1][i];

            if (midSide)
            {
                const auto m = inLeft, s = inRight;
                inLeft = m + s;
                inRight = m - s;
            }

            double in[2];

            switch (current.detector)
            {
                case mainL: in[0] = in[1] = inLeft; break;
                case mainR: in[0] = in[1] = inRight; break;
                case mid:   in[0] = in[1] = 0.5 * (inLeft + inRight); break;
                case side:  in[0] = in[1] = 0.5 * (inLeft - inRight); break;
                case mainLR:
                default:    in[0] = inLeft; in[1] = inRight; break;
            }

            if (pairIsMidSide)
            {
                const auto a = in[0], b = in[1];
                in[0] = 0.5 * (a + b);
                in[1] = 0.5 * (a - b);
            }

            for (int ch = 0; ch < 2; ++ch)
            {
                auto& path = channels[(size_t) ch].input;
                const auto f = filterEq (path, filterCutsResting (path, in[ch], highPassBlend, lowPassBlend));
                inputLevel[ch] = path.detector.levelDb (f, std::min (rmsCoefficient, maxDetectorCoefficient));
            }

            if (current.linkChannels)
            {
                const auto loudest = std::max (inputLevel[0], inputLevel[1]);

                inputLevel[0] += (loudest - inputLevel[0]) * current.linkAmount;
                inputLevel[1] += (loudest - inputLevel[1]) * current.linkAmount;
            }
        }

        lastLevel = std::max (level[0], level[1]);

        // Auto threshold: the detector signal's long-term level against the reference. With
        // feedback detection it reads the input, not the output, so the loop can't run away.
        if (current.autoThreshold)
        {
            const auto feedsBack = current.feedback && (current.detector < sideLR || current.detector > sideR);
            const auto a = feedsBack ? (double) signal[0][i] : filtered[0];
            const auto b = feedsBack ? (double) signal[1][i] : filtered[1];
            // Mid and side carry half the power of left and right: m^2 + s^2 = (l^2 + r^2) / 2.
            const auto power = (pairIsMidSide || (feedsBack && midSide) ? 1.0 : 0.5) * (a * a + b * b);

            gatePower += gateCoefficient * (power - gatePower);

            if (gatePower > autoGatePower && gatePower > autoRelativeGate * longTermPower)
                longTermPower += longTermCoefficient * (power - longTermPower);

            if (--autoCountdown <= 0)
            {
                const auto levelDb = 10.0 * std::log10 (std::max (longTermPower, 1.0e-30));
                autoOffset.setTarget (std::clamp (levelDb - autoReferenceDb, -maxAutoOffsetDb, maxAutoOffsetDb));
                autoCountdown = autoUpdateSamples;
            }
        }

        // Phase 4 Wave 1: Range's cap and the Listen to removed fade.
        const auto rangeDbNow = rangeOn ? rangeLimit.next() : 0.0;
        const auto removedNow = removedAmount.next();

        const auto offsetDb = autoOffset.next();
        const auto effectiveThreshold = offsetDb == 0.0 ? thresholdDb : thresholdDb + offsetDb;

        const auto readPosition = writePosition >= preCompDelay ? writePosition - preCompDelay
                                                                : writePosition + preCompLength - preCompDelay;

        double delayedAt[2] { 0.0, 0.0 }, unityAt[2] { 1.0, 1.0 }, outAt[2] { 0.0, 0.0 };

        for (int ch = 0; ch < 2; ++ch)
        {
            auto& state = channels[(size_t) ch];

            // Phase 4 Wave 2: M>S leaves the mid untouched and compresses the side from the mid's
            // level; S>M the other way round. Elsewhere each channel follows its own level.
            const auto passive = (mode == linkMidToSide && ch == 0) || (mode == linkSideToMid && ch == 1);
            const auto drivingIndex = mode == linkMidToSide ? 0 : mode == linkSideToMid ? 1 : ch;
            const auto drivingLevel = level[drivingIndex];
            const auto drivingInputLevel = inputLevel[drivingIndex]; // P6-COMP-S1

            // P6-COMP-S4 (revision 2, Auto release): the fast stage runs at Release x 10^-w, w
            // from the crest of the driving detector signal over its 300 ms mean, held at its
            // peak and falling towards 0 at Release's rate. w = 1 is today's Release / 10.
            const fancy::dsp::Ballistics* times = &ballistics;

            if (crestOn)
            {
                const auto x = filtered[drivingIndex];
                state.crestMeanSquare += crestCoefficient * (x * x - state.crestMeanSquare);

                const auto crestDb = ownLevel[drivingIndex] - fancy::dsp::DetectorFilter::toDb (state.crestMeanSquare);
                const auto w = std::clamp ((crestDb - crestFloorDb) / crestSpanDb, 0.0, 1.0);

                state.crestWeight = std::max (w, state.crestWeight * (1.0 - ballistics.release)); // as comp-model.py part 3

                if (std::abs (state.crestWeight - state.crestWeightUsed) > 1.0e-3)
                {
                    state.crestTimes = ballistics;
                    state.crestTimes.fastRelease = timeCoefficient (current.releaseMs * std::pow (10.0, -state.crestWeight), internalRate);
                    state.crestWeightUsed = state.crestWeight;
                }

                times = &state.crestTimes;
            }

            double reduction;

            if (passive)
            {
                reduction = 0.0;
            }
            else if (current.classic && ! current.optical)
            {
                // The smoothed level feeds the gain computer. Levels are measured from the
                // bottom of the knee, because smoothing in dB from silence would add a long
                // delay before the level even reached the threshold.
                const auto kneeFloorDb = effectiveThreshold - kneeDb;
                const auto smoothed = state.follower.follow (*times, std::max (drivingLevel, kneeFloorDb) - kneeFloorDb) + kneeFloorDb;

                reduction = computeReduction (smoothed, effectiveThreshold, slopeNow, kneeDb, current.weirdKnee);

                // P6-COMP-S1: the input's level smoothed by its own follower, at the slope squared.
                if (feedForwardTerm)
                {
                    const auto smoothedInput = state.input.follower.follow (*times, std::max (drivingInputLevel, kneeFloorDb) - kneeFloorDb) + kneeFloorDb;
                    reduction += computeReduction (smoothedInput, effectiveThreshold, slopeNow * slopeNow, kneeDb, current.weirdKnee);
                }

                if (rangeOn)
                    reduction = std::min (reduction, rangeDbNow);
            }
            else
            {
                auto target = computeReduction (drivingLevel, effectiveThreshold, slopeNow, kneeDb, current.weirdKnee);

                // P6-COMP-S1: plus the input's reduction at the slope squared, so the loop settles
                // at the ratio shown. Range caps the sum.
                if (feedForwardTerm)
                    target += computeReduction (drivingInputLevel, effectiveThreshold, slopeNow * slopeNow, kneeDb, current.weirdKnee);

                if (rangeOn)
                    target = std::min (target, rangeDbNow);

                if (current.optical)
                {
                    // Phase 4 Wave 2: Optical's own attack, two-stage release and memory.
                    auto& optical = state.optical;
                    optical.attackSamples = opticalTimes.attackSamples;
                    optical.releaseSamples = opticalTimes.releaseSamples;
                    optical.fastRelease = opticalTimes.fastRelease;
                    optical.charge = opticalTimes.charge;
                    optical.drain = opticalTimes.drain;
                    optical.hold = opticalTimes.hold;
                    reduction = optical.follow (target);

                    // So switching Optical off carries on from here, without a jump.
                    state.follower.envelope = reduction;
                }
                else
                {
                    reduction = state.follower.follow (*times, target);

                    // And switching it on (only Optical's own state; the output is untouched).
                    state.optical.fast = state.optical.slow = 0.5 * reduction;
                }
            }

            peakReduction[ch] = std::max (peakReduction[ch], reduction);
            state.lastReduction = reduction; // P6-COMP-S5: Character Pre reads it next sample

            // Upward: its own follower on the same ballistics, as in MultiComp. Classic's
            // smoothed level starts at the knee, so the lift always reads the level itself.
            auto lift = 0.0;

            if (! passive && (current.upward || state.upFollower.envelope != 0.0))
            {
                auto liftTarget = 0.0;

                if (current.upward && feedForwardTerm)
                    liftTarget = blendedLift (drivingLevel, drivingInputLevel, effectiveThreshold, upThresholdDb + offsetDb, upSlopeNow, maxLiftDb, floorDb);
                else if (current.upward)
                    liftTarget = fancy::dsp::upward::liftFor (
                        drivingLevel, effectiveThreshold,
                        { upThresholdDb + offsetDb, fancy::dsp::upward::ratioFromSlope (upSlopeNow), maxLiftDb, floorDb });

                lift = state.upFollower.follow (upBallistics, liftTarget);

                if (! current.upward && lift < 1.0e-6)
                    lift = state.upFollower.envelope = 0.0;
            }

            peakLift = std::max (peakLift, lift);

            state.preCompDelay[(size_t) writePosition] = signal[ch][i];
            const auto delayed = (double) state.preCompDelay[(size_t) readPosition];

            // P6-COMP-1: pow (10, -0 / 20) is exactly 1, and 0 dB is most samples below threshold.
            const auto reductionGain = reduction == 0.0 ? 1.0 : std::pow (10.0, -reduction / 20.0);
            const auto unityGain = lift == 0.0 ? reductionGain : std::pow (10.0, (lift - reduction) / 20.0);
            // The channel M>S or S>M leaves alone gets no reduction or lift (its unityGain is 1),
            // but make-up and Character as the other does (user, 23 November 2026).
            const auto gain = unityGain * makeupGain;
            auto compressed = delayed * gain;

            if (characterOn && activeCharacterPost)
                compressed = state.character.process (compressed, driveFor (reduction), characterMix);

            // P6-COMP-5 (revision 1): feedback detection hears the output before make-up and
            // Character Post, so neither moves where the compression starts.
            state.previousOutput = revised ? delayed * unityGain : compressed;

            auto out = compressed + (filtered[ch] - compressed) * preview;

            // Listen to removed: what the downward compression took off, before make-up, lift
            // and Character (Decision 2 A).
            if (removedNow != 0.0)
                out += (delayed * (1.0 - reductionGain) - out) * removedNow;

            signal[ch][i] = (float) out;

            // The history: the delayed input against it after the gain, before make-up.
            if (! midSide)
            {
                historyIn = std::max (historyIn, std::abs (delayed));
                historyOut = std::max (historyOut, std::abs (delayed * unityGain));
            }

            historyReduction[ch] = reduction;
            delayedAt[ch] = delayed;
            unityAt[ch] = unityGain;
            outAt[ch] = out;
        }

        // Phase 4 Wave 2: mid and side back to left and right, and the history in left and right.
        if (midSide)
        {
            signal[0][i] = (float) (outAt[0] + outAt[1]);
            signal[1][i] = (float) (outAt[0] - outAt[1]);

            const auto inMid = delayedAt[0], inSide = delayedAt[1];
            const auto outMid = delayedAt[0] * unityAt[0], outSide = delayedAt[1] * unityAt[1];
            historyIn = std::max (std::abs (inMid + inSide), std::abs (inMid - inSide));
            historyOut = std::max (std::abs (outMid + outSide), std::abs (outMid - outSide));
        }

        history.add ((float) historyIn, (float) historyOut, (float) historyReduction[0], (float) historyReduction[1], (float) effectiveThreshold);
        historyIn = historyOut = 0.0;

        if (history.columnDue())
            history.finishColumn (markFor ((double) chunkOffset + (double) i / (double) factor));
    }

    preCompPosition = (preCompPosition + numSamples) % preCompLength;

    autoOffsetDisplay.store ((float) autoOffset.getCurrent(), std::memory_order_relaxed);
    levelDisplay.store ((float) std::max (lastLevel, -200.0), std::memory_order_relaxed);
    liftDisplay.store ((float) peakLift, std::memory_order_relaxed);

    for (int ch = 0; ch < 2; ++ch)
    {
        auto& peak = gainReduction[(size_t) ch];
        auto stored = peak.load (std::memory_order_relaxed);
        const auto newPeak = (float) peakReduction[ch];

        while (newPeak > stored && ! peak.compare_exchange_weak (stored, newPeak, std::memory_order_relaxed))
        {
        }
    }
}

void CompDsp::process (float* const* main, int numMain, const float* const* sidechain, int numSidechain, int numSamples)
{
    // Phase 4 Wave 2: Host sync's grid follows the host from this block's start.
    trigger.setPosition ({ transport.bpm > 0.0, transport.playing, transport.ppq, transport.bpm > 0.0 ? transport.bpm : 120.0 });

    for (int done = 0; done < numSamples;)
    {
        const auto chunk = std::min (numSamples - done, maxChunk);
        processChunk (main, numMain, sidechain, numSidechain, done, chunk);
        done += chunk;
    }
}

void CompDsp::processChunk (float* const* main, int numMain, const float* const* sidechain, int numSidechain, int offset, int numSamples)
{
    updateConfig (numSamples);
    chunkOffset = offset;

    const auto dryDelayLength = activeLatency - (activeConfig.limiter ? limiter.getLatencySamples() : 0);

    // P6-COMP-2: the dry delay's positions wrap by comparison, not %.
    auto writePosition = dryPosition;

    for (int i = 0; i < numSamples; ++i, writePosition = writePosition + 1 == dryLength ? 0 : writePosition + 1)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto mainChannel = std::min (ch, numMain - 1);
            const auto in = sanitise (main[mainChannel][offset + i]);

            channels[(size_t) ch].dryDelay[(size_t) writePosition] = (float) in;
            mainBuffer.setSample (ch, i, (float) in);

            const auto keySample = numSidechain > 0 ? sanitise (sidechain[std::min (ch, numSidechain - 1)][offset + i]) : 0.0;
            keyBuffer.setSample (ch, i, (float) keySample);
        }
    }

    // Phase 4 Wave 2: with Host sync the detector hears the virtual kick in the key's place.
    if (current.detector == hostSync)
    {
        trigger.process (keyBuffer.getWritePointer (0), numSamples);
        keyBuffer.copyFrom (1, 0, keyBuffer, 0, 0, numSamples);
    }

    auto mainBlock = juce::dsp::AudioBlock<float> (mainBuffer).getSubBlock (0, (size_t) numSamples);
    auto keyBlock = juce::dsp::AudioBlock<float> (keyBuffer).getSubBlock (0, (size_t) numSamples);

    if (auto* oversampler = oversamplerFor (activeConfig, false))
    {
        const juce::dsp::AudioBlock<const float> constMain (mainBlock), constKey (keyBlock);

        auto upMain = oversampler->processSamplesUp (constMain);

        float* signal[] { upMain.getChannelPointer (0), upMain.getChannelPointer (1) };
        const float* key[] { signal[0], signal[1] };

        if (current.detector == sideLR || current.detector == sideL || current.detector == sideR || current.detector == hostSync)
        {
            auto upKey = oversamplerFor (activeConfig, true)->processSamplesUp (constKey);

            key[0] = upKey.getChannelPointer (0);
            key[1] = upKey.getChannelPointer (1);
        }

        compress (signal, key, (int) upMain.getNumSamples());

        oversampler->processSamplesDown (mainBlock);
    }
    else
    {
        float* signal[] { mainBuffer.getWritePointer (0), mainBuffer.getWritePointer (1) };
        const float* key[] { keyBuffer.getReadPointer (0), keyBuffer.getReadPointer (1) };

        compress (signal, key, numSamples);
    }

    // dryDelayLength never exceeds dryLength, so this is the old
    // (dryPosition + i + dryLength - dryDelayLength) % dryLength to the integer.
    auto readPosition = dryPosition >= dryDelayLength ? dryPosition - dryDelayLength : dryPosition + dryLength - dryDelayLength;

    for (int i = 0; i < numSamples; ++i, readPosition = readPosition + 1 == dryLength ? 0 : readPosition + 1)
    {
        const auto wetGain = wet.next();
        const auto dryGain = dry.next();
        const auto outputGain = output.next();
        const auto bypassAmount = bypass.next();
        const auto limit = limiterAmount.next();
        const auto fade = switchGain.next();
        const auto removedBlend = removedMix.next();

        double out[2];

        for (int ch = 0; ch < 2; ++ch)
        {
            const auto delayedDry = (double) channels[(size_t) ch].dryDelay[(size_t) readPosition];
            auto mixed = ((double) mainBuffer.getSample (ch, i) * wetGain + delayedDry * dryGain) * outputGain;

            // Listen to removed plays the removed part alone: Wet, Dry and Output don't apply.
            if (removedBlend != 0.0)
                mixed += ((double) mainBuffer.getSample (ch, i) - mixed) * removedBlend;

            out[ch] = bypassAmount >= 1.0 ? delayedDry : mixed + (delayedDry - mixed) * bypassAmount;
        }

        if (activeConfig.limiter)
            limiter.process (out[0], out[1], limit);

        for (int ch = 0; ch < numMain; ++ch)
            main[ch][offset + i] = (float) (out[ch] * fade);
    }

    dryPosition = (dryPosition + numSamples) % dryLength;
}

// The history's beat and bar marks: the host position at a column's end, against the last.
std::uint8_t CompDsp::markFor (double blockSample) noexcept
{
    if (! transport.playing || transport.bpm <= 0.0 || transport.denominator <= 0 || transport.numerator <= 0)
    {
        haveLastBeat = false;
        return fancy::dsp::LevelColumn::none;
    }

    const auto ppq = transport.ppq + blockSample / sampleRate * transport.bpm / 60.0;
    const auto beatLength = 4.0 / (double) transport.denominator;
    const auto beat = (std::int64_t) std::floor ((ppq - transport.barStartPpq) / beatLength + 1.0e-9);

    if (! haveLastBeat || beat == lastBeat)
    {
        haveLastBeat = true;
        lastBeat = beat;
        return fancy::dsp::LevelColumn::none;
    }

    lastBeat = beat;
    const auto inBar = ((beat % transport.numerator) + transport.numerator) % transport.numerator;
    return inBar == 0 ? fancy::dsp::LevelColumn::bar : fancy::dsp::LevelColumn::beat;
}
