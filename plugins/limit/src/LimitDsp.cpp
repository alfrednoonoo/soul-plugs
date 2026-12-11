#include "LimitDsp.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr double smoothingMs = 20.0, switchFadeMs = 10.0;

double dbToGain (double db) noexcept
{
    return std::pow (10.0, db / 20.0);
}

float peakDb (double gain) noexcept
{
    return gain > 1.0e-10 ? (float) (20.0 * std::log10 (gain)) : -200.0f;
}
} // namespace

fancy::dsp::TruePeakLimiter::Settings LimitDsp::limiterSettings (const Targets& targets, double rate, int factor, double baseRate) noexcept
{
    using Shape = fancy::dsp::TruePeakLimiter::Shape;

    fancy::dsp::TruePeakLimiter::Settings settings;

    // The maximum window keeps the latency a whole number of base-rate samples: the core's
    // delay is the window plus its 8-sample interpolator.
    const auto baseWindow = (int) std::lround (maxLookaheadMs / 1000.0 * baseRate);
    settings.maxWindow = factor * (baseWindow + 8) - 8;
    settings.minWindow = 1;
    settings.window = std::max (1, (int) std::lround (targets.lookaheadMs / 1000.0 * rate));

    const auto releaseScale = targets.style == dense ? 0.5 : 1.0;
    const auto isSafe = targets.style == safe;
    settings.releaseMs = isSafe ? std::max (targets.releaseMs, safeReleaseFloorMs) : targets.releaseMs * releaseScale;
    settings.slowReleaseMs = std::min (8.0 * targets.releaseMs, 2000.0) * releaseScale;
    settings.autoRelease = targets.autoRelease;
    settings.linearRelease = targets.linearRelease;
    settings.link = targets.link;
    settings.shape = targets.style == punchy ? Shape::punchy : Shape::smooth;
    settings.truePeak = targets.truePeak;
    settings.alignedSamplePeak = true;
    settings.holdPendingOnReshape = targets.dspRevision >= 1;   // P6-LIMIT-1; the bands share it

    // Phase 6 round 2: revision 2's hold and latched weight (LIMIT-S1, S3); Safe's longer hold and
    // crest weight in any revision, since no older project can have chosen it (LIMIT-S5). The
    // bands share these too.
    const auto revised = targets.dspRevision >= 2;
    settings.maxHoldMs = safeHoldMs;
    settings.holdMs = isSafe ? safeHoldMs : revised ? revisedHoldMs : 0.0;
    settings.latchedWeight = isSafe || revised;
    settings.crestWeight = isSafe || (revised && crestAutoRelease);

    // Oversampled, the samples are already close together: the midpoint is enough here, and
    // the guard measures the output exactly.
    settings.interpolatorPhases = factor > 1 ? 1 : 3;

    return settings;
}

fancy::dsp::TruePeakLimiter::Settings LimitDsp::guardSettings (const Targets& targets, double baseRate) noexcept
{
    fancy::dsp::TruePeakLimiter::Settings settings;
    settings.window = settings.maxWindow = std::max (1, (int) std::lround (0.001 * baseRate));
    settings.minWindow = 1;
    settings.releaseMs = 50.0;
    settings.shape = fancy::dsp::TruePeakLimiter::Shape::smooth;
    settings.truePeak = targets.truePeak;
    settings.alignedSamplePeak = true;
    settings.interpolatorTaps = 32;   // 16 lets the dense test mix through by up to 0.2 dB
    settings.interpolatorPhases = 7;
    return settings;
}

// Phase 4 Wave 3: a band's limiter, as the final stage's at the base rate (Style, Link, the
// Lookahead window, Auto release and the curve), with the band's own Release, sample peaks only,
// and a fixed 5 ms delay, so Lookahead still doesn't change the latency.
fancy::dsp::TruePeakLimiter::Settings LimitDsp::bandSettings (const Targets& targets, int band, double baseRate) noexcept
{
    auto bandTargets = targets;
    bandTargets.releaseMs = targets.bandReleaseMs[(size_t) std::clamp (band, 0, maxBands - 1)];
    bandTargets.truePeak = false;

    auto settings = limiterSettings (bandTargets, baseRate, 1, baseRate);

    // The core's delay is the window plus its 8-sample interpolator: 5 ms in all.
    settings.maxWindow = std::max (1, (int) std::lround (bandLookaheadMs / 1000.0 * baseRate) - 8);
    settings.window = std::min (settings.window, settings.maxWindow);
    return settings;
}

