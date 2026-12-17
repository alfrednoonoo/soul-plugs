#include "EqDsp.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

// P6-EQ-3: a Stereo band's two channels in one register. The suite builds without FMA contraction
// (MSVC's default, clang's -ffp-contract=off), so each lane rounds exactly as the scalar code does.
#if defined(_M_X64) || defined(_M_AMD64) || defined(__SSE2__)
 #include <emmintrin.h>
 #define FANCY_EQ_PAIRS 1
#elif defined(__aarch64__) || defined(_M_ARM64)
 #include <arm_neon.h>
 #define FANCY_EQ_PAIRS 1
#else
 #define FANCY_EQ_PAIRS 0
#endif

namespace
{
constexpr int maxChunk = 512;
constexpr double parameterSmoothingMs = 20.0;
constexpr double mixFadeMs = 10.0;
constexpr double switchFadeMs = 2.0;
constexpr double configDebounceSeconds = 0.05;
constexpr double switchSettleSeconds = 0.02;

// Dynamic bands (Phase 2.1 D).
constexpr double levelWindowSeconds = 0.005;
constexpr double kneeDb = 6.0;

// The gain computer runs every 8 host samples, counted from the start of playback so the result
// doesn't depend on block sizes. The level is already smoothed over 5 ms, and a band redesigns
// every 16 samples, so this loses nothing.
constexpr int controlInterval = 8;

// A moving band skips a redesign when its change has moved less than this.
constexpr double redesignStepDb = 0.01;

// Phase 4 Wave 1 (docs/eq.md).
constexpr double autoTrimMs = 200.0;
constexpr double soloFadeMs = 10.0;
constexpr int autoGainPoints = 96;

// Phase 4 Wave 2, Character (docs/eq.md): Sature's soft curve as f(d x) / d, slope 1 at zero.
// Subtle is symmetric at -9 dB of drive; Warm is asymmetric (negative limit 4, so the 2nd
// harmonic leads) at -3 dB, with a 5 Hz DC blocker after it. Set from
// docs/research/eq-character-model.py.
constexpr double subtleDrive = 0.35481338923357547;  // -9 dB
constexpr double warmDrive = 0.70794578438413791;    // -3 dB
constexpr double warmNegativeLimit = 4.0;
constexpr double dcBlockerHz = 5.0;
constexpr double characterFadeMs = 10.0;

// EQ-S3: BS.1770-4's K-weighting at a frequency, as power: its shelf (+4 dB from about 1.7 kHz)
// and its high pass (38 Hz), each a bilinear biquad from the standard's analog values at the rate.
double kWeightingPower (double hz, double rate) noexcept
{
    const auto biquadPower = [hz, rate] (double b0, double b1, double b2, double a1, double a2)
    {
        const auto w = 2.0 * std::numbers::pi * hz / rate;
        const auto c1 = std::cos (w), s1 = std::sin (w), c2 = std::cos (2.0 * w), s2 = std::sin (2.0 * w);
        const auto nRe = b0 + b1 * c1 + b2 * c2, nIm = -(b1 * s1 + b2 * s2);
        const auto dRe = 1.0 + a1 * c1 + a2 * c2, dIm = -(a1 * s1 + a2 * s2);
        return (nRe * nRe + nIm * nIm) / (dRe * dRe + dIm * dIm);
    };

    // The shelf: f0 1681.97 Hz, gain 4.00 dB, Q 0.7072.
    auto k = std::tan (std::numbers::pi * 1681.974450955533 / rate);
    const auto vh = std::pow (10.0, 3.999843853973347 / 20.0);
    const auto vb = std::pow (vh, 0.4996667741545416);
    auto q = 0.7071752369554196;
    auto a0 = 1.0 + k / q + k * k;
    const auto shelf = biquadPower ((vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                                    2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0);

    // The high pass: f0 38.14 Hz, Q 0.5003.
    k = std::tan (std::numbers::pi * 38.13547087602444 / rate);
    q = 0.5003270373238773;
    a0 = 1.0 + k / q + k * k;
    const auto highPass = biquadPower (1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0);

    return shelf * highPass;
}

fancy::dsp::saturation::Curve characterCurve (bool warm) noexcept
{
    fancy::dsp::saturation::Curve curve;
    curve.soft = 1.0;
    curve.negativeLimit = warm ? warmNegativeLimit : 1.0;
    curve.tape = 0.0;
    return curve;
}

const fancy::dsp::saturation::Curve subtleCurve = characterCurve (false);
const fancy::dsp::saturation::Curve warmCurve = characterCurve (true);

// How far the level is past Threshold, with a soft knee: 0 below Threshold - 3 dB.
double distancePast (double distanceDb) noexcept
{
    constexpr auto half = kneeDb * 0.5;

    if (distanceDb <= -half)
        return 0.0;

    if (distanceDb < half)
        return (distanceDb + half) * (distanceDb + half) / (2.0 * kneeDb);

    return distanceDb;
}
} // namespace

void EqDsp::prepare (double newSampleRate, int numChannels)
{
    sampleRate = newSampleRate;
    busChannels.store (std::clamp (numChannels, 1, (int) maxChannels));

    // EQ-S3: an 8192-point Hann frame every 4096 samples at 44.1 and 48 kHz (a bin every 5.9 Hz),
    // doubling with the rate. Each point reads the bins within 1/12 octave of it, or of one bin.
    {
        auto factor = 1;

        while (newSampleRate / 48000.0 >= 1.5 * (double) factor)
            factor *= 2;

        const auto length = 8192 * factor;
        auto order = 0;

        while ((1 << order) < length)
            ++order;

        spectrumFft.prepare (order);
        spectrumHop = length / 2;

        for (auto& ring : spectrumRing)
            ring.assign ((size_t) length, 0.0f);

        spectrumWindow.resize ((size_t) length);

        for (int n = 0; n < length; ++n)
            spectrumWindow[(size_t) n] = (float) (0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * (double) n / (double) length));

        spectrumFrame.assign ((size_t) length, 0.0f);
        spectrumBins.assign ((size_t) length / 2 + 1, {});
        spectrumPower.assign ((size_t) length / 2 + 1, 0.0);

        const auto binHz = newSampleRate / (double) length;

        for (int point = 0; point < adaptivePoints; ++point)
        {
            const auto hz = 20.0 * std::pow (1000.0, ((double) point + 0.5) / (double) autoGainPoints);
            const auto reach = std::max (hz * (std::exp2 (1.0 / 12.0) - 1.0), binHz);
            pointHz[(size_t) point] = hz;
            autoWeights[(size_t) point] = kWeightingPower (hz, newSampleRate);
            pointFirst[(size_t) point] = std::max (1, (int) std::ceil ((hz - reach) / binHz));
            pointLast[(size_t) point] = std::min (length / 2, (int) std::floor ((hz + reach) / binHz));
        }
    }

    for (int stages = 1; stages <= numOversamplers; ++stages)
    {
        auto oversampler = std::make_unique<Oversampler> (2);
        oversampler->setUsingIntegerLatency (true);

        for (int stage = 0; stage < stages; ++stage)
        {
            const auto transition = stage == 0 ? 0.06f : 0.12f;
            const auto stopband = -100.0f + 10.0f * (float) stage;

            oversampler->addOversamplingStage (Oversampler::filterHalfBandPolyphaseIIR, transition, stopband, transition, stopband);
        }

        oversampler->initProcessing ((size_t) maxChunk);

        oversamplerLatencies[(size_t) (stages - 1)] = juce::roundToInt (oversampler->getLatencyInSamples());
        oversamplers[(size_t) (stages - 1)] = std::move (oversampler);
    }

