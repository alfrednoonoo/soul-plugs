#include "TsDsp.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace
{
constexpr double smoothingMs = 20.0, switchFadeMs = 5.0;
constexpr double butterworthQ = 0.70710678118654752;
constexpr double sidechainSilentDb = -90.0, mainActiveDb = -60.0, sidechainWarningSeconds = 2.0;
constexpr double holdRearm = 0.9998848773724686;   // P6-TS-1: 0.001 dB under the held peak

double coefficient (double ms, double rate) noexcept
{
    return 1.0 - std::exp (-1.0 / std::max (1.0e-9, ms * 0.001 * rate));
}

double sanitise (float sample) noexcept
{
    return std::isfinite (sample) ? (double) sample : 0.0;
}

double toDb (double gain) noexcept
{
    return 20.0 * std::log10 (std::max (gain, 1.0e-10));
}

int nextPowerOfTwo (int value) noexcept
{
    auto size = 1;

    while (size < value)
        size <<= 1;

    return size;
}
} // namespace

TsDsp::TsDsp() = default;

double TsDsp::softClip (double x) noexcept
{
    constexpr double ceiling = 1.0, knee = 0.5011872336272722;   // 6 dB under
    const auto a = std::abs (x);

    if (a <= knee)
        return x;

    const auto span = 2.0 * (ceiling - knee);
    const auto y = a < knee + span ? a - (a - knee) * (a - knee) / (2.0 * span) : ceiling;
    return x < 0.0 ? -y : y;
}

double TsDsp::softerClip (double x) noexcept
{
    constexpr double ceiling = 1.0, knee = 0.5011872336272722;   // 6 dB under, as Standard
    const auto a = std::abs (x);

    if (a <= knee)
        return x;

    const auto span = 3.0 * (ceiling - knee);   // flat from knee + 3 (1 - knee), +6.0 dBFS
    auto y = ceiling;

    if (a < knee + span)
    {
        const auto rest = 1.0 - (a - knee) / span;
        y = knee + (ceiling - knee) * (1.0 - rest * rest * rest);
    }

    return x < 0.0 ? -y : y;
}

void TsDsp::prepare (double sampleRate)
{
    rate = sampleRate;

    for (int i = 0; i < 2; ++i)
    {
        oversamplers[(size_t) i] = std::make_unique<Oversampler> (2, (size_t) (i + 1), Oversampler::filterHalfBandPolyphaseIIR, true, true);
        oversamplers[(size_t) i]->initProcessing ((size_t) maxChunk);
        oversamplerLatency[(size_t) i] = juce::roundToInt (oversamplers[(size_t) i]->getLatencyInSamples());

        // P6-TS-6: the same kind, for Dry.
        dryOversamplers[(size_t) i] = std::make_unique<Oversampler> (2, (size_t) (i + 1), Oversampler::filterHalfBandPolyphaseIIR, true, true);
        dryOversamplers[(size_t) i]->initProcessing ((size_t) maxChunk);
    }

    const auto longest = (int) std::ceil (lookaheadMs.back() * 0.001 * rate) + oversamplerLatency[1] + maxChunk + 8;
    ringSize = nextPowerOfTwo (longest);
    ringMask = ringSize - 1;

    for (auto& ring : audioRing)
        ring.assign ((size_t) ringSize, 0.0f);

    for (auto* smoother : { &attack, &sustain, &pump, &highpassBlend, &lowpassBlend, &wet, &dry, &output, &focusLog2Hz, &focusBlend })
        smoother->setTime (smoothingMs, rate);

    bypass.setTime (10.0, rate);
    listen.setTime (10.0, rate);
    switchGain.setTime (switchFadeMs / 5.0, rate);

    lastSpeedMs = lastLengthMs = -1.0;
    snapToTargets (current);
}

void TsDsp::clearDelays() noexcept
{
    for (auto& ring : audioRing)
        std::fill (ring.begin(), ring.end(), 0.0f);

    for (auto& oversampler : oversamplers)
        if (oversampler != nullptr)
            oversampler->reset();

    for (auto& oversampler : dryOversamplers)
        if (oversampler != nullptr)
            oversampler->reset();

    matchedDryRunning = false;
}