std::array<double, LimitDsp::maxBands - 1> LimitDsp::sanitisedCrossovers (const Targets& targets, int bands) noexcept
{
    auto hz = targets.crossoverHz;
    fancy::dsp::sanitiseCrossovers (hz.data(), std::clamp (bands, 1, maxBands) - 1);
    return hz;
}

void LimitDsp::configureBands (const Targets& targets, bool snap) noexcept
{
    // The count in use, which a change of count reaches only after its fade.
    const auto count = std::clamp (active.bands, 2, maxBands);
    const auto hz = sanitisedCrossovers (targets, count);

    crossover.setSteep (targets.crossoverLr48);
    crossover.setBandCount (count);
    crossover.setFrequencies (hz.data(), count - 1);

    if (snap)
        crossover.snap();

    for (int band = 0; band < maxBands; ++band)
        bandLimiters[(size_t) band].setSettings (bandSettings (targets, band, rate));
}

void LimitDsp::prepare (double sampleRate)
{
    rate = sampleRate;
    guard.prepare (sampleRate, guardSettings (current, sampleRate));

    for (int index = 0; index < 4; ++index)
    {
        const auto factor = 1 << index;
        limiters[(size_t) index].prepare (sampleRate * factor, limiterSettings (current, sampleRate * factor, factor, sampleRate));
    }

    for (int stages = 1; stages <= 3; ++stages)
    {
        for (int phase = 0; phase < 2; ++phase)
        {
            const auto index = (size_t) ((stages - 1) * 2 + phase);
            const auto linear = phase == 1;

            auto oversampler = std::make_unique<Oversampler> (2);
            oversampler->setUsingIntegerLatency (true);

            for (int stage = 0; stage < stages; ++stage)
            {
                const auto transition = stage == 0 ? 0.06f : 0.12f;
                const auto stopband = -100.0f + 10.0f * (float) stage;

                oversampler->addOversamplingStage (linear ? Oversampler::filterHalfBandFIREquiripple : Oversampler::filterHalfBandPolyphaseIIR,
                                                   transition, stopband, transition, stopband);
            }

            oversampler->initProcessing ((size_t) maxChunk);
            oversamplerLatencies[index] = juce::roundToInt (oversampler->getLatencyInSamples());
            oversamplers[index] = std::move (oversampler);
        }
    }

    // Phase 4 Wave 3: the band stage.
    crossover.prepare (sampleRate, true);
    bandSignals.assign ((size_t) (maxBands * 2 * maxChunk), 0.0);

    for (int band = 0; band < maxBands; ++band)
        bandLimiters[(size_t) band].prepare (sampleRate, bandSettings (current, band, sampleRate));

    auto longest = 0;

    for (int os = osOff; os <= os8; ++os)
        for (const auto linear : { false, true })
            longest = std::max (longest, latencyFor (os, linear, maxBands));

    dryLength = longest + 1;

    for (auto& line : dryLines)
        line.assign ((size_t) dryLength, 0.0f);

    auto removedSize = 1;

    while (removedSize < longest + maxChunk + 1)
        removedSize <<= 1;

    removedMask = removedSize - 1;

    for (auto& line : removedLines)
        line.assign ((size_t) removedSize, 0.0f);

    ceilingLine.assign ((size_t) removedSize, 1.0);

    for (auto& buffer : scratch)
        buffer.assign ((size_t) maxChunk, 0.0f);

    loudness.prepare (sampleRate);

    for (auto* smoother : { &inputGain, &ceilingGain, &outputGain, &bypassMix, &clipCeiling, &clipShape })
        smoother->setTime (smoothingMs, sampleRate);

    switchGain.setTime (switchFadeMs / 5.0, sampleRate);

    // Phase 4 Wave 1: the DC filter, a first-order high-pass at 5 Hz.
    dcCoefficient = std::exp (-2.0 * juce::MathConstants<double>::pi * 5.0 / sampleRate);

    active = { current.oversampling, current.linearPhase, current.bands };
    reset();
}

int LimitDsp::latencyFor (int oversamplingIndex, bool linearPhase, int bands) const noexcept
{
    const auto factor = 1 << oversamplingIndex;
    const auto core = limiters[(size_t) oversamplingIndex].getLatencySamples() / factor + guard.getLatencySamples() + bandLatencyFor (bands);

    if (oversamplingIndex == osOff)
        return core;

    return core + oversamplerLatencies[(size_t) ((oversamplingIndex - 1) * 2 + (linearPhase ? 1 : 0))];
}

