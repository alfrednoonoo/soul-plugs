#include "SatureDsp.h"

#include "SatureGainTable.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sat = fancy::dsp::saturation;

namespace
{
constexpr double smoothingMs = 20.0;
constexpr double dcCutHz = 5.0;
constexpr double lowestHz = 10.0;

// Lagrange half-sample delays: 4 taps (1.5 samples) for 4x and 8x, 8 taps (3.5 samples) for 2x,
// flat within 0.1 dB to 20 kHz at 44.1 kHz and above.
constexpr std::array<double, 4> lagrange4 { -1.0 / 16.0, 9.0 / 16.0, 9.0 / 16.0, -1.0 / 16.0 };
constexpr std::array<double, 8> lagrange8 { -5.0 / 2048.0, 49.0 / 2048.0, -245.0 / 2048.0, 1225.0 / 2048.0,
                                            1225.0 / 2048.0, -245.0 / 2048.0, 49.0 / 2048.0, -5.0 / 2048.0 };

int tapsFor (int factor) noexcept
{
    return factor == SatureDsp::x2 ? 8 : 4;
}

double dbToGain (double db) noexcept
{
    return std::pow (10.0, db / 20.0);
}

// Phase 4 Wave 2, item 38: Olli Niemitalo's 90-degree allpass pair, coefficients squared. The
// first chain is delayed by a sample; the second then leads it by 90 degrees, within 1.65 degrees
// from 20 Hz to 20 kHz at 48 kHz (docs/research/sature-w2b-build-check.py).
constexpr std::array<double, 4> hilbertA { 0.6923878 * 0.6923878, 0.9360654322959 * 0.9360654322959,
                                           0.9882295226860 * 0.9882295226860, 0.9987488452737 * 0.9987488452737 };
constexpr std::array<double, 4> hilbertB { 0.4021921162426 * 0.4021921162426, 0.8561710882420 * 0.8561710882420,
                                           0.9722909545651 * 0.9722909545651, 0.9952884791278 * 0.9952884791278 };

constexpr double spreadFitMs = 50.0;     // the added part's linear fit to the clean signal
constexpr double channelsFadeMs = 5.0;   // Channels' fade out and in
} // namespace

// Phase 4 Wave 2, items 37 and 38 -------------------------------------------------------------

void SatureDsp::CutFilter::reset() noexcept
{
    one.reset();

    for (auto& section : two)
        section.reset();
}

double SatureDsp::CutFilter::process (const std::array<fancy::dsp::SvfCoefficients, 3>& c, double x, double steep, bool lowCut) noexcept
{
    const auto pick = [lowCut] (const fancy::dsp::Svf::Outputs& o) { return lowCut ? o.high : o.low; };

    const auto gentle = pick (one.tick (c[0], x));
    const auto steeper = pick (two[1].tick (c[2], pick (two[0].tick (c[1], x))));

    return steep <= 0.0 ? gentle : (steep >= 1.0 ? steeper : gentle + steep * (steeper - gentle));
}

double SatureDsp::HilbertChain::process (const std::array<double, 4>& a2, double x) noexcept
{
    for (size_t k = 0; k < 4; ++k)
    {
        const auto y = a2[k] * (x + y2[k]) - x2[k];
        x2[k] = x1[k];
        x1[k] = x;
        y2[k] = y1[k];
        y1[k] = y;
        x = y;
    }

    return x;
}

void SatureDsp::updateCutCoefficients (int cut, bool force)
{
    auto& state = cuts[(size_t) cut];

    if (! force && state.logHz.isSettled())
        return;

    const auto hz = std::clamp (std::exp (state.logHz.next()), lowestHz, 0.45 * sampleRate);
    state.coefficients[0].set (hz, 0.7071067811865476, sampleRate);
    state.coefficients[1].set (hz, 0.5411961001461970, sampleRate);
    state.coefficients[2].set (hz, 1.3065629648763766, sampleRate);
}

SatureDsp::SatureDsp()
{
    // 8th-order Butterworth: Q = 1 / (2 cos ((2k - 1) pi / 16)).
    for (int k = 0; k < numSections; ++k)
        sectionQ[(size_t) k] = 1.0 / (2.0 * std::cos ((2.0 * k + 1.0) * std::numbers::pi / 16.0));
}

double SatureDsp::tableGainDb (int type, double driveDb, double characterValue) noexcept
{
    const auto d = std::clamp (driveDb, 0.0, (double) (sat::tableDrives - 1));
    const auto c = std::clamp ((characterValue + 1.0) * 10.0, 0.0, (double) (sat::tableCharacters - 1));
    const auto d0 = std::min ((int) d, sat::tableDrives - 2);
    const auto c0 = std::min ((int) c, sat::tableCharacters - 2);
    const auto fd = d - d0, fc = c - c0;
    const auto& table = fancy::sature::autoGainDb[std::clamp (type, 0, (int) sat::numTypes - 1)];

    const auto low = (double) table[d0][c0] + fc * ((double) table[d0][c0 + 1] - (double) table[d0][c0]);
    const auto high = (double) table[d0 + 1][c0] + fc * ((double) table[d0 + 1][c0 + 1] - (double) table[d0 + 1][c0]);
    return low + fd * (high - low);
}