void TsDsp::reset()
{
    clearDelays();

    for (auto& detector : detectors)
        detector.reset();

    for (auto& follower : followers)
        follower = Follower {};

    // Every detector state is cleared: the two are the same (P6-TS-4), and the cuts start from rest.
    detectorsInSync = true;
    highpassRested = lowpassRested = false;

    for (int ch = 0; ch < 2; ++ch)
        focusX[ch] = focusY[ch] = 0.0;

    silentSidechainSeconds = 0.0;
    sidechainMissing.store (false, std::memory_order_relaxed);
}

void TsDsp::snapToTargets (const Targets& targets) noexcept
{
    current = targets;
    active = { std::clamp (targets.lookahead, 0, numLookaheads - 1), targets.clip, std::clamp (targets.oversampling, (int) osOff, (int) os4) };
    holdOffSamples = 0;

    attack.snapTo (targets.attackDb);
    sustain.snapTo (targets.sustainDb);
    pump.snapTo (targets.pump);
    highpassBlend.snapTo (targets.highpassOn ? 1.0 : 0.0);
    lowpassBlend.snapTo (targets.lowpassOn ? 1.0 : 0.0);
    wet.snapTo (targets.wetGain);
    dry.snapTo (targets.dryGain);
    output.snapTo (targets.outputGain);
    bypass.snapTo (targets.bypass ? 1.0 : 0.0);
    listen.snapTo (targets.listen ? 1.0 : 0.0);
    switchGain.snapTo (1.0);
    focusLog2Hz.snapTo (std::log2 (std::max (targets.attackFocusHz, 20.0)));
    focusBlend.snapTo (targets.attackFocusHz > 0.0 ? 1.0 : 0.0);

    updateCoefficients();
    reset();
}

int TsDsp::latencyFor (int lookahead, bool clip, int oversampling) const noexcept
{
    const auto look = (int) std::lround (lookaheadMs[(size_t) std::clamp (lookahead, 0, numLookaheads - 1)] * 0.001 * rate);
    return look + (clip && oversampling != osOff ? oversamplerLatency[(size_t) (std::clamp (oversampling, 1, 2) - 1)] : 0);
}

void TsDsp::updateCoefficients() noexcept
{
    if (current.speedMs != lastSpeedMs || current.lengthMs != lastLengthMs)
    {
        lastSpeedMs = current.speedMs;
        lastLengthMs = current.lengthMs;

        envelopeRelease = coefficient (10.0, rate);
        fastAttack = coefficient (0.1, rate);
        fastRelease = coefficient (20.0, rate);
        slowAttack = coefficient (std::clamp (current.speedMs, 1.0, 50.0), rate);
        slowRelease = coefficient (20.0, rate);
        peakFall = 6.0 / rate;
        lengthSamples = std::max (1.0, std::clamp (current.lengthMs, 20.0, 1000.0) * 0.001 * rate);
        holdSamples = (int) std::lround (envelopeHoldMs * 0.001 * rate);   // P6-TS-1
        letGoPerSample = 1.0 / std::max (1.0, 0.001 * rate);                // P6-TS-S1: 1 ms
    }

    const auto limit = 0.45 * rate;
    highpassCoefficients.set (std::min (std::max (current.highpassHz, 10.0), limit), butterworthQ, rate);
    lowpassCoefficients.set (std::min (std::max (current.lowpassHz, 10.0), limit), butterworthQ, rate);
}