LimitDsp::Oversampler* LimitDsp::oversamplerFor (const Active& a) const noexcept
{
    if (a.oversampling == osOff)
        return nullptr;

    return oversamplers[(size_t) ((a.oversampling - 1) * 2 + (a.linearPhase ? 1 : 0))].get();
}

void LimitDsp::reset()
{
    for (auto& limiter : limiters)
        limiter.reset();

    guard.reset();

    for (auto& oversampler : oversamplers)
        if (oversampler != nullptr)
            oversampler->reset();

    for (auto& line : dryLines)
        std::fill (line.begin(), line.end(), 0.0f);

    dryPosition = 0;
    holdOffSamples = 0;

    crossover.reset();

    for (auto& limiter : bandLimiters)
        limiter.reset();

    for (auto& line : removedLines)
        std::fill (line.begin(), line.end(), 0.0f);

    removedPosition = 0;

    for (auto& value : bandReductions)
        value.store (0.0f, std::memory_order_relaxed);

    noiseState = 0x2545f491u;
    dcInput.fill (0.0);
    dcOutput.fill (0.0);
    dcWasOn = false;

    for (auto& error : ditherError)
        error.fill (0.0);

    loudness.requestReset();
    truePeakMeter.requestReset();

    ceilingPosition = 0;
    snapToTargets (current);
}

void LimitDsp::snapToTargets (const Targets& targets) noexcept
{
    current = targets;
    active = { targets.oversampling, targets.linearPhase, targets.bands };

    const auto margin = targets.truePeak ? dbToGain (-truePeakMarginDb) : 1.0;
    inputGain.snapTo (dbToGain (-targets.thresholdDb));
    ceilingGain.snapTo (dbToGain (targets.ceilingDb) * margin);
    std::fill (ceilingLine.begin(), ceilingLine.end(), ceilingGain.getCurrent());   // P6-LIMIT-7: the past at this ceiling
    outputGain.snapTo (outputTargetFor (targets));
    bypassMix.snapTo (targets.bypass ? 1.0 : 0.0);
    switchGain.snapTo (1.0);
    clipCeiling.snapTo (dbToGain (12.0 - std::clamp (targets.clipAmountDb, 0.0, 12.0)));
    clipShape.snapTo (std::clamp (targets.clipShape, 0.0, 1.0));

    const auto factor = 1 << active.oversampling;
    limiterFor (active).setSettings (limiterSettings (targets, rate * factor, factor, rate));
    guard.setSettings (guardSettings (targets, rate));
    configureBands (targets, true);
}

void LimitDsp::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    for (int start = 0; start < numSamples; start += maxChunk)
    {
        float* pieces[2] { channels[0] + start, numChannels > 1 ? channels[1] + start : nullptr };
        processChunk (pieces, numChannels, std::min (maxChunk, numSamples - start));
    }
}

double LimitDsp::ditherSample (int channel, double x) noexcept
{
    if (current.dither == ditherOff)
        return x;

    const auto bits = current.dither <= dither16Shaped ? 16 : 24;
    const auto shaped = current.dither == dither16Shaped || current.dither == dither24Shaped;
    const auto lsb = std::ldexp (1.0, 1 - bits);

    const auto random = [this]
    {
        noiseState ^= noiseState << 13;
        noiseState ^= noiseState >> 17;
        noiseState ^= noiseState << 5;
        return (double) noiseState / 4294967296.0;
    };

    // TPDF, +-1 LSB. Shaped: second-order error feedback, (1 - z^-1)^2, pushing the noise up.
    auto& error = ditherError[(size_t) channel];
    const auto wanted = shaped ? x - (2.0 * error[0] - error[1]) : x;
    const auto noise = (random() + random() - 1.0) * lsb;
    const auto quantised = std::round ((wanted + noise) / lsb) * lsb;

    if (shaped)
    {
        error[1] = error[0];
        error[0] = quantised - wanted;
    }

    return quantised;
}