    linear.prepare (sampleRate);
    linear2.prepare (sampleRate);

    // Phase 4 Wave 3: the spectral stage adds its latency to any oversampling.
    spectral.prepare (sampleRate);
    detectorDelayLength = spectral.getLatency() + maxChunk + 1;

    for (auto& delay : detectorDelay)
        delay.assign ((size_t) detectorDelayLength, 0.0f);

    const auto maxLatency = std::max ({ linear.getMaxLatencySamples(), linear2.getMaxLatencySamples(), oversamplerLatencies[0] + spectral.getLatency(),
                                        oversamplerLatencies[1] + spectral.getLatency() });

    dryLength = maxLatency + maxChunk + 1;

    for (auto& delay : dryDelay)
        delay.assign ((size_t) dryLength, 0.0f);

    dryBuffer.setSize (maxChannels, maxChunk);
    oversamplingBuffer.setSize (maxChannels, maxChunk);

    levelCoefficient = std::exp (-1.0 / (levelWindowSeconds * sampleRate));

    for (auto& detector : detectors)
        detector.designed = false;

    gain.setTime (parameterSmoothingMs, sampleRate);
    output.setTime (parameterSmoothingMs, sampleRate);
    bypass.setTime (10.0, sampleRate);
    switchGain.setTime (switchFadeMs, sampleRate);
    autoTrim.setTime (autoTrimMs, sampleRate);
    soloMix.setTime (soloFadeMs, sampleRate);
    autoTrim.snapTo (1.0);
    soloMix.snapTo (0.0);
    autoValid = false;
    resetLearned();
    soloDesignedBand = -1;

    designedLength = -1;

    reset();
}

void EqDsp::reset()
{
    for (auto& band : bands)
        band.state = {};

    for (size_t b = 0; b < detectors.size(); ++b)
    {
        auto& detector = detectors[b];
        detector.state = {};
        detector.meanSquare = {};
        detector.change = 0.0;
        detector.holdLeft = 0;
        liveChange[b].store (0.0f, std::memory_order_relaxed);
    }

    detectorClock = 0;
    characterStates = {};

    for (auto& oversampler : oversamplers)
        if (oversampler != nullptr)
            oversampler->reset();

    linear.clear();
    linear2.clear();

    for (auto& delay : dryDelay)
        std::fill (delay.begin(), delay.end(), 0.0f);

    dryPosition = 0;

    spectral.reset();

    for (auto& delay : detectorDelay)
        std::fill (delay.begin(), delay.end(), 0.0f);

    detectorDelayPosition = 0;
}

EqDsp::Config EqDsp::configFor (const Targets& targets) const noexcept
{
    Config config;
    config.linearPhase = targets.linearPhase;
    config.firLength = targets.firLength;
    config.oversampling = targets.linearPhase ? 0 : targets.oversampling;

    // Phase 6 step 4: revision 1's Linear phase is LinearPhase2, switched as any other change.
    config.newLinear = targets.linearPhase && (targets.dspRevision >= 1 || targets.firLength >= firstNewLength);

    // Phase 4 Wave 3: the stage runs, and its latency counts, only while a band is spectral.
    for (size_t b = 0; b < (size_t) eq::maxBands && ! targets.linearPhase; ++b)
        config.spectral = config.spectral || (targets.dynamics[b].on && targets.dynamics[b].spectral && targets.bands[b].on
                                              && eq::supportsDynamics (targets.bands[b].type));

    return config;
}

int EqDsp::latencyOf (const Config& config) const noexcept
{
    if (config.linearPhase)
        return config.newLinear ? linear2.getLatencySamples (config.firLength) : linear.getLatencySamples (config.firLength);

    return (config.oversampling > 0 ? oversamplerLatencies[(size_t) (config.oversampling - 1)] : 0)
         + (config.spectral ? spectral.getLatency() : 0);
}

void EqDsp::setCoefficients (Band& band, const eq::BandSpec& spec, bool ramp) noexcept
{
    const auto filter = eq::design (spec, processRate);

    band.numSections = filter.numSections;
    band.moving = ramp;

    for (int s = 0; s < filter.numSections; ++s)
    {
        const auto& section = filter.sections[(size_t) s];
        auto& c = band.coefficients[(size_t) s];
        auto& d = band.increments[(size_t) s];

        if (ramp)
        {
            const auto scale = 1.0 / (double) stepLength;

            d = { (section.b0 - c.b0) * scale, (section.b1 - c.b1) * scale, (section.b2 - c.b2) * scale,
                  (section.a1 - c.a1) * scale, (section.a2 - c.a2) * scale };
        }
        else
        {
            c = { section.b0, section.b1, section.b2, section.a1, section.a2 };
        }
    }
}

void EqDsp::snapBand (Band& band, const eq::BandSpec& spec) noexcept
{
    band.active = spec;
    band.logFrequency.snapTo (std::log (spec.frequencyHz));
    band.gainDb.snapTo (spec.gainDb);
    band.q.snapTo (std::log (spec.q));
    band.state = {};
    band.appliedChange = 0.0;

    setCoefficients (band, spec, false);
}

bool EqDsp::isDynamic (int band) const noexcept
{
    const auto& spec = current.bands[(size_t) band];
    return current.dynamics[(size_t) band].on && spec.on && eq::supportsDynamics (spec.type) && ! activeConfig.linearPhase;
}

eq::BandSpec EqDsp::effectiveSpec (const eq::BandSpec& spec, bool dynamic) noexcept
{
    // A dynamic notch is a bell whose only gain is the change: it passes until it acts.
    if (! dynamic || spec.type != eq::BandType::notch)
        return spec;

    auto bell = spec;
    bell.type = eq::BandType::band;
    bell.gainDb = 0.0;
    return bell;
}