// One follower's gain in dB for this sample (docs/ts.md, "Engine"), with its attack part.
TsDsp::FollowerGain TsDsp::gainDbFor (Follower& f, double x, double attackDb, double sustainDb, double pumpAmount, bool revision2,
                                      bool& hitStarted) noexcept
{
    if (! revision2)
    {
        f.envelope = x > f.envelope ? x : f.envelope + (x - f.envelope) * envelopeRelease;
    }
    else if (x >= f.envelope * holdRearm)
    {
        // P6-TS-1: the peak holds 25 ms before the release, so the envelope doesn't follow a low
        // note's waveform. A peak within 0.001 dB under the held one restarts the hold too: a
        // low note's sampled peaks differ by a rounding error or a sampling step (as Comp's and
        // MultiComp's holds, round 2).
        f.envelope = std::max (x, f.envelope);
        f.holdLeft = holdSamples;
    }
    else if (f.holdLeft > 0)
    {
        --f.holdLeft;
    }
    else
    {
        f.envelope = f.envelope + (x - f.envelope) * envelopeRelease;
    }

    const auto level = toDb (f.envelope);

    f.fast += (level > f.fast ? fastAttack : fastRelease) * (level - f.fast);
    f.slow += (level > f.slow ? slowAttack : slowRelease) * (level - f.slow);
    f.peak = std::max (level, f.peak - peakFall);

    const auto span = 12.0 - 9.0 * std::clamp (current.sensitivity, 0.0, 1.0);
    const auto deadband = std::max (0.0, current.deadbandDb);
    const auto floorFade = std::clamp ((level - floorDb) / 10.0, 0.0, 1.0);

    const auto a = std::clamp ((f.fast - f.slow - deadband) / span, 0.0, 1.0) * floorFade;

    if (a > 0.0)
    {
        if (! f.inHit)
            hitStarted = true;

        f.inHit = true;
        f.since = 0;
    }
    else
    {
        f.inHit = false;
        ++f.since;
    }

    // Sustain acts from the hit until Length, in Contour's shape (Decisions 1 and 3 A).
    // P6-TS-3: past Length every Contour's window is exactly 0, and with Sustain at 0 the term is a
    // zero either way, so the window isn't worked out (a zero's sign changes nothing here: the sum
    // is only compared with 0 and used where it isn't 0).
    const auto u = std::min (1.0, (double) f.since / lengthSamples);
    const auto held = revision2 && negativeSustainHeld && sustainDb < 0.0;
    auto s = 0.0;

    if (u < 1.0 && sustainDb != 0.0 && ! held)
    {
        const auto window = current.contour == sharp ? std::exp (-5.0 * u) * (1.0 - u)
                          : current.contour == smooth ? 0.5 + 0.5 * std::cos (std::numbers::pi * u)
                                                      : 1.0 - u;

        s = std::clamp ((f.peak - f.fast - deadband) / span, 0.0, 1.0) * window * floorFade;
    }

    f.pump = std::max (f.pump * (1.0 - 1.0 / lengthSamples), a);

    if (! revision2)
        return { attackDb * a + sustainDb * s - pumpAmount * 12.0 * f.pump * (1.0 - a), attackDb * a };

    // P6-TS-S1 (revision 2): a negative Sustain never lets the tail rise. The lowest fast level
    // since the hit tells a sound coming in without a hit (6 dB over it), which the cut lets go of
    // over Length.
    f.trough = a > 0.0 ? f.fast : std::min (f.trough, f.fast);
    const auto growing = f.fast > f.trough + growingAgainDb;

    if (negativeSustainHeld)
    {
        // B: the decay's depth, held, so the tail decays at its own rate, Sustain dB lower. At a
        // hit it lets go to the depth over 1 ms. Kept at any Sustain, ready when it turns negative.
        const auto depth = std::clamp ((f.peak - f.fast - deadband) / span, 0.0, 1.0) * floorFade;

        if (a > 0.0)
            f.cut = std::max (depth, f.cut - letGoPerSample);
        else if (growing)
            f.cut = std::max (0.0, f.cut - 1.0 / lengthSamples);
        else
            f.cut = std::max (depth, f.cut);

        if (held)
            s = f.cut;
    }

    auto sustainPart = sustainDb * s;

    // A: between hits the cut lets go no faster than the level falls (|Sustain| over Length once
    // the sound grows again).
    if (! negativeSustainHeld && sustainDb < 0.0 && f.since > 0)
        sustainPart = std::min (sustainPart, f.lastSustainDb + (growing ? -sustainDb / lengthSamples : std::max (0.0, f.lastFast - f.fast)));

    f.lastSustainDb = sustainPart;
    f.lastFast = f.fast;

    const auto attackPart = attackDb * a;
    return { attackPart + sustainPart - pumpAmount * 12.0 * f.pump * (1.0 - a), attackPart };
}

void TsDsp::process (float* const* channels, int numChannels, const float* const* sidechain, int numSidechain, int numSamples) noexcept
{
    numChannels = std::clamp (numChannels, 0, 2);
    numSidechain = sidechain != nullptr ? std::clamp (numSidechain, 0, 2) : 0;

    if (numChannels == 0)
        return;

    for (int done = 0; done < numSamples;)
    {
        const auto chunk = std::min (numSamples - done, maxChunk);
        processChunk (channels, numChannels, sidechain, numSidechain, done, chunk);
        done += chunk;
    }
}