double SatureDsp::toneGainDb (double toneDb) noexcept
{
    const auto t = std::clamp (toneDb + 6.0, 0.0, (double) (sat::tableTones - 1));
    const auto t0 = std::min ((int) t, sat::tableTones - 2);
    const auto ft = t - t0;
    return (double) fancy::sature::toneGainDb[t0] + ft * ((double) fancy::sature::toneGainDb[t0 + 1] - (double) fancy::sature::toneGainDb[t0]);
}

double SatureDsp::effectiveHighHz (const Targets& t) noexcept
{
    return t.lowOn ? std::max (t.highHz, 2.0 * t.lowHz) : t.highHz;
}

void SatureDsp::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;

    oversampling.prepare (sampleRate, maxChunk, 4, true); // copies 2 and 3: the outer bands
    prepared = true;
    matchedBuffer.setSize (2, maxChunk);
    midBuffer.setSize (2, maxChunk);

    for (auto& buffer : outerBuffers)
        buffer.setSize (2, maxChunk);

    for (int band = 0; band < 2; ++band)
        for (auto* smoother : { &outerDriveDb[(size_t) band], &outerMix[(size_t) band], &outerOn[(size_t) band] })
            smoother->setTime (smoothingMs, sampleRate);

    delayLength = oversampling.getMaxLatency() + 2 + maxChunk + 1;

    for (auto& state : channelStates)
        state.dryDelay.assign ((size_t) delayLength, 0.0f);

    for (auto* smoother : { &trim, &drive, &character, &tone, &logLow, &logHigh, &lowOn, &highOn, &autoGain,
                            &wet, &dry, &output, &dcOn, &typeFade })
        smoother->setTime (smoothingMs, sampleRate);

    bypass.setTime (10.0, sampleRate);
    listen.setTime (10.0, sampleRate);

    // Phase 4 Wave 2, items 35 to 39.
    biasOffset.setTime (smoothingMs, sampleRate);
    spreadAmount.setTime (smoothingMs, sampleRate);
    spreadOn.setTime (smoothingMs, sampleRate);
    channelsFade.setTime (channelsFadeMs, sampleRate);
    spreadCoefficient = 1.0 - std::exp (-1.0 / (spreadFitMs * 0.001 * sampleRate));

    for (auto& cut : cuts)
        for (auto* smoother : { &cut.logHz, &cut.on, &cut.steep, &cut.postAmount })
            smoother->setTime (smoothingMs, sampleRate);

    dcCoefficient = std::exp (-2.0 * std::numbers::pi * dcCutHz / sampleRate);

    snapToTargets (targets);
}

void SatureDsp::resetCore()
{
    oversampling.reset();

    for (auto& state : channelStates)
    {
        for (auto& section : state.lowCut) section.reset();
        for (auto& section : state.highCut) section.reset();

        state.adaa.reset();
        state.tapeLoss.reset();
        state.tilt.reset();
        state.previousMid = 0.0;
        state.matchedHistory.fill (0.0);
        state.addedDelay.fill (0.0);
        state.dcIn = state.dcOut = 0.0;
        std::fill (state.dryDelay.begin(), state.dryDelay.end(), 0.0f);
    }

    delayWritePosition = 0;
    lastCurve = sat::makeCurve (activeType, character.getCurrent());
    settingsCached = false;

    for (int band = 0; band < 2; ++band)
        resetOuter (band);

    for (auto& cut : cuts)
    {
        for (auto& filter : cut.pre) filter.reset();
        for (auto& filter : cut.post) filter.reset();
    }

    for (auto& spreadState : spreadStates)
        spreadState.reset();
}

void SatureDsp::resetOuter (int band)
{
    for (auto& state : outerStates[(size_t) band])
    {
        for (auto& section : state.split)
            section.reset();

        state.adaa.reset();
        state.tapeLoss.reset();
        state.tilt.reset();
        state.previousIn = 0.0;
        state.addedDelay.fill (0.0);
    }

    if (prepared && oversampling.getFactor() != off)
        oversampling.get (2 + band).reset();
}

void SatureDsp::reset()
{
    resetCore();
}

void SatureDsp::updateRateDependent()
{
    const auto factor = oversampling.getFactor();

    processRate = sampleRate * (double) oversampling.getOversamplingRatio();
    tapeCoefficient = sat::TapeLoss::coefficientFor (processRate);
    lastToneDb = 1.0e9; // recompute the tilt for the new rate

    settingsCached = false;
    numTaps = tapsFor (factor);
    addedDelaySamples = numTaps / 2 - 1;
    halfDelayTaps.fill (0.0);

    for (int k = 0; k < numTaps; ++k)
        halfDelayTaps[(size_t) k] = numTaps == 8 ? lagrange8[(size_t) k] : lagrange4[(size_t) k];
}