void LimitDsp::processChunk (float* const* channels, int numChannels, int numSamples) noexcept
{
    const auto settings = current;
    const auto revised = settings.dspRevision >= 1;   // Phase 6, P6-CORE-1: P6-LIMIT-4 and 7
    auto* left = channels[0];
    auto* right = numChannels > 1 ? channels[1] : nullptr;

    // A change of oversampling fades out, swaps and fades back in once the delays have refilled.
    if (isSwitching())
    {
        switchGain.setTarget (0.0);

        if (switchGain.isSettled())
        {
            active = { settings.oversampling, settings.linearPhase, settings.bands };

            if (auto* oversampler = oversamplerFor (active))
                oversampler->reset();

            limiterFor (active).reset();

            // Phase 4 Wave 3: the bands start from rest, at the new count.
            crossover.reset();
            configureBands (settings, true);

            for (auto& bandLimiter : bandLimiters)
                bandLimiter.reset();

            for (auto& line : removedLines)
                std::fill (line.begin(), line.end(), 0.0f);

            for (auto& line : dryLines)
                std::fill (line.begin(), line.end(), 0.0f);

            holdOffSamples = getLatencySamples();
        }
    }
    else if (holdOffSamples <= 0)
    {
        switchGain.setTarget (1.0);
    }

    const auto factor = 1 << active.oversampling;
    auto& limiter = limiterFor (active);
    limiter.setSettings (limiterSettings (settings, rate * factor, factor, rate));
    guard.setSettings (guardSettings (settings, rate));

    const auto margin = settings.truePeak ? dbToGain (-truePeakMarginDb) : 1.0;
    inputGain.setTarget (dbToGain (-settings.thresholdDb));
    ceilingGain.setTarget (dbToGain (settings.ceilingDb) * margin);
    outputGain.setTarget (outputTargetFor (settings));
    bypassMix.setTarget (settings.bypass ? 1.0 : 0.0);
    clipCeiling.setTarget (dbToGain (12.0 - std::clamp (settings.clipAmountDb, 0.0, 12.0)));
    clipShape.setTarget (std::clamp (settings.clipShape, 0.0, 1.0));

    // 1. Into the limiter's scale: the signal pushed up by -Threshold, over the ceiling's gain.
    std::array<double, maxChunk> ceilings {}, inputs {};
    std::array<float, maxChunk> reductions {};
    std::array<double, maxChunk> clipCeilings {};   // Phase 4 Wave 2
    std::array<double, maxChunk> clipShapes {};     // Phase 6 round 2
    std::array<double, maxChunk> clipRatios {};     // P6-LIMIT-3: the most the clipper took, as a ratio
    auto* a = scratch[0].data();
    auto* b = scratch[1].data();

    // Phase 4 Wave 1: the DC filter, before everything. Switched on, it starts from rest.
    if (settings.dcFilter && ! dcWasOn)
    {
        dcInput.fill (0.0);
        dcOutput.fill (0.0);
    }

    dcWasOn = settings.dcFilter;

    const auto blockDc = [this] (int channel, double x)
    {
        const auto y = x - dcInput[(size_t) channel] + dcCoefficient * dcOutput[(size_t) channel];
        dcInput[(size_t) channel] = x;
        dcOutput[(size_t) channel] = y;
        return y;
    };

    if (oversResetRequested.exchange (false, std::memory_order_relaxed))
        overs.store (0, std::memory_order_relaxed);

    auto oversHere = 0;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto gain = inputGain.next();
        const auto ceiling = ceilingGain.next();
        auto inLeft = (double) left[i];
        auto inRight = right != nullptr ? (double) right[i] : (double) left[i];

        if (settings.dcFilter)
        {
            inLeft = blockDc (0, inLeft);
            inRight = blockDc (1, inRight);
        }

        const auto l = inLeft * gain, r = inRight * gain;

        ceilings[(size_t) i] = ceiling;
        ceilingLine[(size_t) ((ceilingPosition + i) & removedMask)] = ceiling;
        inputs[(size_t) i] = std::max (std::abs (l), std::abs (r));
        a[i] = (float) (l / ceiling);
        b[i] = (float) (r / ceiling);
        reductions[(size_t) i] = 1.0f;
        clipCeilings[(size_t) i] = clipCeiling.next();
        clipShapes[(size_t) i] = clipShape.next();
        clipRatios[(size_t) i] = 0.0;
    }

    // Phase 4 Wave 3: the bands, each limited on its own at the base rate, then summed. One band
    // skips this, so the output is as before.
    const auto multiband = active.bands > 1;

    if (multiband)
    {
        configureBands (settings, false);
        processBands (a, b, numSamples, settings.listen);
    }

    // 2. The limiter, at the oversampled rate. Listen keeps what it takes away instead.
    const auto limit = [&] (float& l, float& r, int baseIndex)
    {
        double x = l, y = r;
        double delayed[2];

        // Phase 4 Wave 2: the soft clipper, at the limiter's rate, before it.
        if (settings.clip)
        {
            const auto clipAt = clipCeilings[(size_t) baseIndex];
            const auto before = std::max (std::abs (x), std::abs (y));
            const auto shape = clipShapes[(size_t) baseIndex];
            x = softClip (x, clipAt, shape);
            y = softClip (y, clipAt, shape);
            const auto after = std::max (std::abs (x), std::abs (y));

            if (before > after && after > 0.0)
                clipRatios[(size_t) baseIndex] = std::max (clipRatios[(size_t) baseIndex], before / after);
        }

        limiter.process (x, y, 1.0, delayed);

        if (settings.listen)
        {
            x = delayed[0] - x;
            y = delayed[1] - y;
        }

        l = (float) x;
        r = (float) y;

        const auto gain = (float) std::min (limiter.getLastGain (0), limiter.getLastGain (1));
        reductions[(size_t) baseIndex] = std::min (reductions[(size_t) baseIndex], gain);
    };

    if (auto* oversampler = oversamplerFor (active))
    {
        float* pointers[2] { a, b };
        juce::dsp::AudioBlock<float> block (pointers, 2, (size_t) numSamples);
        auto up = oversampler->processSamplesUp (block);
        auto* upLeft = up.getChannelPointer (0);
        auto* upRight = up.getChannelPointer (1);

        for (size_t j = 0; j < up.getNumSamples(); ++j)
            limit (upLeft[j], upRight[j], (int) j / factor);

        oversampler->processSamplesDown (block);
    }
    else
    {
        for (int i = 0; i < numSamples; ++i)
            limit (a[i], b[i], i);
    }

    // 3. The true-peak guard, back to the ceiling's scale, the final clip at Ceiling, then the meters.
    // Phase 4 Wave 3: with bands, Listen adds what they took away, delayed to meet the final stage's.
    const auto removedDelay = getLatencySamples() - bandLatencyFor (active.bands);

    for (int i = 0; i < numSamples; ++i)
    {
        double l = a[i], r = b[i];
        guard.process (l, r, settings.listen ? 0.0 : 1.0);

        if (multiband && settings.listen)
        {
            const auto at = (size_t) ((removedPosition + i - removedDelay) & removedMask);
            l += (double) removedLines[0][at];
            r += (double) removedLines[1][at];
        }

        a[i] = (float) l;
        b[i] = (float) r;

        const auto gain = (float) std::min (guard.getLastGain (0), guard.getLastGain (1));
        reductions[(size_t) i] = std::min (reductions[(size_t) i], settings.listen ? 1.0f : gain);
    }

    auto smallestGain = 1.0f;
    const auto latency = getLatencySamples();
    const auto columnLength = std::max (1, (int) (historySeconds * rate / historyColumns.load (std::memory_order_relaxed)));

    for (int i = 0; i < numSamples; ++i)
    {
        // P6-LIMIT-7 (revision 1): this output came in `latency` samples ago, divided by the
        // ceiling of that moment, so it goes back by the same one.
        const auto applied = revised ? ceilingLine[(size_t) ((ceilingPosition + i - latency) & removedMask)] : ceilings[(size_t) i];
        const auto ceiling = applied / margin;
        auto l = (double) a[i] * applied;
        auto r = (double) b[i] * applied;

        if (! settings.listen)
        {
            if (std::abs (l) > ceiling || std::abs (r) > ceiling)
                ++oversHere;

            l = std::clamp (l, -ceiling, ceiling);
            r = std::clamp (r, -ceiling, ceiling);
        }

        a[i] = (float) l;
        b[i] = (float) r;

        const auto output = std::max (std::abs (l), std::abs (r));
        smallestGain = std::min (smallestGain, reductions[(size_t) i]);

        // History columns, at the base rate, in dB once per column (P6-LIMIT-3).
        columnInput = std::max (columnInput, inputs[(size_t) i]);
        columnOutput = std::max (columnOutput, output);
        columnGain = std::min (columnGain, reductions[(size_t) i]);
        columnClipRatio = std::max (columnClipRatio, clipRatios[(size_t) i]);

        if (++columnFill >= columnLength)
        {
            const auto clipDb = columnClipRatio > 0.0 ? std::max (0.0f, (float) (20.0 * std::log10 (columnClipRatio))) : 0.0f;
            pushHistory (std::max (-200.0f, peakDb (columnInput)), std::max (-200.0f, peakDb (columnOutput)), std::max (0.0f, -peakDb (columnGain)), clipDb);
            columnInput = columnOutput = columnClipRatio = 0.0;
            columnGain = 1.0f;
            columnFill = 0;
        }
    }

    loudness.process (a, b, numSamples);
    truePeakMeter.process (a, b, numSamples);

    if (oversHere > 0)
        overs.fetch_add (oversHere, std::memory_order_relaxed);

    const auto reductionDb = -peakDb (smallestGain);
    auto shown = reduction.load (std::memory_order_relaxed);

    while (reductionDb > shown && ! reduction.compare_exchange_weak (shown, reductionDb, std::memory_order_relaxed))
    {
    }

    // 4. Dither, the Output knob, the oversampling fade and bypass against the delayed dry signal.
    // P6-LIMIT-4 (revision 1): dither last, after the Output knob and the fade, so the output
    // stays on its grid. Revision 0 scales the dithered signal.
    for (int i = 0; i < numSamples; ++i)
    {
        const auto fade = switchGain.next();
        const auto out = outputGain.next();
        const auto bypass = bypassMix.next();

        // P6-LIMIT-5: wrapped by comparison (latency < dryLength), not %.
        auto readPosition = dryPosition + dryLength - latency;

        if (readPosition >= dryLength)
            readPosition -= dryLength;

        const float dry[2] { dryLines[0][(size_t) readPosition], dryLines[1][(size_t) readPosition] };

        dryLines[0][(size_t) dryPosition] = left[i];
        dryLines[1][(size_t) dryPosition] = right != nullptr ? right[i] : left[i];

        if (++dryPosition == dryLength)
            dryPosition = 0;

        const auto wetLeft = revised ? ditherSample (0, (double) a[i] * out * fade) : ditherSample (0, (double) a[i]) * out * fade;
        const auto wetRight = revised ? ditherSample (1, (double) b[i] * out * fade) : ditherSample (1, (double) b[i]) * out * fade;

        // Bypass sends the dry signal at its own level, with no fade during a switch.
        left[i] = (float) (wetLeft + ((double) dry[0] - wetLeft) * bypass);

        if (right != nullptr)
            right[i] = (float) (wetRight + ((double) dry[1] - wetRight) * bypass);

        if (holdOffSamples > 0)
            --holdOffSamples;
    }

    if (multiband)
        removedPosition = (removedPosition + numSamples) & removedMask;

    ceilingPosition = (ceilingPosition + numSamples) & removedMask;
}