void EqDsp::runDetectors (const float* const* main, int numMain, const float* const* sidechain, int numSidechain, int numSamples) noexcept
{
    chunkLength = numSamples;

    for (int b = 0; b < eq::maxBands; ++b)
    {
        auto& detector = detectors[(size_t) b];
        auto& changes = chunkChange[(size_t) b];

        // Phase 4 Wave 3: a spectral band's dynamics are the spectral stage's; its filter here
        // keeps its static settings.
        const auto dynamic = isDynamic (b) && ! current.dynamics[(size_t) b].spectral;

        // A band that isn't dynamic, and has let go, does nothing here. Its changes are all 0,
        // which changeAt() gives without the array being filled (P6-EQ-11).
        if (! dynamic && detector.change == 0.0)
        {
            changeIsZero[(size_t) b] = true;
            continue;
        }

        changeIsZero[(size_t) b] = false;

        const auto& spec = current.bands[(size_t) b];
        const auto& settings = current.dynamics[(size_t) b];

        // What the band hears: a band pass for a bell or notch, a low or high pass for a shelf.
        eq::BandSpec shape;
        shape.on = true;
        shape.frequencyHz = spec.frequencyHz;
        shape.order = 2;

        switch (spec.type)
        {
            case eq::BandType::lowShelf:  shape.type = eq::BandType::lowPass;  shape.q = eq::butterworthQ; break;
            case eq::BandType::highShelf:
            case eq::BandType::tilt:      shape.type = eq::BandType::highPass; shape.q = eq::butterworthQ; break;
            default:                      shape.type = eq::BandType::bandPass; shape.q = spec.q; break;
        }

        if (! detector.designed || ! (shape == detector.shape))
        {
            detector.filter = eq::design (shape, sampleRate);
            detector.shape = shape;

            // A band pass is used twice, 4th order: at Q 1, a tone two octaves away is then
            // about 24 dB down rather than 12, so it doesn't move the band.
            if (shape.type == eq::BandType::bandPass && detector.filter.numSections == 1)
            {
                detector.filter.sections[1] = detector.filter.sections[0];
                detector.filter.numSections = 2;
            }
            detector.designed = true;
        }

        const auto useSidechain = settings.sidechain && numSidechain > 0;
        const auto* const* source = useSidechain ? sidechain : main;
        const auto numSource = std::min (useSidechain ? numSidechain : numMain, (int) maxChannels);

        // Phase 3 Q2.4: a band hears its own channel. Stereo keeps the larger of L and R; a mono
        // source feeds every channel.
        const auto channel = numSource < 2 ? eq::Channel::stereo : spec.channel;

        if (channel != detector.channel)
        {
            detector.channel = channel;
            detector.state = {};
            detector.meanSquare = {};
        }

        const auto numHeard = (channel == eq::Channel::stereo) ? numSource : 1;

        const auto attack = std::exp (-(double) controlInterval / (std::max (0.01, settings.attackMs) * 0.001 * sampleRate));
        const auto release = std::exp (-(double) controlInterval / (std::max (0.01, settings.releaseMs) * 0.001 * sampleRate));
        const auto notch = spec.type == eq::BandType::notch;

        // EQ-S2 (revision 2): the change holds for half the period of the detector's lower -3 dB
        // edge before it may release, as MultiComp's bands do (MULTICOMP-S1), so it doesn't follow
        // a bass note's waveform. The edge: Freq/2 for a low shelf, Freq for a high shelf or Tilt,
        // and the band pass's lower edge otherwise. In control steps of 8 samples.
        const auto holding = current.dspRevision >= 2;
        auto holdSteps = 0;

        if (holding)
        {
            const auto q = std::max (0.01, spec.q);
            const auto edgeHz = spec.type == eq::BandType::lowShelf ? 0.5 * spec.frequencyHz
                              : (spec.type == eq::BandType::highShelf || spec.type == eq::BandType::tilt)
                                    ? spec.frequencyHz
                                    : spec.frequencyHz * (std::sqrt (1.0 + 1.0 / (4.0 * q * q)) - 1.0 / (2.0 * q));
            holdSteps = (int) std::lround (0.5 / std::max (1.0, edgeHz) * sampleRate / (double) controlInterval);
        }

        for (int i = 0; i < numSamples; ++i)
        {
            auto loudest = 0.0;

            for (int ch = 0; ch < numHeard; ++ch)
            {
                auto x = (double) source[ch][i];

                switch (channel)
                {
                    case eq::Channel::right: x = (double) source[1][i]; break;
                    case eq::Channel::mid:   x = 0.5 * ((double) source[0][i] + (double) source[1][i]); break;
                    case eq::Channel::side:  x = 0.5 * ((double) source[0][i] - (double) source[1][i]); break;
                    default: break;
                }

                for (int s = 0; s < detector.filter.numSections; ++s)
                {
                    const auto& c = detector.filter.sections[(size_t) s];
                    auto& z = detector.state[(size_t) ch][(size_t) s];
                    const auto y = c.b0 * x + z[0];
                    z[0] = c.b1 * x - c.a1 * y + z[1];
                    z[1] = c.b2 * x - c.a2 * y;
                    x = y;
                }

                auto& meanSquare = detector.meanSquare[(size_t) ch];
                meanSquare = x * x + levelCoefficient * (meanSquare - x * x);
                loudest = std::max (loudest, meanSquare);
            }

            auto& change = detector.change;

            if (((detectorClock + i) & (controlInterval - 1)) != 0)
            {
                changes[(size_t) i] = change;
                continue;
            }

            auto target = 0.0;

            if (dynamic)
            {
                const auto levelDb = 10.0 * std::log10 (loudest + 1.0e-30);
                const auto distance = settings.below ? settings.thresholdDb - levelDb : levelDb - settings.thresholdDb;
                target = settings.rangeDb * std::min (1.0, distancePast (distance) / std::max (0.1, settings.reachDb));

                if (notch)
                    target = std::min (0.0, target);
            }

            if (holding)
            {
                // The hold restarts whenever the target reaches the change: with >=, a target held
                // at the full Range keeps it.
                if (std::abs (target) >= std::abs (change))
                {
                    detector.holdLeft = holdSteps;
                }
                else if (detector.holdLeft > 0)
                {
                    --detector.holdLeft;
                    changes[(size_t) i] = change;
                    continue;
                }
            }

            const auto coefficient = std::abs (target) > std::abs (change) ? attack : release;
            change = target + coefficient * (change - target);

            // Letting go ends exactly at 0, so a quiet band is exactly its static self.
            if (target == 0.0 && std::abs (change) < 1.0e-6)
                change = 0.0;

            changes[(size_t) i] = change;
        }

        for (auto& channelState : detector.state)
            for (auto& z : channelState)
                for (auto& value : z)
                    if (! std::isfinite (value))
                        value = 0.0;
    }

    for (int b = 0; b < eq::maxBands; ++b)
        liveChange[(size_t) b].store ((float) (activeConfig.spectral && current.dynamics[(size_t) b].spectral ? spectral.getDeepest (b)
                                                                                                              : detectors[(size_t) b].change),
                                      std::memory_order_relaxed);

    detectorClock = (detectorClock + numSamples) & (controlInterval - 1);
}

void EqDsp::applyConfig (const Config& config)
{
    activeConfig = config;
    activeLatency.store (latencyOf (config), std::memory_order_relaxed);

    processRate = sampleRate * (double) (1 << config.oversampling);

    const auto stepRate = processRate / (double) stepLength;

    for (int b = 0; b < eq::maxBands; ++b)
    {
        auto& band = bands[(size_t) b];

        band.logFrequency.setTime (parameterSmoothingMs, stepRate);
        band.gainDb.setTime (parameterSmoothingMs, stepRate);
        band.q.setTime (parameterSmoothingMs, stepRate);
        band.mixStep = 1.0 / std::max (1.0, mixFadeMs * 0.001 * processRate);

        const auto& spec = current.bands[(size_t) b];
        snapBand (band, spec);
        band.mix = band.mixTarget = spec.on ? 1.0 : 0.0;
    }

    stepPosition = 0;

    characterFadeStep = 1.0 / std::max (1.0, characterFadeMs * 0.001 * processRate);
    dcCoefficient = std::exp (-2.0 * std::numbers::pi * dcBlockerHz / processRate);
    characterStates = {};

    for (auto& oversampler : oversamplers)
        oversampler->reset();

    if (config.linearPhase)
    {
        if (config.newLinear)
            linear2.setLength (config.firLength);
        else
            linear.setLength (config.firLength);

        designRequested.store (true);
    }

    for (auto& delay : dryDelay)
        std::fill (delay.begin(), delay.end(), 0.0f);

    dryPosition = 0;

    // Phase 4 Wave 3: the stage starts from silence, as the delays do.
    spectral.reset();

    for (auto& delay : detectorDelay)
        std::fill (delay.begin(), delay.end(), 0.0f);

    detectorDelayPosition = 0;
}

void EqDsp::snapToTargets (const Targets& targets)
{
    current = targets;

    wantedConfig = configFor (targets);
    wantedStableSamples = 0;
    holdSamples = 0;

    applyConfig (wantedConfig);

    updateLinearDesign (targets);

    gain.snapTo (targets.gain);
    output.snapTo (targets.outputGain);

    autoValid = false;

    if (targets.autoGain)
        updateAutoGain();

    autoTrim.snapTo (targets.autoGain ? std::pow (10.0, (double) autoGainDb.load() / 20.0) : 1.0);
    soloMix.snapTo (targets.soloBand >= 0 ? 1.0 : 0.0);
    characterFrom = characterTo = std::clamp (targets.character, (int) characterClean, (int) characterWarm);
    characterFade = 1.0;
    bypass.snapTo (targets.bypass ? 1.0 : 0.0);
    switchGain.snapTo (1.0);
}