// The detector's cuts. Revision 1 (P6-CORE-8) doesn't run a cut whose blend is exactly 0, which
// leaves the output as it was; the cut restarts from rest when its blend leaves 0 (processChunk).
double TsDsp::filterDetector (fancy::dsp::DetectorFilter& detector, double in, double highBlend, double lowBlend, bool revised) noexcept
{
    if (! revised)
        return detector.filter (in, highpassCoefficients, lowpassCoefficients, highBlend, lowBlend);

    const auto afterHighPass = highBlend == 0.0 ? in : in + (detector.highPass.tick (highpassCoefficients, in).high - in) * highBlend;

    if (lowBlend == 0.0)
        return afterHighPass;

    return afterHighPass + (detector.lowPass.tick (lowpassCoefficients, afterHighPass).low - afterHighPass) * lowBlend;
}

void TsDsp::processChunk (float* const* channels, int numChannels, const float* const* sidechain, int numSidechain, int offset, int numSamples) noexcept
{
    const auto settings = current;
    const auto revised = settings.dspRevision >= 1;   // Phase 6, P6-CORE-1: P6-TS-5
    const auto revision2 = settings.dspRevision >= 2;  // Phase 6 round 2: P6-TS-1, 6 and S1
    const Active wanted { std::clamp (settings.lookahead, 0, numLookaheads - 1), settings.clip, std::clamp (settings.oversampling, (int) osOff, (int) os4) };

    // A change of latency fades out, swaps and fades back in, as a deliberate setting.
    if (wanted.lookahead != active.lookahead || wanted.clip != active.clip || wanted.oversampling != active.oversampling)
    {
        switchGain.setTarget (0.0);

        if (switchGain.isSettled())
        {
            active = wanted;
            clearDelays();
            holdOffSamples = latencyFor (active);
        }
    }
    else if (holdOffSamples <= 0)
    {
        switchGain.setTarget (1.0);
    }

    updateCoefficients();

    attack.setTarget (settings.attackDb);
    sustain.setTarget (settings.sustainDb);
    pump.setTarget (std::clamp (settings.pump, 0.0, 1.0));
    highpassBlend.setTarget (settings.highpassOn ? 1.0 : 0.0);
    lowpassBlend.setTarget (settings.lowpassOn ? 1.0 : 0.0);
    wet.setTarget (settings.wetGain);
    dry.setTarget (settings.dryGain);
    output.setTarget (settings.outputGain);
    bypass.setTarget (settings.bypass ? 1.0 : 0.0);
    listen.setTarget (settings.listen ? 1.0 : 0.0);

    // P6-TS-S2: Attack focus. Off, and settled there, the gain is applied as it always was.
    if (settings.attackFocusHz > 0.0)
        focusLog2Hz.setTarget (std::log2 (std::max (settings.attackFocusHz, 20.0)));

    focusBlend.setTarget (settings.attackFocusHz > 0.0 ? 1.0 : 0.0);
    const auto focusing = focusBlend.getTarget() != 0.0 || focusBlend.getCurrent() != 0.0;

    if (! focusing)
        for (int ch = 0; ch < 2; ++ch)
            focusX[ch] = focusY[ch] = 0.0;

    // P6-TS-6 (revision 2): Dry in phase with the oversampled Clip, while Dry or Listen is used.
    const auto wantsMatchedDry = revision2 && active.clip && active.oversampling != osOff
                              && (dry.getTarget() > 0.0 || dry.getCurrent() > 0.0 || listen.getTarget() > 0.0 || listen.getCurrent() > 0.0);

    if (wantsMatchedDry && ! matchedDryRunning)
        dryOversamplers[(size_t) (active.oversampling - 1)]->reset();

    matchedDryRunning = wantsMatchedDry;

    const auto lookSamples = (int) std::lround (lookaheadMs[(size_t) active.lookahead] * 0.001 * rate);
    const auto latency = latencyFor (active);
    const auto useSidechain = settings.detector == sidechainLR && numSidechain > 0;
    auto mainPeak = 0.0, sidechainPeak = 0.0;

    // P6-TS-4: both detectors hear the same with Mid or Side, a mono bus, or a mono sidechain. While
    // they have since the last reset, one is worked out and the other takes its state.
    const auto sameInputs = settings.detector == mid || settings.detector == side
                         || (useSidechain ? numSidechain == 1 : numChannels == 1);

    if (! sameInputs)
        detectorsInSync = false;

    const auto oneDetector = detectorsInSync;

    // P6-TS-2: the history's column length, once a chunk.
    const auto columnLength = std::max (1, (int) (historySeconds * rate / historyColumns.load (std::memory_order_relaxed)));

    // 1. The detector, the gain, and the Lookahead-delayed audio with the gain on it.
    for (int i = 0; i < numSamples; ++i)
    {
        double in[2], key[2];

        for (int ch = 0; ch < 2; ++ch)
        {
            in[ch] = sanitise (channels[std::min (ch, numChannels - 1)][offset + i]);
            key[ch] = useSidechain ? sanitise (sidechain[std::min (ch, numSidechain - 1)][offset + i]) : 0.0;
            mainPeak = std::max (mainPeak, std::abs (in[ch]));
            sidechainPeak = std::max (sidechainPeak, std::abs (key[ch]));
        }

        double source[2] { in[0], in[1] };

        if (useSidechain)
        {
            source[0] = key[0];
            source[1] = key[1];
        }
        else if (settings.detector == mid || settings.detector == side)
        {
            source[0] = source[1] = settings.detector == mid ? 0.5 * (in[0] + in[1]) : 0.5 * (in[0] - in[1]);
        }

        const auto highBlend = highpassBlend.next();
        const auto lowBlend = lowpassBlend.next();
        double filtered[2];

        // P6-CORE-8 (revision 1): a cut coming back from fully off starts from rest.
        if (revised)
        {
            if (highBlend == 0.0)
            {
                highpassRested = true;
            }
            else if (highpassRested)
            {
                detectors[0].highPass.reset();
                detectors[1].highPass.reset();
                highpassRested = false;
            }

            if (lowBlend == 0.0)
            {
                lowpassRested = true;
            }
            else if (lowpassRested)
            {
                detectors[0].lowPass.reset();
                detectors[1].lowPass.reset();
                lowpassRested = false;
            }
        }

        if (oneDetector)
        {
            filtered[0] = filtered[1] = filterDetector (detectors[0], source[0], highBlend, lowBlend, revised);
            detectors[1] = detectors[0];
        }
        else
        {
            for (int ch = 0; ch < 2; ++ch)
                filtered[ch] = filterDetector (detectors[ch], source[ch], highBlend, lowBlend, revised);
        }

        const auto attackDb = attack.next();
        const auto sustainDb = sustain.next();
        const auto pumpAmount = pump.next();

        FollowerGain parts[2];
        auto hit = false;

        if (settings.link)
        {
            parts[0] = parts[1] = gainDbFor (followers[0], std::max (std::abs (filtered[0]), std::abs (filtered[1])), attackDb, sustainDb, pumpAmount, revision2, hit);
        }
        else
        {
            for (int ch = 0; ch < 2; ++ch)
                parts[ch] = gainDbFor (followers[ch], std::abs (filtered[ch]), attackDb, sustainDb, pumpAmount, revision2, hit);
        }

        const double gainDb[2] { parts[0].totalDb, parts[1].totalDb };

        // Exactly 0 dB is exactly unity, so the defaults pass the audio through to the bit.
        // P6-TS-3: linked, both channels have the same dB, so one pow does.
        double gain[2];
        gain[0] = gainDb[0] == 0.0 ? 1.0 : std::pow (10.0, gainDb[0] / 20.0);
        gain[1] = settings.link ? gain[0] : (gainDb[1] == 0.0 ? 1.0 : std::pow (10.0, gainDb[1] / 20.0));

        const auto write = (int) (now & ringMask);
        const auto readShaped = (int) ((now - lookSamples) & ringMask);
        const auto readDry = (int) ((now - latency) & ringMask);
        double delayed[2];

        for (int ch = 0; ch < 2; ++ch)
        {
            audioRing[(size_t) ch][(size_t) write] = (float) in[ch];
            delayed[ch] = (double) audioRing[(size_t) ch][(size_t) readShaped];
            delayedDry[(size_t) ch][(size_t) i] = audioRing[(size_t) ch][(size_t) readDry];

            if (matchedDryRunning)
                matchedDry[(size_t) ch][(size_t) i] = (float) delayed[ch];
        }

        double out[2];

        if (focusing)
        {
            // P6-TS-S2: out = rest x (x + (attack - 1) x HP1 (x)), HP1 first order at the focus,
            // blended in from the plain input as it turns on from Off.
            const auto blend = focusBlend.next();
            const auto log2Hz = focusLog2Hz.next();

            if (log2Hz != focusCoefficientLog2Hz)
            {
                focusCoefficientLog2Hz = log2Hz;
                const auto k = std::tan (std::numbers::pi * std::min (std::exp2 (log2Hz), 0.45 * rate) / rate);
                focusFeedback = (1.0 - k) / (1.0 + k);
                focusGain = 1.0 / (1.0 + k);
            }

            const auto highPassed = [&] (int index, double sample)
            {
                focusY[index] = focusGain * (sample - focusX[index]) + focusFeedback * focusY[index];
                focusX[index] = sample;
                return sample + (focusY[index] - sample) * blend;
            };

            double attackGain[2], restGain[2];

            for (int ch = 0; ch < 2; ++ch)
            {
                attackGain[ch] = parts[ch].attackDb == 0.0 ? 1.0 : std::pow (10.0, parts[ch].attackDb / 20.0);
                const auto restDb = parts[ch].totalDb - parts[ch].attackDb;
                restGain[ch] = restDb == 0.0 ? 1.0 : std::pow (10.0, restDb / 20.0);
            }

            if (settings.channels == midOnly || settings.channels == sideOnly)
            {
                const auto ga = 0.5 * (attackGain[0] + attackGain[1]), gr = 0.5 * (restGain[0] + restGain[1]);
                const auto m = 0.5 * (delayed[0] + delayed[1]), sd = 0.5 * (delayed[0] - delayed[1]);
                const auto shapedPath = settings.channels == midOnly ? m : sd;
                const auto newPath = gr * (shapedPath + (ga - 1.0) * highPassed (0, shapedPath));
                const auto newM = settings.channels == midOnly ? newPath : m;
                const auto newS = settings.channels == sideOnly ? newPath : sd;
                out[0] = newM + newS;
                out[1] = newM - newS;
            }
            else
            {
                for (int ch = 0; ch < 2; ++ch)
                    out[ch] = restGain[ch] * (delayed[ch] + (attackGain[ch] - 1.0) * highPassed (ch, delayed[ch]));
            }
        }
        else if (settings.channels == midOnly || settings.channels == sideOnly)
        {
            const auto g = 0.5 * (gain[0] + gain[1]);
            const auto m = 0.5 * (delayed[0] + delayed[1]), s = 0.5 * (delayed[0] - delayed[1]);
            const auto newM = settings.channels == midOnly ? m * g : m;
            const auto newS = settings.channels == sideOnly ? s * g : s;
            out[0] = newM + newS;
            out[1] = newM - newS;
        }
        else
        {
            out[0] = delayed[0] * gain[0];
            out[1] = delayed[1] * gain[1];
        }

        shaped[0][(size_t) i] = (float) out[0];
        shaped[1][(size_t) i] = (float) out[1];

        // History columns (P6-TS-2: the peak, in dB once per column).
        columnInput = std::max (columnInput, std::max (std::abs (in[0]), std::abs (in[1])));
        const auto shownGain = (float) (std::abs (gainDb[0]) >= std::abs (gainDb[1]) ? gainDb[0] : gainDb[1]);

        if (std::abs (shownGain) > std::abs (columnGain))
            columnGain = shownGain;

        columnHit = columnHit || hit;
        ++now;
    }

    // 2. Clip output, oversampled while Oversampling isn't Off (Decision 2 A), in the chosen curve
    // (P6-TS-S3).
    if (active.clip)
    {
        const auto clipCurve = settings.clipCurve == softCurve ? &TsDsp::softerClip : &TsDsp::softClip;

        if (active.oversampling == osOff)
        {
            for (auto& channel : shaped)
                for (int i = 0; i < numSamples; ++i)
                    channel[(size_t) i] = (float) clipCurve ((double) channel[(size_t) i]);
        }
        else
        {
            float* pointers[] { shaped[0].data(), shaped[1].data() };
            juce::dsp::AudioBlock<float> block (pointers, 2, (size_t) numSamples);
            auto& oversampler = *oversamplers[(size_t) (active.oversampling - 1)];
            auto up = oversampler.processSamplesUp (block);

            for (size_t ch = 0; ch < 2; ++ch)
            {
                auto* data = up.getChannelPointer (ch);

                for (size_t j = 0; j < up.getNumSamples(); ++j)
                    data[j] = (float) clipCurve ((double) data[j]);
            }

            oversampler.processSamplesDown (block);

            // The downsampler can overshoot the curve's ceiling a little; nothing passes 0 dBFS.
            for (auto& channel : shaped)
                for (int i = 0; i < numSamples; ++i)
                    channel[(size_t) i] = std::clamp (channel[(size_t) i], -1.0f, 1.0f);

            // P6-TS-6: Dry through the same filters, nothing between.
            if (matchedDryRunning)
            {
                float* dryPointers[] { matchedDry[0].data(), matchedDry[1].data() };
                juce::dsp::AudioBlock<float> dryBlock (dryPointers, 2, (size_t) numSamples);
                auto& dryOversampler = *dryOversamplers[(size_t) (active.oversampling - 1)];
                dryOversampler.processSamplesUp (dryBlock);
                dryOversampler.processSamplesDown (dryBlock);
            }
        }
    }

    // 3. Wet and Dry, Listen to change (the change itself), Output, bypass and the switch fade.
    for (int i = 0; i < numSamples; ++i)
    {
        const auto wetGain = wet.next();
        const auto dryGain = dry.next();
        const auto outputGain = output.next();
        const auto bypassAmount = bypass.next();
        const auto listenAmount = listen.next();
        const auto fade = switchGain.next();
        auto loudest = 0.0;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto processed = (double) shaped[(size_t) ch][(size_t) i];
            const auto plainDry = (double) delayedDry[(size_t) ch][(size_t) i];
            const auto dryIn = matchedDryRunning ? (double) matchedDry[(size_t) ch][(size_t) i] : plainDry;

            auto mixed = processed * wetGain + dryIn * dryGain;

            if (listenAmount > 0.0)
                mixed += listenAmount * ((processed - dryIn) - mixed);

            mixed *= outputGain;

            if (bypassAmount > 0.0)
                mixed += (plainDry - mixed) * bypassAmount;

            if (fade != 1.0)
                mixed *= fade;

            channels[ch][offset + i] = (float) mixed;
            loudest = std::max (loudest, std::abs (mixed));
        }

        columnOutput = std::max (columnOutput, loudest);

        if (++columnFill >= columnLength)
        {
            pushHistory (std::max (-200.0f, (float) toDb (columnInput)), std::max (-200.0f, (float) toDb (columnOutput)), columnGain, columnHit);
            columnInput = columnOutput = 0.0;
            columnGain = 0.0f;
            columnHit = false;
            columnFill = 0;
        }

        if (holdOffSamples > 0)
            --holdOffSamples;
    }

    // A sidechain chosen but silent while the main input plays.
    const auto blockSeconds = (double) numSamples / rate;
    const auto wantsSidechain = settings.detector == sidechainLR;

    if (wantsSidechain && toDb (sidechainPeak) < sidechainSilentDb && toDb (mainPeak) > mainActiveDb)
        silentSidechainSeconds += blockSeconds;
    else if (! wantsSidechain || toDb (sidechainPeak) >= sidechainSilentDb)
        silentSidechainSeconds = 0.0;

    sidechainMissing.store (silentSidechainSeconds >= sidechainWarningSeconds, std::memory_order_relaxed);
}

void TsDsp::pushHistory (float inputDb, float outputDb, float gainDb, bool hit) noexcept
{
    const auto write = historyWrite.load (std::memory_order_relaxed);

    if (write - historyRead.load (std::memory_order_acquire) < historyCapacity)
    {
        history[(size_t) (write & (historyCapacity - 1))] = { inputDb, outputDb, gainDb, hit };
        historyWrite.store (write + 1, std::memory_order_release);
    }
}

int TsDsp::popHistory (HistoryColumn* destination, int maxColumns) noexcept
{
    const auto read = historyRead.load (std::memory_order_relaxed);
    const auto count = std::min (historyWrite.load (std::memory_order_acquire) - read, maxColumns);

    for (int i = 0; i < count; ++i)
        destination[i] = history[(size_t) ((read + i) & (historyCapacity - 1))];

    historyRead.store (read + count, std::memory_order_release);
    return count;
}