void SatureDsp::setTargets (const Targets& newTargets)
{
    targets = newTargets;

    trim.setTarget (targets.trimGain);
    drive.setTarget (std::clamp (targets.driveDb, 0.0, 36.0));
    character.setTarget (std::clamp (targets.character, -1.0, 1.0));
    tone.setTarget (std::clamp (targets.toneDb, -6.0, 6.0));

    const auto nyquistLimit = 0.45 * sampleRate;

    if (targets.lowOn)
        logLow.setTarget (std::log (std::clamp (targets.lowHz, lowestHz, nyquistLimit)));

    if (targets.highOn)
        logHigh.setTarget (std::log (std::clamp (effectiveHighHz (targets), lowestHz, nyquistLimit)));

    // A band edge that was fully off skips its filters, so it starts them afresh as it fades in.
    const auto restart = [this] (bool on, fancy::dsp::Smoother& amount, bool low)
    {
        if (on && amount.isSettled() && amount.getCurrent() == 0.0)
            for (auto& state : channelStates)
                for (auto& section : low ? state.lowCut : state.highCut)
                    section.reset();

        amount.setTarget (on ? 1.0 : 0.0);
    };

    restart (targets.lowOn, lowOn, true);
    restart (targets.highOn, highOn, false);

    // Phase 4 Wave 2: an outer band runs while its edge is set and its Drive is above 0; one that
    // was fully off starts afresh as it fades in.
    const double outerDb[] { targets.lowDriveDb, targets.highDriveDb };
    const double outerMixes[] { targets.lowMix, targets.highMix };
    const bool edges[] { targets.lowOn, targets.highOn };

    for (int band = 0; band < 2; ++band)
    {
        const auto wanted = edges[band] && outerDb[band] > 0.0;
        auto& on = outerOn[(size_t) band];

        if (wanted && on.isSettled() && on.getCurrent() == 0.0)
            resetOuter (band);

        outerWanted[(size_t) band] = wanted;
        on.setTarget (wanted ? 1.0 : 0.0);
        outerDriveDb[(size_t) band].setTarget (std::clamp (outerDb[band], 0.0, 36.0));
        outerMix[(size_t) band].setTarget (std::clamp (outerMixes[band], 0.0, 1.0));
    }
    // Phase 4 Wave 2, items 35 to 39.
    biasOffset.setTarget (std::clamp (targets.offset, -0.5, 0.5));

    const bool cutOn[] { targets.lowCutOn, targets.highCutOn };
    const double cutHz[] { targets.lowCutHz, targets.highCutHz };
    const bool cutSteep[] { targets.lowCut24, targets.highCut24 };
    const bool cutPost[] { targets.lowCutPost, targets.highCutPost };

    for (int c = 0; c < 2; ++c)
    {
        auto& cut = cuts[(size_t) c];
        const auto fullyOff = cut.on.isSettled() && cut.on.getCurrent() == 0.0;

        if (cutOn[c])
            cut.logHz.setTarget (std::log (std::clamp (cutHz[c], lowestHz, 0.45 * sampleRate)));

        cut.steep.setTarget (cutSteep[c] ? 1.0 : 0.0);
        cut.postAmount.setTarget (cutPost[c] ? 1.0 : 0.0);

        // A cut that was fully off starts afresh, at its frequency and slope, as it fades in.
        if (cutOn[c] && fullyOff)
        {
            for (auto& filter : cut.pre) filter.reset();
            for (auto& filter : cut.post) filter.reset();

            cut.logHz.snapToTarget();
            cut.steep.snapToTarget();
            cut.postAmount.snapToTarget();
            updateCutCoefficients (c, true);
        }

        cut.on.setTarget (cutOn[c] ? 1.0 : 0.0);
    }

    const auto spreadTarget = std::clamp (targets.spread, 0.0, 0.5);

    if (spreadTarget > 0.0 && spreadOn.isSettled() && spreadOn.getCurrent() == 0.0)
    {
        for (auto& spreadState : spreadStates)
            spreadState.reset();

        spreadAmount.snapTo (spreadTarget);
    }

    spreadAmount.setTarget (spreadTarget);
    spreadOn.setTarget (spreadTarget > 0.0 ? 1.0 : 0.0);

    autoGain.setTarget (targets.autoGain ? 1.0 : 0.0);
    wet.setTarget (targets.wetGain);
    dry.setTarget (targets.dryGain);
    output.setTarget (targets.outputGain);
    dcOn.setTarget (targets.dcFilter ? 1.0 : 0.0);
    listen.setTarget (targets.listen ? 1.0 : 0.0);
    bypass.setTarget (targets.bypass ? 1.0 : 0.0);

    requestedOversampling = std::clamp (targets.oversampling, (int) off, (int) x8);
    requestedMinimumPhase = targets.minimumPhase;

    const auto type = std::clamp (targets.type, 0, (int) sat::numTypes - 1);

    if (type != activeType)
    {
        // A change during a fade starts again from whichever Type is mostly heard.
        previousType = typeFade.getCurrent() < 0.5 ? previousType : activeType;
        activeType = type;
        typeFade.snapTo (0.0);
        typeFade.setTarget (1.0);
    }
}