// Phase 4 Wave 3: split, limit each band 3 dB under the ceiling (1 in this scale), and sum, in
// place. With Listen, what the bands took away goes to the removed lines, at removedPosition.
void LimitDsp::processBands (float* a, float* b, int numSamples, bool listen) noexcept
{
    const auto count = active.bands;
    constexpr auto stride = maxChunk;
    auto* signals = bandSignals.data();

    crossover.process (a, b, signals, stride, numSamples);

    // Phase 6 round 2 (LIMIT-10): coupled, the bands work to the ceiling itself, each given the
    // share of the cut the sum needs.
    const auto coupled = current.coupled;
    const auto headroom = coupled ? 1.0 : dbToGain (-bandHeadroomDb);
    const auto push = 1.0 / headroom;
    std::array<float, maxBands> smallest;
    smallest.fill (1.0f);

    for (int i = 0; i < numSamples; ++i)
    {
        double sumLeft = 0.0, sumRight = 0.0, inLeft = 0.0, inRight = 0.0;
        std::array<double, maxBands> required;
        required.fill (-1.0);

        if (coupled)
        {
            std::array<double, maxBands> magnitudes {};
            double fullLeft = 0.0, fullRight = 0.0;

            for (int band = 0; band < count; ++band)
            {
                const auto l = signals[(band * 2) * stride + i], r = signals[(band * 2 + 1) * stride + i];
                magnitudes[(size_t) band] = std::max (std::abs (l), std::abs (r));
                fullLeft += l;
                fullRight += r;
            }

            coupledGains (magnitudes.data(), count, std::max (std::abs (fullLeft), std::abs (fullRight)), required.data());
        }

        for (int band = 0; band < count; ++band)
        {
            auto& limiter = bandLimiters[(size_t) band];
            auto l = signals[(band * 2) * stride + i] * push;
            auto r = signals[(band * 2 + 1) * stride + i] * push;
            double delayed[2];

            limiter.process (l, r, 1.0, delayed, required[(size_t) band]);

            sumLeft += l * headroom;
            sumRight += r * headroom;
            inLeft += delayed[0] * headroom;
            inRight += delayed[1] * headroom;

            smallest[(size_t) band] = std::min (smallest[(size_t) band], (float) std::min (limiter.getLastGain (0), limiter.getLastGain (1)));
        }

        if (listen)
        {
            const auto at = (size_t) ((removedPosition + i) & removedMask);
            removedLines[0][at] = (float) (inLeft - sumLeft);
            removedLines[1][at] = (float) (inRight - sumRight);
        }

        a[i] = (float) sumLeft;
        b[i] = (float) sumRight;
    }

    for (int band = 0; band < count; ++band)
    {
        const auto reductionDb = -peakDb (smallest[(size_t) band]);
        auto& slot = bandReductions[(size_t) band];
        auto shown = slot.load (std::memory_order_relaxed);

        while (reductionDb > shown && ! slot.compare_exchange_weak (shown, reductionDb, std::memory_order_relaxed))
        {
        }
    }
}