bool EqDsp::isDesignPending (const Targets& targets) noexcept
{
    const juce::SpinLock::ScopedLockType lock (designLock);

    return targets.linearPhase
        && (designRequested.load() || designedLength != targets.firLength || designedBands != targets.bands);
}

void EqDsp::updateLinearDesign (const Targets& targets) noexcept
{
    const juce::SpinLock::ScopedLockType lock (designLock);

    if (! targets.linearPhase)
    {
        designedLength = -1;
        return;
    }

    const auto requested = designRequested.exchange (false);

    if (! requested && designedLength == targets.firLength && designedBands == targets.bands)
        return;

    // The engine the wanted settings' revision selects; a change of revision forces a design.
    // EQ-6: the two long lengths are LinearPhase2's at any revision; revision 2 windows with Hann.
    const auto newLinear = targets.dspRevision >= 1 || targets.firLength >= firstNewLength;

    if (newLinear)
        linear2.design (targets.bands, targets.firLength, busChannels.load() >= 2, targets.dspRevision >= 2);
    else
        linear.design (targets.bands, targets.firLength, busChannels.load() >= 2);

    linearCorrectionNew.store (newLinear, std::memory_order_relaxed);

    designedBands = targets.bands;
    designedLength = targets.firLength;
}

void EqDsp::updateConfig (int numSamples) noexcept
{
    const auto wanted = configFor (current);

    if (wanted == wantedConfig)
    {
        wantedStableSamples = std::min (wantedStableSamples + numSamples, 1 << 30);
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
        else if (! activeConfig.linearPhase || (activeConfig.newLinear ? linear2.hasFilter() : linear.hasFilter()))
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
        holdSamples = activeLatency.load (std::memory_order_relaxed) + juce::roundToInt (switchSettleSeconds * sampleRate);
    }
}

// The detector's change at this point of the chunk, at the host rate. A change that has hardly
// moved keeps the last one, but a return to exactly 0 always goes through.
double EqDsp::changeAt (int b, int baseIndex) const noexcept
{
    const auto& band = bands[(size_t) b];
    auto change = chunkLength > 0 && ! changeIsZero[(size_t) b] ? chunkChange[(size_t) b][(size_t) std::clamp (baseIndex, 0, chunkLength - 1)] : 0.0;

    if (change != 0.0 && std::abs (change - band.appliedChange) < redesignStepDb)
        change = band.appliedChange;

    return change;
}

// P6-EQ-1: the logs of Freq and Q, worked out again only when the value asked for changes.
static double cachedLogFrequency (auto& band, double hz) noexcept
{
    if (hz != band.loggedFrequencyHz)
    {
        band.loggedFrequencyHz = hz;
        band.logOfFrequency = std::log (hz);
    }

    return band.logOfFrequency;
}

static double cachedLogQ (auto& band, double q) noexcept
{
    if (q != band.loggedQ)
    {
        band.loggedQ = q;
        band.logOfQ = std::log (q);
    }

    return band.logOfQ;
}

void EqDsp::updateBands (int baseIndex) noexcept
{
    for (int b = 0; b < eq::maxBands; ++b)
    {
        auto& band = bands[(size_t) b];
        const auto dynamic = isDynamic (b);
        const auto wanted = effectiveSpec (current.bands[(size_t) b], dynamic);
        const auto change = changeAt (b, baseIndex);

        if (! wanted.sameShape (band.active))
        {
            // A change of shape can't be smoothed, so it's made while the band is out of the path.
            // The coefficients hold still meanwhile: a ramp left running would overshoot its
            // target and leave the stable region.
            band.mixTarget = 0.0;
            band.moving = false;

            if (band.mix <= 0.0)
                snapBand (band, wanted);

            continue;
        }

        if (! band.active.on)
        {
            band.moving = false;
            continue;
        }

        band.mixTarget = 1.0;

        const auto logFrequency = cachedLogFrequency (band, wanted.frequencyHz);
        const auto logQ = cachedLogQ (band, wanted.q);

        band.logFrequency.setTarget (logFrequency);
        band.gainDb.setTarget (wanted.gainDb);
        band.q.setTarget (logQ);

        if (band.logFrequency.isSettled() && band.gainDb.isSettled() && band.q.isSettled() && change == band.appliedChange)
        {
            if (band.moving)
            {
                band.active = wanted;
                band.active.gainDb += change;
                setCoefficients (band, band.active, false);
            }

            continue;
        }

        auto spec = wanted;
        spec.frequencyHz = std::exp (band.logFrequency.next());
        spec.gainDb = band.gainDb.next() + change;
        spec.q = std::exp (band.q.next());

        band.appliedChange = change;
        band.active = spec;
        setCoefficients (band, spec, true);
    }
}

// P6-EQ-2: true when updateBands() at every step boundary in the next numSamples (at the
// processing rate) would change nothing: no band moving, fading or asked to move, and every
// dynamic change where it was applied. The block can then be filtered in one pass.
bool EqDsp::bandsSettledFor (int numSamples) noexcept
{
    const auto first = stepPosition == 0 ? 0 : stepLength - stepPosition;

    for (int b = 0; b < eq::maxBands; ++b)
    {
        auto& band = bands[(size_t) b];

        if (band.moving || band.mix != band.mixTarget)
            return false;

        const auto dynamic = isDynamic (b);
        const auto wanted = effectiveSpec (current.bands[(size_t) b], dynamic);

        if (! wanted.sameShape (band.active))
            return false;

        if (! band.active.on)
            continue;

        if (band.mixTarget != 1.0)
            return false;

        if (! band.logFrequency.isSettled() || band.logFrequency.getTarget() != cachedLogFrequency (band, wanted.frequencyHz)
            || ! band.gainDb.isSettled() || band.gainDb.getTarget() != wanted.gainDb
            || ! band.q.isSettled() || band.q.getTarget() != cachedLogQ (band, wanted.q))
            return false;

        for (int offset = first; offset < numSamples; offset += stepLength)
            if (changeAt (b, offset >> activeConfig.oversampling) != band.appliedChange)
                return false;
    }

    return true;
}

// The channels a band filters, as a range: all of them, or just one (Phase 3 Q2.4). A mono bus has
// only the one, so every band acts on it.
static std::pair<int, int> channelRange (eq::Channel channel, int numChannels) noexcept
{
    if (numChannels < 2)
        return { 0, numChannels };

    switch (channel)
    {
        case eq::Channel::left:
        case eq::Channel::mid:   return { 0, 1 };
        case eq::Channel::right:
        case eq::Channel::side:  return { 1, 2 };
        default:                 return { 0, 2 };
    }
}

static bool usesMidSide (eq::Channel channel, int numChannels) noexcept
{
    return numChannels >= 2 && (channel == eq::Channel::mid || channel == eq::Channel::side);
}