void SatureDsp::snapToTargets (const Targets& newTargets)
{
    activeType = previousType = std::clamp (newTargets.type, 0, (int) sat::numTypes - 1);
    setTargets (newTargets);

    if (! targets.lowOn)
        logLow.setTarget (std::log (20.0));

    if (! targets.highOn)
        logHigh.setTarget (std::log (std::min (20000.0, 0.45 * sampleRate)));

    for (auto* smoother : { &trim, &drive, &character, &tone, &logLow, &logHigh, &lowOn, &highOn, &autoGain,
                            &wet, &dry, &output, &dcOn, &listen, &bypass })
        smoother->snapToTarget();

    for (int band = 0; band < 2; ++band)
        for (auto* smoother : { &outerDriveDb[(size_t) band], &outerMix[(size_t) band], &outerOn[(size_t) band] })
            smoother->snapToTarget();

    typeFade.snapTo (1.0);

    // Phase 4 Wave 2, items 35 to 39.
    biasOffset.snapToTarget();
    spreadAmount.snapToTarget();
    spreadOn.snapToTarget();
    activeChannels = std::clamp (targets.channels, (int) stereo, (int) sideOnly);
    channelsFade.snapTo (1.0);
    channelsHold = 0;

    for (int c = 0; c < 2; ++c)
    {
        auto& cut = cuts[(size_t) c];

        if (! (c == lowCutIndex ? targets.lowCutOn : targets.highCutOn))
            cut.logHz.setTarget (std::log (c == lowCutIndex ? 20.0 : std::min (20000.0, 0.45 * sampleRate)));

        for (auto* smoother : { &cut.logHz, &cut.on, &cut.steep, &cut.postAmount })
            smoother->snapToTarget();

        updateCutCoefficients (c, true);
    }

    oversampling.select (requestedOversampling, requestedMinimumPhase);
    updateRateDependent();
    updateBandFilters (true);
    resetCore();
}

int SatureDsp::latencyFor (int factor, bool minimumPhase) const noexcept
{
    if (factor == off)
        return 0;

    // The half-sample delay's (taps - 1) / 2 samples at the oversampled rate.
    const auto extra = (double) (tapsFor (factor) - 1) * 0.5 / (double) (1 << factor);
    return oversampling.latencyFor (factor, minimumPhase) + (int) std::lround (extra);
}

int SatureDsp::getLatencySamples() const noexcept
{
    return latencyFor (oversampling.getFactor(), oversampling.isMinimumPhase());
}

void SatureDsp::updateBandFilters (bool force)
{
    if (force || ! logLow.isSettled())
    {
        const auto hz = std::exp (logLow.next());

        for (int k = 0; k < numSections; ++k)
            lowCoefficients[(size_t) k].set (hz, sectionQ[(size_t) k], sampleRate);
    }

    if (force || ! logHigh.isSettled())
    {
        const auto hz = std::exp (logHigh.next());

        for (int k = 0; k < numSections; ++k)
            highCoefficients[(size_t) k].set (hz, sectionQ[(size_t) k], sampleRate);
    }
}

void SatureDsp::process (float* const* channels, int numChannels, int numSamples)
{
    for (int done = 0; done < numSamples;)
    {
        const auto chunk = std::min (numSamples - done, maxChunk);
        processChunk (channels, numChannels, done, chunk);
        done += chunk;
    }
}