double LimitDsp::softClip (double x, double ceiling, double shape) noexcept
{
    if (shape <= 0.0)
        return softClip (x, ceiling);

    const auto a = std::abs (x);

    if (shape >= 1.0)
        return x < 0.0 ? -std::min (a, ceiling) : std::min (a, ceiling);

    const auto knee = ceiling * std::pow (10.0, -6.0 * (1.0 - shape) / 20.0);

    if (a <= knee)
        return x;

    const auto span = 2.0 * (ceiling - knee);
    const auto y = a < knee + span ? a - (a - knee) * (a - knee) / (2.0 * span) : ceiling;
    return x < 0.0 ? -y : y;
}

void LimitDsp::coupledGains (const double* magnitudes, int count, double sum, double* gains) noexcept
{
    auto total = 0.0;

    for (int b = 0; b < count; ++b)
    {
        gains[b] = 1.0;
        total += magnitudes[b];
    }

    if (sum <= 1.0 || total <= 0.0)
        return;

    // What the bands may keep together: the sum's own cut, applied to their magnitudes.
    const auto allowed = total / sum;

    // Water-filling: the level T where the bands' magnitudes, each capped at T, add up to that.
    std::array<double, maxBands> sorted {};
    std::copy (magnitudes, magnitudes + count, sorted.begin());
    std::sort (sorted.begin(), sorted.begin() + count);

    auto below = 0.0;
    auto level = sorted[(size_t) count - 1];

    for (int k = 0; k < count; ++k)
    {
        const auto candidate = (allowed - below) / (double) (count - k);

        if (candidate <= sorted[(size_t) k])
        {
            level = candidate;
            break;
        }

        below += sorted[(size_t) k];
    }

    for (int b = 0; b < count; ++b)
        if (magnitudes[b] > level)
            gains[b] = level / magnitudes[b];
}

double LimitDsp::softClip (double x, double ceiling) noexcept
{
    const auto knee = ceiling * 0.5011872336272722;   // 6 dB under
    const auto a = std::abs (x);

    if (a <= knee)
        return x;

    const auto span = 2.0 * (ceiling - knee);
    const auto y = a < knee + span ? a - (a - knee) * (a - knee) / (2.0 * span) : ceiling;
    return x < 0.0 ? -y : y;
}

void LimitDsp::pushHistory (float inputDb, float outputDb, float reductionDb, float clipDb) noexcept
{
    const auto write = historyWrite.load (std::memory_order_relaxed);
    history[(size_t) write] = { inputDb, outputDb, reductionDb, clipDb };
    historyWrite.store ((write + 1) % historyCapacity, std::memory_order_release);
}

int LimitDsp::popHistory (HistoryColumn* destination, int maxColumns) noexcept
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

// The Output knob's gain, and with Gain lock on, the output turned down by as much as Threshold
// has been pushed past the reference (Decision 1 A).
double LimitDsp::outputTargetFor (const Targets& targets) const noexcept
{
    if (! targets.gainLock)
        return targets.outputGain;

    return targets.outputGain * dbToGain (targets.thresholdDb - targets.gainLockRefDb);
}