#if FANCY_EQ_PAIRS
namespace
{
// Two doubles, one per channel, with the operations the band filter needs.
struct Pair
{
 #if defined(__aarch64__) || defined(_M_ARM64)
    float64x2_t v;
    static Pair of (double x) noexcept { return { vdupq_n_f64 (x) }; }
    static Pair of (double left, double right) noexcept { const double both[2] { left, right }; return { vld1q_f64 (both) }; }
    static Pair load (const double* p) noexcept { return { vld1q_f64 (p) }; }
    void store (double* p) const noexcept { vst1q_f64 (p, v); }
    Pair operator* (Pair o) const noexcept { return { vmulq_f64 (v, o.v) }; }
    Pair operator+ (Pair o) const noexcept { return { vaddq_f64 (v, o.v) }; }
    Pair operator- (Pair o) const noexcept { return { vsubq_f64 (v, o.v) }; }
 #else
    __m128d v;
    static Pair of (double x) noexcept { return { _mm_set1_pd (x) }; }
    static Pair of (double left, double right) noexcept { return { _mm_set_pd (right, left) }; }
    static Pair load (const double* p) noexcept { return { _mm_load_pd (p) }; }
    void store (double* p) const noexcept { _mm_store_pd (p, v); }
    Pair operator* (Pair o) const noexcept { return { _mm_mul_pd (v, o.v) }; }
    Pair operator+ (Pair o) const noexcept { return { _mm_add_pd (v, o.v) }; }
    Pair operator- (Pair o) const noexcept { return { _mm_sub_pd (v, o.v) }; }
 #endif
    double left() const noexcept { alignas (16) double both[2]; store (both); return both[0]; }
    double right() const noexcept { alignas (16) double both[2]; store (both); return both[1]; }
};
} // namespace

// P6-EQ-3: a band on both channels, as runBand's scalar loops compute it for each channel in turn,
// with the same operations in the same order on each lane.
void EqDsp::runPairs (Band& band, int numSamples) noexcept
{
    for (int i = 0; i < numSamples; ++i)
    {
        pairs[2 * i] = work[0][i];
        pairs[2 * i + 1] = work[1][i];
    }

    for (int s = 0; s < band.numSections; ++s)
    {
        const auto& start = band.coefficients[(size_t) s];
        const auto& d = band.increments[(size_t) s];
        auto& left = band.state[0][(size_t) s];
        auto& right = band.state[1][(size_t) s];
        auto z1 = Pair::of (left[0], right[0]), z2 = Pair::of (left[1], right[1]);

        if (band.moving)
        {
            auto b0 = Pair::of (start.b0), b1 = Pair::of (start.b1), b2 = Pair::of (start.b2), a1 = Pair::of (start.a1), a2 = Pair::of (start.a2);
            const auto db0 = Pair::of (d.b0), db1 = Pair::of (d.b1), db2 = Pair::of (d.b2), da1 = Pair::of (d.a1), da2 = Pair::of (d.a2);

            for (int i = 0; i < numSamples; ++i)
            {
                const auto in = Pair::load (pairs + 2 * i);
                const auto out = b0 * in + z1;

                z1 = b1 * in - a1 * out + z2;
                z2 = b2 * in - a2 * out;
                out.store (pairs + 2 * i);

                b0 = b0 + db0;
                b1 = b1 + db1;
                b2 = b2 + db2;
                a1 = a1 + da1;
                a2 = a2 + da2;
            }

            band.coefficients[(size_t) s] = { b0.left(), b1.left(), b2.left(), a1.left(), a2.left() };
        }
        else
        {
            const auto b0 = Pair::of (start.b0), b1 = Pair::of (start.b1), b2 = Pair::of (start.b2), a1 = Pair::of (start.a1), a2 = Pair::of (start.a2);

            for (int i = 0; i < numSamples; ++i)
            {
                const auto in = Pair::load (pairs + 2 * i);
                const auto out = b0 * in + z1;

                z1 = b1 * in - a1 * out + z2;
                z2 = b2 * in - a2 * out;
                out.store (pairs + 2 * i);
            }
        }

        const double values[4] { z1.left(), z1.right(), z2.left(), z2.right() };
        left[0] = std::isfinite (values[0]) ? values[0] : 0.0;
        right[0] = std::isfinite (values[1]) ? values[1] : 0.0;
        left[1] = std::isfinite (values[2]) ? values[2] : 0.0;
        right[1] = std::isfinite (values[3]) ? values[3] : 0.0;
    }

    for (int i = 0; i < numSamples; ++i)
    {
        work[0][i] = pairs[2 * i];
        work[1][i] = pairs[2 * i + 1];
    }
}
#endif

void EqDsp::runBand (Band& band, int numChannels, int numSamples) noexcept
{
    const auto [firstChannel, endChannel] = channelRange (band.active.channel, numChannels);
    const auto mixing = band.mix < 1.0 || band.mixTarget < 1.0;

    if (mixing)
        for (int ch = firstChannel; ch < endChannel; ++ch)
            std::copy_n (work[ch], numSamples, unfiltered[ch]);

#if FANCY_EQ_PAIRS
    if (endChannel - firstChannel == 2)
    {
        runPairs (band, numSamples);
    }
    else
#endif
    for (int s = 0; s < band.numSections; ++s)
    {
        const auto start = band.coefficients[(size_t) s];
        const auto& d = band.increments[(size_t) s];

        for (int ch = firstChannel; ch < endChannel; ++ch)
        {
            auto& state = band.state[(size_t) ch][(size_t) s];
            auto z1 = state[0], z2 = state[1];
            auto* data = work[ch];

            if (band.moving)
            {
                auto c = start;

                for (int i = 0; i < numSamples; ++i)
                {
                    const auto in = data[i];
                    const auto out = c.b0 * in + z1;

                    z1 = c.b1 * in - c.a1 * out + z2;
                    z2 = c.b2 * in - c.a2 * out;
                    data[i] = out;

                    c.b0 += d.b0;
                    c.b1 += d.b1;
                    c.b2 += d.b2;
                    c.a1 += d.a1;
                    c.a2 += d.a2;
                }

                if (ch == endChannel - 1)
                    band.coefficients[(size_t) s] = c;
            }
            else
            {
                for (int i = 0; i < numSamples; ++i)
                {
                    const auto in = data[i];
                    const auto out = start.b0 * in + z1;

                    z1 = start.b1 * in - start.a1 * out + z2;
                    z2 = start.b2 * in - start.a2 * out;
                    data[i] = out;
                }
            }

            state[0] = std::isfinite (z1) ? z1 : 0.0;
            state[1] = std::isfinite (z2) ? z2 : 0.0;
        }
    }

    if (! mixing)
        return;

    const auto increment = band.mixTarget > band.mix ? band.mixStep : -band.mixStep;
    auto mix = band.mix;

    for (int i = 0; i < numSamples; ++i)
    {
        mix = std::clamp (mix + increment, 0.0, 1.0);

        for (int ch = firstChannel; ch < endChannel; ++ch)
            work[ch][i] = unfiltered[ch][i] + mix * (work[ch][i] - unfiltered[ch][i]);
    }

    band.mix = mix;
}

void EqDsp::filterChunk (float* const* channels, int numChannels, int offset, int numSamples) noexcept
{
    if (stepPosition == 0)
        updateBands (offset >> activeConfig.oversampling);

    filterSamples (channels, numChannels, offset, numSamples);
    stepPosition = (stepPosition + numSamples) % stepLength;
}