void SatureDsp::processChunk (float* const* channels, int numChannels, int offset, int numSamples)
{
    if (oversampling.beginChunk (requestedOversampling, requestedMinimumPhase, numSamples))
    {
        updateRateDependent();
        resetCore();
    }

    const auto latency = getLatencySamples();

    // Phase 4 Wave 2: which outer bands run in this chunk. Off and settled, they're skipped
    // entirely, so the output is the plugin's as it was, to the bit.
    for (int band = 0; band < 2; ++band)
        outerRunning[(size_t) band] = outerWanted[(size_t) band] || outerOn[(size_t) band].getCurrent() != 0.0;

    const auto anyOuter = outerRunning[0] || outerRunning[1];

    // Phase 4 Wave 2, item 39: Channels needs two channels. A change fades the added part out,
    // switches, waits for the old setting to leave the oversampler, and fades back in.
    {
        const auto wanted = numChannels == 2 ? std::clamp (targets.channels, (int) stereo, (int) sideOnly) : (int) stereo;

        if (wanted != activeChannels)
        {
            channelsFade.setTarget (0.0);

            if (channelsFade.isSettled())
            {
                activeChannels = wanted;
                channelsHold = latency + 2 * maxChunk;
            }
        }
        else if (channelsHold > 0)
        {
            channelsHold -= numSamples;
        }
        else
        {
            channelsFade.setTarget (1.0);
        }
    }

    const auto midSide = activeChannels != stereo;

    // P6-SATURE-1: on a mono bus in Stereo, the right channel would only process zeros that are
    // never heard, so it isn't run. Mid/Side needs both (the right reads zeros there).
    runChannels = numChannels == 1 && ! midSide ? 1 : 2;

    // Items 37 and 38: the cuts and Spread run while on or fading; off and settled, they're skipped.
    for (auto& cut : cuts)
        cut.running = cut.on.getCurrent() != 0.0 || ! cut.on.isSettled();

    const auto anyCut = cuts[0].running || cuts[1].running;
    spreadRunning = spreadOn.getCurrent() != 0.0 || ! spreadOn.isSettled();

    // P6-SATURE-2: smoothers settled at the chunk's start stay so through it (targets change only
    // between blocks), so they're checked once.
    const auto settledAtStart = typeFade.isSettled() && character.isSettled() && drive.isSettled() && tone.isSettled() && autoGain.isSettled()
                             && biasOffset.isSettled();

    // Settings for each input sample, and the band split.
    for (int i = 0; i < numSamples; ++i)
    {
        updateBandFilters (false);

        const auto settled = settledAtStart
                          || (typeFade.isSettled() && character.isSettled() && drive.isSettled() && tone.isSettled() && autoGain.isSettled()
                              && biasOffset.isSettled());

        if (settled && settingsCached)
        {
            chunkCurve[(size_t) i] = cachedCurve;
            chunkShapeChanged[(size_t) i] = false;
            chunkDc[(size_t) i] = cachedDc;
            chunkDrive[(size_t) i] = cachedDrive;
            chunkGain[(size_t) i] = cachedGain;
            chunkTape[(size_t) i] = cachedTape;
            chunkTilt[(size_t) i] = tiltCoefficients;
        }
        else
        {
            const auto t = typeFade.next();
            const auto characterValue = character.next();
            const auto driveDb = drive.next();
            const auto toneDb = tone.next();
            const auto autoAmount = autoGain.next();
            const auto offsetValue = biasOffset.next();

            auto curve = t >= 1.0 ? sat::makeCurve (activeType, characterValue)
                                  : sat::blend (sat::makeCurve (previousType, characterValue), sat::makeCurve (activeType, characterValue), t);

            // Item 35: Offset shifts the input as Character's even half does, and its DC comes
            // off with the curve's own (chunkDc). At 0 the bias is unchanged, to the bit.
            if (offsetValue != 0.0)
                curve.bias += offsetValue;

            chunkShapeChanged[(size_t) i] = ! curve.sameShape (lastCurve);
            chunkDc[(size_t) i] = curve.shape (curve.bias);
            chunkCurve[(size_t) i] = curve;
            lastCurve = curve;

            chunkDrive[(size_t) i] = dbToGain (driveDb);
            chunkTape[(size_t) i] = sat::TapeLoss::amountFor (driveDb, curve.tape);

            if (toneDb != lastToneDb)
            {
                tiltCoefficients.set (toneDb, processRate);
                lastToneDb = toneDb;
            }

            chunkTilt[(size_t) i] = tiltCoefficients;

            auto gainDb = 0.0;

            if (autoAmount > 0.0)
            {
                const auto table = t >= 1.0 ? tableGainDb (activeType, driveDb, characterValue)
                                            : tableGainDb (previousType, driveDb, characterValue) * (1.0 - t)
                                                  + tableGainDb (activeType, driveDb, characterValue) * t;
                gainDb = autoAmount * (table + toneGainDb (toneDb));
            }

            chunkGain[(size_t) i] = gainDb == 0.0 ? 1.0 : dbToGain (gainDb);

            // For the outer bands, which share these settings.
            lastT = t;
            lastCharacter = characterValue;
            lastTone = toneDb;
            lastAuto = autoAmount;

            // Cached only once the smoothers have landed, so it is what every later sample would compute.
            settingsCached = typeFade.isSettled() && character.isSettled() && drive.isSettled() && tone.isSettled() && autoGain.isSettled()
                          && biasOffset.isSettled();
            cachedCurve = curve;
            cachedDc = chunkDc[(size_t) i];
            cachedDrive = chunkDrive[(size_t) i];
            cachedGain = chunkGain[(size_t) i];
            cachedTape = chunkTape[(size_t) i];
        }

        const auto trimGain = trim.next();
        const auto lowAmount = lowOn.next();
        const auto highAmount = highOn.next();

        // Phase 4 Wave 2: each running outer band's Drive, Tape amount and auto gain, from its own
        // Drive and the mid band's Type, Character and Tone.
        for (int band = 0; band < 2; ++band)
        {
            const auto driveDb = outerDriveDb[(size_t) band].next();

            if (! outerRunning[(size_t) band])
                continue;

            outerDrive[(size_t) band][(size_t) i] = dbToGain (driveDb);
            outerTape[(size_t) band][(size_t) i] = sat::TapeLoss::amountFor (driveDb, chunkCurve[(size_t) i].tape);

            auto gainDb = 0.0;

            if (lastAuto > 0.0)
            {
                const auto table = lastT >= 1.0 ? tableGainDb (activeType, driveDb, lastCharacter)
                                                : tableGainDb (previousType, driveDb, lastCharacter) * (1.0 - lastT)
                                                      + tableGainDb (activeType, driveDb, lastCharacter) * lastT;
                gainDb = lastAuto * (table + toneGainDb (lastTone));
            }

            outerGain[(size_t) band][(size_t) i] = gainDb == 0.0 ? 1.0 : dbToGain (gainDb);
        }

        // P6-SATURE-3: no %; i is under maxChunk, which is under delayLength.
        auto writePosition = delayWritePosition + i;

        if (writePosition >= delayLength)
            writePosition -= delayLength;

        std::array<double, 2> inputs {}, driven {};

        for (int ch = 0; ch < runChannels; ++ch)
        {
            const auto raw = ch < numChannels ? channels[ch][offset + i] : 0.0f;
            const auto in = std::isfinite (raw) ? raw : 0.0f;

            channelStates[(size_t) ch].dryDelay[(size_t) writePosition] = in;
            inputs[(size_t) ch] = (double) in * trimGain;
        }

        driven = inputs;

        // Item 39: only the mid or only the side is driven; the other gets nothing to add.
        if (midSide)
        {
            const auto m = 0.5 * (inputs[0] + inputs[1]);
            const auto sd = 0.5 * (inputs[0] - inputs[1]);
            driven = { activeChannels == midOnly ? m : 0.0, activeChannels == sideOnly ? sd : 0.0 };
        }

        // Item 37: each cut's settings for this sample; Pre filters what's driven.
        if (anyCut)
        {
            for (int c = 0; c < 2; ++c)
            {
                auto& cut = cuts[(size_t) c];

                if (! cut.running)
                    continue;

                updateCutCoefficients (c, false);
                const auto amount = cut.on.next();
                const auto steep = cut.steep.next();
                const auto post = cut.postAmount.next();

                chunkCutCoefficients[(size_t) c][(size_t) i] = cut.coefficients;
                chunkCutSteep[(size_t) c][(size_t) i] = steep;
                chunkCutPost[(size_t) c][(size_t) i] = amount * post;

                const auto pre = amount * (1.0 - post);

                for (int ch = 0; ch < runChannels; ++ch)
                {
                    const auto filtered = cut.pre[(size_t) ch].process (cut.coefficients, driven[(size_t) ch], steep, c == lowCutIndex);
                    driven[(size_t) ch] += pre * (filtered - driven[(size_t) ch]);
                }
            }
        }

        for (int ch = 0; ch < runChannels; ++ch)
        {
            auto& state = channelStates[(size_t) ch];
            const auto x = inputs[(size_t) ch];
            const auto d = driven[(size_t) ch];

            auto mid = d;

            if (lowAmount != 0.0)
            {
                auto cut = d;
                for (int k = 0; k < numSections; ++k)
                    cut = state.lowCut[(size_t) k].tick (lowCoefficients[(size_t) k], cut).high;

                mid = d + lowAmount * (cut - d);
            }

            if (highAmount != 0.0)
            {
                auto top = mid;
                for (int k = 0; k < numSections; ++k)
                    top = state.highCut[(size_t) k].tick (highCoefficients[(size_t) k], top).low;

                mid += highAmount * (top - mid);
            }

            matchedBuffer.setSample (ch, i, (float) x);
            midBuffer.setSample (ch, i, (float) mid);

            // Phase 4 Wave 2: the low band is a 48 dB/oct low-pass at Low and the high band a
            // 48 dB/oct high-pass at High, power complementary with the mid band's edges.
            if (anyOuter)
            {
                for (int band = 0; band < 2; ++band)
                {
                    if (! outerRunning[(size_t) band])
                        continue;

                    auto& outer = outerStates[(size_t) band][(size_t) ch];
                    auto y = d;

                    for (int k = 0; k < numSections; ++k)
                        y = band == lowBand ? outer.split[(size_t) k].tick (lowCoefficients[(size_t) k], y).low
                                            : outer.split[(size_t) k].tick (highCoefficients[(size_t) k], y).high;

                    outerBuffers[(size_t) band].setSample (ch, i, (float) y);
                }
            }
        }
    }

    for (int band = 0; band < 2; ++band)
    {
        if (! outerRunning[(size_t) band])
            continue;

        if (oversampling.getFactor() == off)
            saturateOuterBaseRate (band, numSamples);
        else
            saturateOuterOversampled (band, numSamples);
    }

    if (oversampling.getFactor() == off)
        processBaseRate (numSamples);
    else
        processOversampled (numSamples);

    // matchedBuffer now holds m, midBuffer holds added.
    for (int i = 0; i < numSamples; ++i)
    {
        const auto wetGain = wet.next();
        const auto dryGain = dry.next();
        const auto outputGain = output.next();
        const auto dcAmount = dcOn.next();
        const auto listenAmount = listen.next();
        const auto bypassAmount = bypass.next();
        const auto fade = oversampling.nextFade();

        // P6-SATURE-3: no %; the latency is under delayLength and i under maxChunk.
        auto readPosition = delayWritePosition + i - latency;

        if (readPosition < 0)
            readPosition += delayLength;
        else if (readPosition >= delayLength)
            readPosition -= delayLength;

        double outerAmount[2];

        for (int band = 0; band < 2; ++band)
            outerAmount[band] = outerOn[(size_t) band].next() * outerMix[(size_t) band].next();

        std::array<double, 2> addedParts {};

        for (int ch = 0; ch < runChannels; ++ch)
        {
            auto added = (double) midBuffer.getSample (ch, i);

            // Phase 4 Wave 2: each outer band's own difference, by its Mix.
            if (anyOuter)
                for (int band = 0; band < 2; ++band)
                    if (outerRunning[(size_t) band])
                        added += outerAmount[band] * (double) outerBuffers[(size_t) band].getSample (ch, i);

            addedParts[(size_t) ch] = added;
        }

        // Item 39: back from mid and side to left and right; and Channels' fade.
        if (midSide)
            addedParts = { addedParts[0] + addedParts[1], addedParts[0] - addedParts[1] };

        if (const auto fadeAmount = channelsFade.next(); fadeAmount != 1.0)
            for (auto& part : addedParts)
                part *= fadeAmount;

        // Item 37: Post filters the added part.
        if (anyCut)
        {
            for (int c = 0; c < 2; ++c)
            {
                auto& cut = cuts[(size_t) c];

                if (! cut.running)
                    continue;

                const auto post = chunkCutPost[(size_t) c][(size_t) i];

                for (int ch = 0; ch < runChannels; ++ch)
                {
                    auto& part = addedParts[(size_t) ch];
                    const auto filtered = cut.post[(size_t) ch].process (chunkCutCoefficients[(size_t) c][(size_t) i], part,
                                                                        chunkCutSteep[(size_t) c][(size_t) i], c == lowCutIndex);
                    part += post * (filtered - part);
                }
            }
        }

        // Item 38: Spread turns the harmonics (the added part minus its linear fit to the clean
        // signal) by +/- Spread x 90 degrees on each channel; the fit stays centred.
        if (spreadRunning)
        {
            // P6-SATURE-2: the angle's cos and sin only when Spread moves.
            const auto amount = spreadAmount.next();

            if (amount != spreadTurnedBy)
            {
                const auto angle = amount * 0.5 * std::numbers::pi;
                spreadCos = std::cos (angle);
                spreadSin = std::sin (angle);
                spreadTurnedBy = amount;
            }

            const auto on = spreadOn.next();
            const auto c = spreadCos, s = spreadSin;

            for (int ch = 0; ch < runChannels; ++ch)
            {
                auto& spreadState = spreadStates[(size_t) ch];
                auto& part = addedParts[(size_t) ch];
                const auto clean = (double) matchedBuffer.getSample (ch, i);

                spreadState.addedTimesClean += spreadCoefficient * (part * clean - spreadState.addedTimesClean);
                spreadState.cleanSquared += spreadCoefficient * (clean * clean - spreadState.cleanSquared);

                const auto fit = spreadState.cleanSquared > 1.0e-12 ? spreadState.addedTimesClean / spreadState.cleanSquared : 0.0;
                const auto harmonics = part - fit * clean;

                const auto a = spreadState.aDelay;
                spreadState.aDelay = spreadState.a.process (hilbertA, harmonics);
                const auto b = spreadState.b.process (hilbertB, harmonics);

                const auto turned = fit * clean + c * a + (ch == 0 ? s : -s) * b;
                part += on * (turned - part);
            }
        }

        for (int ch = 0; ch < runChannels; ++ch)
        {
            auto& state = channelStates[(size_t) ch];
            const auto added = addedParts[(size_t) ch];

            const auto blocked = added - state.dcIn + dcCoefficient * state.dcOut;
            state.dcIn = added;
            state.dcOut = blocked;

            if (ch >= numChannels)
                continue;

            const auto addedOut = added + dcAmount * (blocked - added);
            const auto matched = (double) matchedBuffer.getSample (ch, i);

            const auto normal = (matched + addedOut) * wetGain + matched * dryGain;
            const auto heard = (normal + listenAmount * (addedOut * wetGain - normal)) * outputGain;
            const auto dryIn = (double) state.dryDelay[(size_t) readPosition];

            channels[ch][offset + i] = (float) ((heard + (dryIn - heard) * bypassAmount) * fade);
        }
    }

    delayWritePosition += numSamples;

    if (delayWritePosition >= delayLength)
        delayWritePosition -= delayLength;
}

void SatureDsp::processBaseRate (int numSamples)
{
    // Oversampling Off: the curve without ADAA, so nothing lags and the matched path is the
    // input itself (docs/sature.md, "As built").
    for (int ch = 0; ch < runChannels; ++ch)
    {
        auto& state = channelStates[(size_t) ch];
        auto* mid = midBuffer.getWritePointer (ch);

        for (int i = 0; i < numSamples; ++i)
        {
            const auto& curve = chunkCurve[(size_t) i];
            const auto in = (double) mid[i];

            auto y = curve.shape (chunkDrive[(size_t) i] * in + curve.bias) - chunkDc[(size_t) i];
            y = state.tapeLoss.process (y, tapeCoefficient, chunkTape[(size_t) i]);
            y = state.tilt.process (chunkTilt[(size_t) i], y) * chunkGain[(size_t) i];

            mid[i] = (float) (y - in);
        }
    }
}

void SatureDsp::processOversampled (int numSamples)
{
    const auto ratio = oversampling.getOversamplingRatio();

    juce::dsp::AudioBlock<float> matchedBlock (matchedBuffer);
    juce::dsp::AudioBlock<float> midBlock (midBuffer);
    matchedBlock = matchedBlock.getSubsetChannelBlock (0, (size_t) runChannels).getSubBlock (0, (size_t) numSamples);
    midBlock = midBlock.getSubsetChannelBlock (0, (size_t) runChannels).getSubBlock (0, (size_t) numSamples);

    auto& matchedOversampler = oversampling.get (0);
    auto& midOversampler = oversampling.get (1);

    auto matchedUp = matchedOversampler.processSamplesUp (juce::dsp::AudioBlock<const float> (matchedBlock));
    auto midUp = midOversampler.processSamplesUp (juce::dsp::AudioBlock<const float> (midBlock));

    const auto upSamples = (int) midUp.getNumSamples();

    for (int ch = 0; ch < runChannels; ++ch)
    {
        auto& state = channelStates[(size_t) ch];

        // The matched path: a half-sample delay that lines it up with the ADAA, flat to 20 kHz.
        auto* m = matchedUp.getChannelPointer ((size_t) ch);

        for (int j = 0; j < upSamples; ++j)
        {
            for (int k = numTaps - 1; k > 0; --k)
                state.matchedHistory[(size_t) k] = state.matchedHistory[(size_t) k - 1];

            state.matchedHistory[0] = (double) m[j];

            auto sum = 0.0;
            for (int k = 0; k < numTaps; ++k)
                sum += halfDelayTaps[(size_t) k] * state.matchedHistory[(size_t) k];

            m[j] = (float) sum;
        }

        // The saturated path, minus its own linear reference (the ADAA's two-sample average), so
        // at low drive `added` is zero whatever the band filter does.
        auto* s = midUp.getChannelPointer ((size_t) ch);

        for (int j = 0; j < upSamples; ++j)
        {
            const auto i = std::min (numSamples - 1, j / ratio);
            const auto& curve = chunkCurve[(size_t) i];
            const auto in = (double) s[j];

            auto y = state.adaa.process (curve, chunkDrive[(size_t) i] * in, chunkShapeChanged[(size_t) i] && j % ratio == 0, chunkDc[(size_t) i]);
            y = state.tapeLoss.process (y, tapeCoefficient, chunkTape[(size_t) i]);
            y = state.tilt.process (chunkTilt[(size_t) i], y) * chunkGain[(size_t) i];

            const auto reference = 0.5 * (in + state.previousMid);
            state.previousMid = in;

            auto difference = y - reference;

            // Delay by the half-sample filter's whole samples, so both paths line up.
            for (int k = 0; k < addedDelaySamples; ++k)
                std::swap (difference, state.addedDelay[(size_t) k]);

            s[j] = (float) difference;
        }
    }

    matchedOversampler.processSamplesDown (matchedBlock);
    midOversampler.processSamplesDown (midBlock);
}