// Every band over these samples, with the coefficients as they are (at most maxPassSamples).
void EqDsp::filterSamples (float* const* channels, int numChannels, int offset, int numSamples) noexcept
{
    for (int ch = 0; ch < numChannels; ++ch)
        for (int i = 0; i < numSamples; ++i)
            work[ch][i] = (double) channels[ch][offset + i];

    // Mid and Side bands work on M = (L+R)/2 and S = (L-R)/2: the signal converts before one and
    // back before any other band, and at the end. With none of them nothing converts.
    auto inMidSide = false;

    const auto convert = [&]
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const auto l = work[0][i], r = work[1][i];

            if (inMidSide)
            {
                work[0][i] = l + r;
                work[1][i] = l - r;
            }
            else
            {
                work[0][i] = 0.5 * (l + r);
                work[1][i] = 0.5 * (l - r);
            }
        }

        inMidSide = ! inMidSide;
    };

    for (auto& band : bands)
    {
        if (band.numSections > 0 && (band.mix > 0.0 || band.mixTarget > 0.0))
        {
            if (usesMidSide (band.active.channel, numChannels) != inMidSide)
                convert();

            runBand (band, numChannels, numSamples);
        }
    }

    if (inMidSide)
        convert();

    for (int ch = 0; ch < numChannels; ++ch)
        for (int i = 0; i < numSamples; ++i)
            channels[ch][offset + i] = (float) work[ch][i];
}

void EqDsp::filterBlock (float* const* channels, int numChannels, int numSamples) noexcept
{
    // P6-EQ-2: settled, the step boundaries would change nothing, so the block runs in one pass
    // (each section still takes its samples in order, with the same coefficients). The step clock
    // keeps counting, so a later move starts on the same sample as it would have.
    if (bandsSettledFor (numSamples))
    {
        for (int done = 0; done < numSamples;)
        {
            const auto piece = std::min (numSamples - done, (int) maxPassSamples);
            filterSamples (channels, numChannels, done, piece);
            done += piece;
        }

        stepPosition = (stepPosition + numSamples) % stepLength;
        return;
    }

    for (int done = 0; done < numSamples;)
    {
        const auto chunk = std::min (numSamples - done, stepLength - stepPosition);
        filterChunk (channels, numChannels, done, chunk);
        done += chunk;
    }
}

void EqDsp::processChunk (float* const* channels, int numChannels, int offset, int numSamples,
                          const float* const* sidechain, int numSidechain) noexcept
{
    updateConfig (numSamples);

    // EQ-S3: the input, before anything, while Auto gain is on.
    if (learning)
        learnSpectrum (channels, numChannels, offset, numSamples);

    if (activeConfig.linearPhase && synchronousDesign.load (std::memory_order_relaxed))
        updateLinearDesign (current);

    const auto delay = activeLatency.load (std::memory_order_relaxed);

    float* signal[maxChannels] {};

    for (int ch = 0; ch < numChannels; ++ch)
    {
        signal[ch] = channels[ch] + offset;

        auto& ring = dryDelay[(size_t) ch];
        auto* dry = dryBuffer.getWritePointer (ch);

        for (int i = 0; i < numSamples; ++i)
        {
            auto sample = signal[ch][i];

            if (! std::isfinite (sample))
                sample = signal[ch][i] = 0.0f;

            // P6-EQ-11: wrapped by comparison, not %.
            auto writePosition = dryPosition + i;

            if (writePosition >= dryLength)
                writePosition -= dryLength;

            auto readPosition = writePosition - delay;

            if (readPosition < 0)
                readPosition += dryLength;

            ring[(size_t) writePosition] = sample;
            dry[i] = ring[(size_t) readPosition];
        }
    }

    dryPosition = (dryPosition + numSamples) % dryLength;

    // The dynamic bands' detectors hear the input before the EQ, or the sidechain.
    {
        const float* sidechainChunk[maxChannels] {};
        const auto sidechainChannels = std::min (numSidechain, (int) maxChannels);

        for (int ch = 0; ch < sidechainChannels; ++ch)
            sidechainChunk[ch] = sidechain[ch] + offset;

        const auto numKey = sidechain != nullptr ? sidechainChannels : 0;

        if (activeConfig.spectral)
        {
            // Phase 4 Wave 3: the spectral stage first. The other dynamic bands' detectors hear
            // the input (and sidechain) delayed as the stage delays the signal.
            const float* delayedMain[maxChannels] {};
            const float* delayedKey[maxChannels] {};
            const auto stageDelay = spectral.getLatency();

            for (int ch = 0; ch < numChannels + numKey; ++ch)
            {
                const auto* source = ch < numChannels ? signal[ch] : sidechainChunk[ch - numChannels];
                auto& ring = detectorDelay[(size_t) ch];
                auto& out = detectorChunk[(size_t) ch];

                for (int i = 0; i < numSamples; ++i)
                {
                    auto write = detectorDelayPosition + i;

                    if (write >= detectorDelayLength)
                        write -= detectorDelayLength;

                    auto read = write - stageDelay;

                    if (read < 0)
                        read += detectorDelayLength;

                    ring[(size_t) write] = source[i];
                    out[(size_t) i] = ring[(size_t) read];
                }

                if (ch < numChannels)
                    delayedMain[ch] = out.data();
                else
                    delayedKey[ch - numChannels] = out.data();
            }

            detectorDelayPosition = (detectorDelayPosition + numSamples) % detectorDelayLength;

            for (int b = 0; b < eq::maxBands; ++b)
                spectralBands[(size_t) b] = isSpectral (b);

            spectral.setBands (current.bands, current.dynamics, spectralBands);
            spectral.setSixthOctave (spectralSixthOctave && current.dspRevision >= 2);   // EQ-S4
            spectral.process (signal, numChannels, numSamples, numKey > 0 ? sidechainChunk : nullptr, numKey);

            runDetectors (delayedMain, numChannels, delayedKey, numKey, numSamples);
        }
        else
        {
            runDetectors (signal, numChannels, sidechainChunk, numKey, numSamples);
        }
    }

    if (activeConfig.linearPhase)
    {
        if (activeConfig.newLinear)
            linear2.process (signal, numChannels, numSamples);
        else
            linear.process (signal, numChannels, numSamples);

        runCharacter (signal, numChannels, numSamples);
    }
    else if (activeConfig.oversampling > 0)
    {
        for (int ch = 0; ch < maxChannels; ++ch)
        {
            if (ch < numChannels)
                oversamplingBuffer.copyFrom (ch, 0, signal[ch], numSamples);
            else
                oversamplingBuffer.clear (ch, 0, numSamples);
        }

        auto& oversampler = *oversamplers[(size_t) (activeConfig.oversampling - 1)];

        juce::dsp::AudioBlock<float> block (oversamplingBuffer.getArrayOfWritePointers(), (size_t) maxChannels, (size_t) numSamples);

        const juce::dsp::AudioBlock<const float> constBlock (block);
        auto up = oversampler.processSamplesUp (constBlock);

        float* upChannels[maxChannels] { up.getChannelPointer (0), up.getChannelPointer (1) };
        filterBlock (upChannels, numChannels, (int) up.getNumSamples());
        runCharacter (upChannels, numChannels, (int) up.getNumSamples());

        oversampler.processSamplesDown (block);

        for (int ch = 0; ch < numChannels; ++ch)
            std::copy_n (oversamplingBuffer.getReadPointer (ch), numSamples, signal[ch]);
    }
    else
    {
        filterBlock (signal, numChannels, numSamples);
        runCharacter (signal, numChannels, numSamples);
    }

    gain.setTarget (current.gain);
    output.setTarget (current.outputGain);
    bypass.setTarget (current.bypass ? 1.0 : 0.0);

    // Phase 4 Wave 1: both are skipped entirely while off and settled, so the output is as before.
    if (current.autoGain)
    {
        updateAutoGain();
    }
    else
    {
        autoGainDb.store (0.0f, std::memory_order_relaxed);

        // Revision 2 works the trim out again when Auto gain comes back on. Before, it kept 0 dB
        // until a band changed; saved projects keep that.
        if (current.dspRevision >= 2)
            autoValid = false;
    }

    autoTrim.setTarget (current.autoGain ? std::pow (10.0, (double) autoGainDb.load (std::memory_order_relaxed) / 20.0) : 1.0);
    const auto trimming = current.autoGain || ! autoTrim.isSettled();

    if (learning && spectrumPending)
    {
        spectrumPending = false;
        analyseSpectrum (spectrumChannels);
    }

    updateSolo();
    soloMix.setTarget (current.soloBand >= 0 ? 1.0 : 0.0);
    const auto soloing = current.soloBand >= 0 || ! soloMix.isSettled();

    for (int i = 0; i < numSamples; ++i)
    {
        auto wetGain = gain.next() * output.next();
        const auto bypassAmount = bypass.next();
        const auto fade = switchGain.next();

        if (trimming)
            wetGain *= autoTrim.next();

        const auto solo = soloing ? soloMix.next() : 0.0;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto wet = (double) signal[ch][i] * wetGain;
            const auto dry = (double) dryBuffer.getReadPointer (ch)[i];

            // The solo: the latency-aligned input through a band-pass at the band.
            if (soloing)
            {
                auto x = dry;

                for (int s = 0; s < soloFilter.numSections; ++s)
                {
                    const auto& c = soloFilter.sections[(size_t) s];
                    auto& z = soloState[(size_t) ch][(size_t) s];
                    const auto y = c.b0 * x + z[0];
                    z[0] = c.b1 * x - c.a1 * y + z[1];
                    z[1] = c.b2 * x - c.a2 * y;
                    x = y;
                }

                wet += (x - wet) * solo;
            }

            signal[ch][i] = (float) ((wet + bypassAmount * (dry - wet)) * fade);
        }
    }
}

void EqDsp::process (float* const* channels, int numChannels, int numSamples,
                     const float* const* sidechain, int numSidechain) noexcept
{
    numChannels = std::min (numChannels, (int) maxChannels);

    // Linear phase designs for the bus it runs on (Phase 3 Q2.4).
    if (numChannels > 0 && busChannels.exchange (numChannels) != numChannels)
        designRequested.store (true);

    // EQ-S3: with Auto gain off the spectrum isn't used, so it isn't learned (two 8192-point FFTs
    // every 4096 samples).
    const auto shouldLearn = current.dspRevision >= 2 && current.autoGain;

    // Until a frame has been learned, the guess is still the one it had.
    if (shouldLearn && ! learning)
        restartLearning (learnedFrames > 0 ? relearnSeconds : guessSeconds);

    learning = shouldLearn;

    for (int done = 0; done < numSamples;)
    {
        auto chunk = std::min (numSamples - done, maxChunk);

        // EQ-S3: a chunk ends where a spectrum frame does, so the trim moves at the same sample
        // whatever the host's block sizes.
        if (learning && spectrumDue > 0)
            chunk = std::min (chunk, spectrumDue);

        processChunk (channels, numChannels, done, chunk, sidechain, numSidechain);
        done += chunk;
    }
}

double EqDsp::shapeCharacter (int character, CharacterState& state, double x) const noexcept
{
    if (current.dspRevision >= 2)
    {
        // EQ-S1: the input plus what the curve changes, the curve's output minus its own linear part
        // (ADAA's two-sample mean), as Soul Comp's Character. Quiet material passes untouched, and
        // only the added harmonics carry ADAA's half-sample average. Warm's DC blocker is on them.
        const auto warm = character != characterSubtle;
        const auto drive = warm ? warmDrive : subtleDrive;
        const auto u = drive * x;
        const auto shaped = state.adaa.process (warm ? warmCurve : subtleCurve, u, false, 0.0);
        const auto linear = 0.5 * (u + state.previousU);
        state.previousU = u;

        auto added = (shaped - linear) / drive;

        if (warm)
        {
            const auto y = added - state.dcInput + dcCoefficient * state.dcOutput;
            state.dcInput = added;
            state.dcOutput = y;
            added = y;
        }

        return x + added;
    }

    if (character == characterSubtle)
        return state.adaa.process (subtleCurve, subtleDrive * x, false, 0.0) / subtleDrive;

    const auto y = state.adaa.process (warmCurve, warmDrive * x, false, 0.0) / warmDrive;

    // The asymmetric curve makes DC on loud signals.
    state.dcOutput = y - state.dcInput + dcCoefficient * state.dcOutput;
    state.dcInput = y;
    return state.dcOutput;
}

// Phase 4 Wave 2: Clean, settled, returns at once, so the output is as before to the bit.
void EqDsp::runCharacter (float* const* channels, int numChannels, int numSamples) noexcept
{
    // A change starts only when the previous fade has finished.
    const auto wanted = std::clamp (current.character, (int) characterClean, (int) characterWarm);

    if (characterFade >= 1.0 && wanted != characterTo)
    {
        characterFrom = characterTo;
        characterTo = wanted;
        characterFade = 0.0;

        if (characterTo != characterClean)
            for (auto& perChannel : characterStates)
                perChannel[(size_t) (characterTo - 1)] = {};
    }

    if (characterFrom == characterClean && characterTo == characterClean)
        return;

    const auto fading = characterFade < 1.0;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto fade = characterFade;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& states = characterStates[(size_t) ch];
            const auto x = (double) channels[ch][i];

            const auto to = characterTo == characterClean ? x : shapeCharacter (characterTo, states[(size_t) (characterTo - 1)], x);
            auto y = to;

            if (fading)
            {
                const auto from = characterFrom == characterClean ? x : shapeCharacter (characterFrom, states[(size_t) (characterFrom - 1)], x);
                y = from + fade * (to - from);
            }

            channels[ch][i] = (float) (std::isfinite (y) ? y : 0.0);
        }

        if (fading)
            characterFade = std::min (1.0, characterFade + characterFadeStep);
    }

    for (auto& states : characterStates)
        for (auto& state : states)
            if (! std::isfinite (state.adaa.previousIntegral) || ! std::isfinite (state.dcOutput) || ! std::isfinite (state.previousU))
                state = {};

    if (characterFade >= 1.0)
        characterFrom = characterTo;
}