// Phase 4 Wave 2 (docs/sature.md): the outer bands, saturated as the mid band is, each into its
// own `added`. The mid band's code above is left as it was, so its output can't change.
void SatureDsp::saturateOuterBaseRate (int band, int numSamples)
{
    for (int ch = 0; ch < runChannels; ++ch)
    {
        auto& state = outerStates[(size_t) band][(size_t) ch];
        auto* x = outerBuffers[(size_t) band].getWritePointer (ch);

        for (int i = 0; i < numSamples; ++i)
        {
            const auto& curve = chunkCurve[(size_t) i];
            const auto in = (double) x[i];

            auto y = curve.shape (outerDrive[(size_t) band][(size_t) i] * in + curve.bias) - chunkDc[(size_t) i];
            y = state.tapeLoss.process (y, tapeCoefficient, outerTape[(size_t) band][(size_t) i]);
            y = state.tilt.process (chunkTilt[(size_t) i], y) * outerGain[(size_t) band][(size_t) i];

            x[i] = (float) (y - in);
        }
    }
}

void SatureDsp::saturateOuterOversampled (int band, int numSamples)
{
    const auto ratio = oversampling.getOversamplingRatio();

    juce::dsp::AudioBlock<float> block (outerBuffers[(size_t) band]);
    block = block.getSubsetChannelBlock (0, (size_t) runChannels).getSubBlock (0, (size_t) numSamples);

    auto& oversampler = oversampling.get (2 + band);
    auto up = oversampler.processSamplesUp (juce::dsp::AudioBlock<const float> (block));
    const auto upSamples = (int) up.getNumSamples();

    for (int ch = 0; ch < runChannels; ++ch)
    {
        auto& state = outerStates[(size_t) band][(size_t) ch];
        auto* s = up.getChannelPointer ((size_t) ch);

        for (int j = 0; j < upSamples; ++j)
        {
            const auto i = std::min (numSamples - 1, j / ratio);
            const auto& curve = chunkCurve[(size_t) i];
            const auto in = (double) s[j];

            auto y = state.adaa.process (curve, outerDrive[(size_t) band][(size_t) i] * in, chunkShapeChanged[(size_t) i] && j % ratio == 0, chunkDc[(size_t) i]);
            y = state.tapeLoss.process (y, tapeCoefficient, outerTape[(size_t) band][(size_t) i]);
            y = state.tilt.process (chunkTilt[(size_t) i], y) * outerGain[(size_t) band][(size_t) i];

            const auto reference = 0.5 * (in + state.previousIn);
            state.previousIn = in;

            auto difference = y - reference;

            for (int k = 0; k < addedDelaySamples; ++k)
                std::swap (difference, state.addedDelay[(size_t) k]);

            s[j] = (float) difference;
        }
    }

    oversampler.processSamplesDown (block);
}