// Auto gain (Decision 3 A): the static curve's power, averaged over 20 Hz to 20 kHz in equal
// steps of log frequency (pink weighting), for each channel; the trim cancels it. Dynamic bands
// count at their static gain. Recomputed only when a band changes.
void EqDsp::updateAutoGain() noexcept
{
    const auto adaptive = current.dspRevision >= 2;

    if (! (autoValid && autoBands == current.bands && autoRevision == current.dspRevision))
    {
        autoBands = current.bands;
        autoRevision = current.dspRevision;
        autoValid = true;

        std::array<eq::BandFilter, eq::maxBands> filters;
        std::array<eq::Channel, eq::maxBands> channels {};
        std::array<bool, eq::maxBands> on {};

        for (size_t b = 0; b < (size_t) eq::maxBands; ++b)
        {
            on[b] = current.bands[b].on;

            if (on[b])
            {
                filters[b] = eq::design (current.bands[b], sampleRate);
                channels[b] = current.bands[b].channel;
            }
        }

        const auto mono = busChannels.load() < 2;
        const auto points = adaptive ? adaptivePoints : autoGainPoints;

        for (int point = 0; point < points; ++point)
        {
            const auto hz = 20.0 * std::pow (1000.0, ((double) point + 0.5) / (double) autoGainPoints);

            if (hz >= 0.49 * sampleRate)
            {
                autoCurve[(size_t) point] = -1.0;
                continue;
            }

            const auto sinHalf = std::sin (juce::MathConstants<double>::pi * hz / sampleRate);
            const auto sinSquared = sinHalf * sinHalf;
            auto left = 1.0, right = 1.0;

            for (size_t b = 0; b < (size_t) eq::maxBands; ++b)
            {
                if (! on[b])
                    continue;

                const auto power = filters[b].powerAt (sinSquared);

                if (mono || channels[b] != eq::Channel::right)
                    left *= power;

                if (mono || channels[b] != eq::Channel::left)
                    right *= power;
            }

            autoCurve[(size_t) point] = 0.5 * (left + right);
        }

        if (! adaptive)
        {
            // Revisions 0 and 1: the pink average over the 96 points, summed in the same order.
            auto sum = 0.0;

            for (int point = 0; point < autoGainPoints; ++point)
                if (autoCurve[(size_t) point] >= 0.0)
                    sum += autoCurve[(size_t) point];

            const auto average = sum / (double) autoGainPoints;
            autoGainDb.store ((float) std::clamp (-10.0 * std::log10 (std::max (average, 1.0e-12)), -24.0, 24.0), std::memory_order_relaxed);
            return;
        }

        spectrumChanged = true;
    }

    if (! adaptive || ! spectrumChanged)
        return;

    // EQ-S3: the loudness change, K-weighting times the learned spectrum at each point.
    spectrumChanged = false;
    auto sum = 0.0, weights = 0.0;

    for (int point = 0; point < adaptivePoints; ++point)
    {
        const auto curve = autoCurve[(size_t) point];

        if (curve < 0.0)
            continue;

        const auto weight = autoWeights[(size_t) point] * learned[(size_t) point];
        sum += weight * curve;
        weights += weight;
    }

    const auto average = weights > 0.0 ? sum / weights : 1.0;
    autoGainDb.store ((float) std::clamp (-10.0 * std::log10 (std::max (average, 1.0e-12)), -24.0, 24.0), std::memory_order_relaxed);
}

// EQ-S3: the starting spectrum, a mix's 4.5 dB/oct tilt (power per point falling 1.5 dB/oct).
void EqDsp::resetLearned() noexcept
{
    auto total = 0.0;

    for (int point = 0; point < adaptivePoints; ++point)
    {
        const auto used = pointHz[(size_t) point] < 0.49 * sampleRate && pointFirst[(size_t) point] <= pointLast[(size_t) point];
        learned[(size_t) point] = used ? std::pow (pointHz[(size_t) point] / 1000.0, -0.5) : 0.0;
        total += learned[(size_t) point];
    }

    for (auto& share : learned)
        share /= std::max (total, 1.0e-30);

    for (auto& ring : spectrumRing)
        std::fill (ring.begin(), ring.end(), 0.0f);

    spectrumWrite = 0;
    learning = false;
    restartLearning (priorSeconds);
    spectrumChanged = true;
}

// EQ-S3: the spectrum as it stands becomes the starting guess, worth this much audio. The first
// frame waits for a full length of new audio, so the ring's old contents are never read.
void EqDsp::restartLearning (double secondsForGuess) noexcept
{
    guessSeconds = secondsForGuess;
    spectrumDue = (int) spectrumRing[0].size();
    spectrumPending = false;
    learnedFrames = 0;
}

void EqDsp::learnSpectrum (float* const* channels, int numChannels, int offset, int numSamples) noexcept
{
    const auto length = (int) spectrumRing[0].size();

    if (length == 0)
        return;

    for (int done = 0; done < numSamples;)
    {
        const auto count = std::min ({ numSamples - done, spectrumDue, length - spectrumWrite });

        for (int ch = 0; ch < numChannels; ++ch)
            std::copy (channels[ch] + offset + done, channels[ch] + offset + done + count, spectrumRing[(size_t) ch].data() + spectrumWrite);

        spectrumWrite = (spectrumWrite + count) & (length - 1);
        spectrumDue -= count;
        done += count;

        // The frame is analysed at the end of the chunk, after this chunk's trim is set, so it
        // counts from the next sample on.
        if (spectrumDue == 0)
        {
            if (spectrumPending)
                analyseSpectrum (spectrumChannels);

            spectrumPending = true;
            spectrumChannels = numChannels;
            spectrumDue = spectrumHop;
        }
    }
}

void EqDsp::analyseSpectrum (int numChannels) noexcept
{
    const auto length = (int) spectrumRing[0].size();
    const auto bins = length / 2 + 1;
    auto meanSquare = 0.0;

    std::fill (spectrumPower.begin(), spectrumPower.end(), 0.0);

    for (int ch = 0; ch < numChannels; ++ch)
    {
        const auto& ring = spectrumRing[(size_t) ch];

        for (int n = 0; n < length; ++n)
        {
            const auto x = ring[(size_t) ((spectrumWrite + n) & (length - 1))];
            meanSquare += (double) x * (double) x;
            spectrumFrame[(size_t) n] = x * spectrumWindow[(size_t) n];
        }

        spectrumFft.forward (spectrumFrame.data(), spectrumBins.data());

        for (int k = 0; k < bins; ++k)
            spectrumPower[(size_t) k] += (double) std::norm (spectrumBins[(size_t) k]);
    }

    // Silence and near-silence (under -70 dBFS, BS.1770's absolute gate) teach nothing.
    if (meanSquare / (double) (length * std::max (1, numChannels)) < 1.0e-7)
        return;

    auto total = 0.0;

    for (int point = 0; point < adaptivePoints; ++point)
    {
        auto share = 0.0;
        const auto first = pointFirst[(size_t) point], last = pointLast[(size_t) point];

        if (pointHz[(size_t) point] < 0.49 * sampleRate && first <= last)
        {
            for (int k = first; k <= last; ++k)
                share += spectrumPower[(size_t) k];

            // The power per point: the density at the point times its width, which grows with it.
            share = share / (double) (last - first + 1) * pointHz[(size_t) point];
        }

        frameShare[(size_t) point] = share;
        total += share;
    }

    if (! (total > 0.0) || ! std::isfinite (total))
        return;

    const auto priorFrames = guessSeconds * sampleRate / (double) spectrumHop;
    const auto rate = std::max ((double) spectrumHop / (learnSeconds * sampleRate), 1.0 / ((double) learnedFrames + priorFrames));

    for (int point = 0; point < adaptivePoints; ++point)
        learned[(size_t) point] += rate * (frameShare[(size_t) point] / total - learned[(size_t) point]);

    ++learnedFrames;
    spectrumChanged = true;
}

// The solo's band-pass (Decision 1 A): at the band's Freq and Q for a bell, notch or band pass,
// and at its corner with Q 0.7 for the other types. Kept while the solo fades out.
void EqDsp::updateSolo() noexcept
{
    const auto band = current.soloBand;

    if (band < 0 || band >= eq::maxBands)
        return;

    const auto& spec = current.bands[(size_t) band];

    eq::BandSpec shape;
    shape.on = true;
    shape.type = eq::BandType::bandPass;
    shape.frequencyHz = std::clamp (spec.frequencyHz, 20.0, 0.45 * sampleRate);
    shape.order = 2;

    switch (spec.type)
    {
        case eq::BandType::band:
        case eq::BandType::notch:
        case eq::BandType::bandPass: shape.q = std::clamp (spec.q, 0.1, 40.0); break;
        default:                     shape.q = 0.7; break;
    }

    if (band == soloDesignedBand && shape == soloSpec)
        return;

    if (band != soloDesignedBand)
        soloState = {};

    soloFilter = eq::design (shape, sampleRate);
    soloSpec = shape;
    soloDesignedBand = band;
}
