#include "ChorusDsp.h"

#include <fancy/dsp/WetDynamics.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace
{
constexpr double pi = std::numbers::pi;
constexpr double smoothingMs = 20.0, delaySmoothingMs = 50.0, voiceFadeMs = 30.0, offsetGlideMs = 50.0, switchFadeMs = 5.0;
constexpr double butterworthQ = 0.70710678118654752;
constexpr double minDelaySamples = 3.0;          // reads only samples already written
constexpr double feedbackLimit = 4.0;            // a runaway guard only; never reached at |Feedback| <= 90 %
constexpr double ensembleRatio = 6.7, ensembleDepth = 0.07;
constexpr double ageTopHz = 18000.0, ageBottomHz = 5000.0;
constexpr double dcHz = 5.0;
constexpr double duckPeakReleaseMs = 30.0;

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

double coefficient (double ms, double rate) noexcept
{
    return 1.0 - std::exp (-1.0 / std::max (1.0e-9, ms * 0.001 * rate));
}

// floor by an integer cast, which compiles to one instruction where std::floor is a library call.
double fastFloor (double x) noexcept
{
    const auto whole = (double) (long long) x;
    return whole > x ? whole - 1.0 : whole;
}

// sin (2 pi x) for x in [0, 1): folded to [-pi/2, pi/2] and a 9th-order odd polynomial (error < 4e-6).
double sinCycle (double x) noexcept
{
    auto t = x - fastFloor (x);   // 0 to 1
    t = t < 0.5 ? t : t - 1.0;     // -0.5 to 0.5

    auto a = 2.0 * pi * t;          // -pi to pi

    if (a > 0.5 * pi)
        a = pi - a;
    else if (a < -0.5 * pi)
        a = -pi - a;

    const auto a2 = a * a;
    return a * (1.0 + a2 * (-1.0 / 6.0 + a2 * (1.0 / 120.0 + a2 * (-1.0 / 5040.0 + a2 * (1.0 / 362880.0)))));
}

// tanh as a 7/6 Pade form held to +-1 (Fancy Delay's fast tanh), for Age's saturation.
double fastTanh (double x) noexcept
{
    const auto x2 = x * x;
    const auto y = x * (135135.0 + x2 * (17325.0 + x2 * (378.0 + x2))) / (135135.0 + x2 * (62370.0 + x2 * (3150.0 + x2 * 28.0)));
    return std::clamp (y, -1.0, 1.0);
}

// A value in -1 to 1 for each whole cycle and seed: the smooth random LFO's points.
double hashToUnit (long long cycle, std::uint32_t seed) noexcept
{
    // The free-running phase wraps every 2^20 cycles, so the sequence does too.
    auto h = (std::uint64_t) (cycle & 0xFFFFF) * 0x9E3779B97F4A7C15ull + (std::uint64_t) seed * 0xBF58476D1CE4E5B9ull;
    h ^= h >> 30;
    h *= 0xBF58476D1CE4E5B9ull;
    h ^= h >> 27;
    h *= 0x94D049BB133111EBull;
    h ^= h >> 31;
    return (double) (h >> 11) * (2.0 / 9007199254740992.0) - 1.0;
}
} // namespace

ChorusDsp::ChorusDsp() = default;

double ChorusDsp::flangeDelayMs (double delayMs) noexcept
{
    const auto position = std::log (std::clamp (delayMs, minDelayMs, maxDelayMs) / minDelayMs) / std::log (maxDelayMs / minDelayMs);
    return flangeMinMs * std::pow (flangeMaxMs / flangeMinMs, position);
}

double ChorusDsp::centreDelayMs (int mode, double delayMs) noexcept
{
    return mode == flange ? flangeDelayMs (delayMs) : delayMs;
}

double ChorusDsp::ageDrive (double ageAmount, int revision) noexcept
{
    return revision >= 2 && ageSquaredInRevision2 ? 1.0 + 3.0 * ageAmount * ageAmount : 1.0 + 3.0 * ageAmount;
}

double ChorusDsp::sweepMs (int mode, double delayMs, double depth, bool catmullCurve) noexcept
{
    if (! catmullCurve)
        return sweepMs (mode, delayMs, depth);

    const auto centre = centreDelayMs (mode, delayMs);
    const auto wanted = mode == flange ? depth * centre
                      : mode == dimension ? 0.5 * depth * depthRangeMs
                                          : depth * depthRangeMs;

    return std::min (wanted, 0.95 * centre / catmullOvershoot);
}

double ChorusDsp::sweepMs (int mode, double delayMs, double depth) noexcept
{
    const auto centre = centreDelayMs (mode, delayMs);
    const auto wanted = mode == flange ? depth * centre
                      : mode == dimension ? 0.5 * depth * depthRangeMs
                                          : depth * depthRangeMs;

    // Never past the start of the line: short delays sweep less rather than flatten at zero.
    return std::min (wanted, 0.95 * centre);
}

double ChorusDsp::voicePosition (int voice, int numVoices) noexcept
{
    return numVoices <= 1 ? 0.0 : -1.0 + 2.0 * (double) voice / (double) (numVoices - 1);
}

double ChorusDsp::lfoValue (int shape, double phaseCycles, std::uint32_t seed, bool catmull) noexcept
{
    if (! catmull || shape != smoothRandom)
        return lfoValue (shape, phaseCycles, seed);

    // The same hashed points, one cycle either side, so the pitch never stops at a point.
    const auto cycle = (long long) fastFloor (phaseCycles);
    const auto f = phaseCycles - (double) cycle;
    const auto p0 = hashToUnit (cycle - 1, seed), p1 = hashToUnit (cycle, seed);
    const auto p2 = hashToUnit (cycle + 1, seed), p3 = hashToUnit (cycle + 2, seed);
    return p1 + 0.5 * f * ((p2 - p0) + f * ((2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) + f * (3.0 * (p1 - p2) + p3 - p0)));
}

double ChorusDsp::lfoValue (int shape, double phaseCycles, std::uint32_t seed) noexcept
{
    if (shape == triangle)
    {
        const auto f = phaseCycles - fastFloor (phaseCycles);
        return f < 0.25 ? 4.0 * f : (f < 0.75 ? 2.0 - 4.0 * f : 4.0 * f - 4.0);
    }

    if (shape == smoothRandom)
    {
        const auto cycle = (long long) fastFloor (phaseCycles);
        const auto f = phaseCycles - (double) cycle;
        const auto a = hashToUnit (cycle, seed), b = hashToUnit (cycle + 1, seed);
        return a + (b - a) * f * f * (3.0 - 2.0 * f);
    }

    return sinCycle (phaseCycles);
}

double ChorusDsp::voiceLfo (int mode, int shape, double phaseCycles, int voice, int channel) const noexcept
{
    if (mode == doubler)
        return lfoValue (smoothRandom, phaseCycles, (std::uint32_t) (17 + voice * 2 + channel), catmullLfo);

    auto value = lfoValue (shape, phaseCycles, (std::uint32_t) (101 + voice), catmullLfo);

    if (mode == ensemble)
        value += ensembleDepth * sinCycle (ensembleRatio * phaseCycles + 0.37 * (double) voice);

    return value;
}

double ChorusDsp::lfoAt (int voice, int channel, double basePhase, double rightOffset) const noexcept
{
    if (activeMode == dimension)
        return (channel == 0 ? 1.0 : -1.0) * voiceLfo (activeMode, activeShape, basePhase, voice, 0);

    return voiceLfo (activeMode, activeShape, basePhase + (channel == 0 ? 0.0 : rightOffset), voice, channel);
}

void ChorusDsp::prepare (double sampleRate)
{
    rate = sampleRate;

    const auto longestMs = maxDelayMs + depthRangeMs * (1.0 + ensembleDepth) + 2.0;
    lineSize = nextPowerOfTwo ((int) std::ceil (longestMs * 0.001 * rate) + 8);
    lineMask = lineSize - 1;

    for (auto& line : lines)
        line.assign ((size_t) lineSize, 0.0f);

    for (auto* smoother : { &rateSmoother, &depth, &feedback, &width, &age, &lfoPhase, &ducking,
                            &lowCutHz, &highCutHz, &lowCutBlend, &highCutBlend, &bassMonoBlend, &wet, &dry, &output, &normalise })
        smoother->setTime (smoothingMs, rate);

    delay.setTime (delaySmoothingMs, rate);

    for (auto& smoother : voiceGains)
        smoother.setTime (voiceFadeMs, rate);

    for (auto& smoother : voicePositions)
        smoother.setTime (voiceFadeMs, rate);

    for (auto& smoother : voiceOffsets)
        smoother.setTime (offsetGlideMs, rate);

    bypass.setTime (10.0, rate);
    listen.setTime (10.0, rate);
    switchGain.setTime (switchFadeMs / 5.0, rate);

    dcCoefficient = 1.0 - 2.0 * pi * dcHz / rate;
    duckPeakFall = coefficient (duckPeakReleaseMs, rate);
    duckOver = fancy::dsp::smallestLevelOverDb (duckThresholdDb);
    duckAttack = coefficient (duckAttackMs, rate);
    duckRelease = duckDepthDb / std::max (1.0, duckReleaseMs * 0.001 * rate);   // dB per sample: back in Release

    snapToTargets (current);
}

void ChorusDsp::reset()
{
    for (auto& line : lines)
        std::fill (line.begin(), line.end(), 0.0f);

    for (auto* filters : { &lowCuts, &highCuts, &ageFilters })
        for (auto& filter : *filters)
            filter.reset();

    bassMonoFilter.reset();
    lowCutRested = highCutRested = bassMonoRested = false;
    dcIn = dcOut = {};
    duckPeak = duckDb = 0.0;
    noiseState = 0x1234567u;
    pans.fill ({});
    lfoSegmentValid = false;
    lfoSegmentLeft = 0;
    ageCache = {};
    motionCache = {};
    filterInputs = { -1.0, -1.0, -1.0 };
    writeIndex = 0;
    phase = 0.0;
    aligned = false;
    now = 0;
    columnFill = 0;
}

void ChorusDsp::snapToTargets (const Targets& targets) noexcept
{
    current = targets;
    activeMode = std::clamp (targets.mode, (int) classic, (int) flange);
    activeShape = std::clamp (targets.shape, (int) sine, (int) smoothRandom);
    activeSync = targets.sync;

    const auto voices = std::clamp (targets.voices, 1, maxVoices);

    rateSmoother.snapTo (targets.rateHz);
    depth.snapTo (targets.depth);
    delay.snapTo (targets.delayMs);
    feedback.snapTo (std::clamp (targets.feedback, -maxFeedback, maxFeedback));
    width.snapTo (targets.width);
    age.snapTo (targets.age);
    lfoPhase.snapTo (targets.lfoPhaseDeg);
    ducking.snapTo (targets.ducking);
    lowCutHz.snapTo (targets.lowCutHz);
    highCutHz.snapTo (targets.highCutHz);
    lowCutBlend.snapTo (targets.lowCutOn ? 1.0 : 0.0);
    highCutBlend.snapTo (targets.highCutOn ? 1.0 : 0.0);
    bassMonoBlend.snapTo (targets.bassMono ? 1.0 : 0.0);
    wet.snapTo (targets.wetGain);
    dry.snapTo (targets.dryGain);
    output.snapTo (targets.outputGain);
    bypass.snapTo (targets.bypass ? 1.0 : 0.0);
    listen.snapTo (targets.listen ? 1.0 : 0.0);
    switchGain.snapTo (1.0);
    normalise.snapTo (1.0 / std::sqrt ((double) voices));

    for (int v = 0; v < maxVoices; ++v)
    {
        voiceGains[(size_t) v].snapTo (v < voices ? 1.0 : 0.0);
        voicePositions[(size_t) v].snapTo (voicePosition (std::min (v, voices - 1), voices));
        voiceOffsets[(size_t) v].snapTo (offsetFor (targets.spread, v, voices));
    }

    updateFilters (targets.lowCutHz, targets.highCutHz, targets.age);
    reset();
}

void ChorusDsp::updateFilters (double lowCut, double highCut, double ageAmount) noexcept
{
    const auto limit = 0.45 * rate;
    lowCutCoefficients.set (std::clamp (lowCut, 10.0, limit), butterworthQ, rate);
    highCutCoefficients.set (std::clamp (highCut, 10.0, limit), butterworthQ, rate);
    bassMonoCoefficients.set (std::clamp (lowCut, 10.0, limit), butterworthQ, rate);

    const auto ageHz = ageTopHz * std::pow (ageBottomHz / ageTopHz, std::clamp (ageAmount, 0.0, 1.0));
    ageCoefficients.set (std::min (ageHz, limit), butterworthQ, rate);
}

double ChorusDsp::readLine (int channel, double delaySamples) const noexcept
{
    const auto& line = lines[(size_t) channel];
    // A whole line ahead, so the position is never negative and a cast floors it.
    const auto position = (double) (writeIndex + lineSize) - delaySamples;
    const auto index = (int) position;
    const auto f = position - (double) index;

    const auto xm1 = (double) line[(size_t) ((index - 1) & lineMask)];
    const auto x0 = (double) line[(size_t) (index & lineMask)];
    const auto x1 = (double) line[(size_t) ((index + 1) & lineMask)];
    const auto x2 = (double) line[(size_t) ((index + 2) & lineMask)];

    if (f == 0.0)
        return x0;

    const auto c1 = 0.5 * (x1 - xm1);
    const auto c2 = xm1 - 2.5 * x0 + 2.0 * x1 - 0.5 * x2;
    const auto c3 = 0.5 * (x2 - xm1) + 1.5 * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}

void ChorusDsp::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    numChannels = std::clamp (numChannels, 0, 2);

    if (numChannels == 0 || numSamples <= 0)
        return;

    const auto settings = current;
    const auto revised = settings.dspRevision >= 1;   // Phase 6 (P6-CORE-1)
    const auto revision = std::clamp (settings.dspRevision, 0, latestDspRevision);
    catmullLfo = revision >= 2;                         // Phase 6 round 2 (S1)
    const auto wantedMode = std::clamp (settings.mode, (int) classic, (int) flange);
    const auto wantedShape = std::clamp (settings.shape, (int) sine, (int) smoothRandom);
    const auto voices = std::clamp (settings.voices, 1, maxVoices);
    const auto bpm = std::clamp (settings.bpm, 20.0, 999.0);
    const auto syncBeats = std::max (1.0 / 64.0, settings.syncBeats);

    // Tempo sync follows the host's position while it plays; otherwise the LFO runs free.
    if (activeSync && settings.playing)
    {
        const auto hostPhase = settings.ppq / syncBeats;
        const auto perSample = bpm / 60.0 / syncBeats / rate;

        if (! aligned || std::abs (hostPhase - phase) > 2.0 * perSample + 1.0e-9)
        {
            phase = hostPhase;
            lfoSegmentValid = false;
            lfoSegmentLeft = 0;
        }

        aligned = true;
    }
    else
    {
        aligned = false;
    }

    rateSmoother.setTarget (std::clamp (settings.rateHz, 0.01, 20.0));
    depth.setTarget (std::clamp (settings.depth, 0.0, 1.0));
    delay.setTarget (std::clamp (settings.delayMs, minDelayMs, maxDelayMs));
    feedback.setTarget (std::clamp (settings.feedback, -maxFeedback, maxFeedback));
    width.setTarget (std::clamp (settings.width, 0.0, 1.0));
    age.setTarget (std::clamp (settings.age, 0.0, 1.0));
    lfoPhase.setTarget (std::clamp (settings.lfoPhaseDeg, 0.0, 180.0));
    ducking.setTarget (std::clamp (settings.ducking, 0.0, 1.0));
    lowCutHz.setTarget (settings.lowCutHz);
    highCutHz.setTarget (settings.highCutHz);
    lowCutBlend.setTarget (settings.lowCutOn ? 1.0 : 0.0);
    highCutBlend.setTarget (settings.highCutOn ? 1.0 : 0.0);
    bassMonoBlend.setTarget (settings.bassMono ? 1.0 : 0.0);
    wet.setTarget (settings.wetGain);
    dry.setTarget (settings.dryGain);
    output.setTarget (settings.outputGain);
    bypass.setTarget (settings.bypass ? 1.0 : 0.0);
    listen.setTarget (settings.listen ? 1.0 : 0.0);
    normalise.setTarget (1.0 / std::sqrt ((double) voices));

    for (int v = 0; v < maxVoices; ++v)
    {
        auto& gain = voiceGains[(size_t) v];
        auto& position = voicePositions[(size_t) v];
        auto& offset = voiceOffsets[(size_t) v];
        const auto wantedPosition = voicePosition (std::min (v, voices - 1), voices);
        const auto wantedOffset = offsetFor (std::clamp (settings.spread, 0.0, 1.0), v, voices);

        // A silent voice moves straight to its place, so it fades in where it belongs. A sounding
        // one glides there, and a fading one keeps its motion.
        if (gain.isSettled() && gain.getCurrent() == 0.0)
        {
            position.snapTo (wantedPosition);
            offset.snapTo (wantedOffset);
        }
        else
        {
            position.setTarget (wantedPosition);

            if (v < voices)
                offset.setTarget (wantedOffset);
        }

        gain.setTarget (v < voices ? 1.0 : 0.0);
    }

    const auto samplesPerColumn = std::max (1, (int) (historySeconds * rate / historyColumns.load (std::memory_order_relaxed)));
    const auto switching = wantedMode != activeMode || wantedShape != activeShape || settings.sync != activeSync;

    for (int i = 0; i < numSamples; ++i)
    {
        // Mode, LFO shape and Tempo sync change the voices' motion at once: the wet fades out over
        // a few ms, they switch, and it fades back in.
        if (switching && (wantedMode != activeMode || wantedShape != activeShape || settings.sync != activeSync))
        {
            switchGain.setTarget (0.0);

            if (switchGain.isSettled())
            {
                activeMode = wantedMode;
                activeShape = wantedShape;
                activeSync = settings.sync;
                aligned = false;
                lfoSegmentValid = false;
                lfoSegmentLeft = 0;
                delay.snapToTarget();
                switchGain.setTarget (1.0);
            }
        }

        if ((now & (coefficientInterval - 1)) == 0)
        {
            const std::array<double, 3> wanted { lowCutHz.getCurrent(), highCutHz.getCurrent(), age.getCurrent() };

            if (wanted != filterInputs)
            {
                filterInputs = wanted;
                updateFilters (wanted[0], wanted[1], wanted[2]);
            }
        }

        double in[2];
        in[0] = sanitise (channels[0][i]);
        in[1] = numChannels > 1 ? sanitise (channels[1][i]) : in[0];

        double feed[2] { in[0], in[1] };

        if (settings.monoInput)
            feed[0] = feed[1] = 0.5 * (in[0] + in[1]);

        // The LFO clock.
        const auto rateHz = rateSmoother.next();
        const auto cyclesPerSample = (activeSync ? bpm / 60.0 / syncBeats : rateHz) / rate;

        const auto depthNow = depth.next();
        const auto delayNow = delay.next();
        const auto feedbackNow = feedback.next();
        const auto widthNow = width.next();
        const auto rightOffset = lfoPhase.next() / 360.0;
        const auto norm = normalise.next();

        if (delayNow != motionCache.delay || depthNow != motionCache.depth || activeMode != motionCache.mode
            || activeShape != motionCache.shape || revision != motionCache.revision)
        {
            // Phase 6 round 2: S1's curve takes a lower limit; S3 sweeps Flange evenly in log delay.
            const auto catmullCurve = revision >= 2 && (activeMode == doubler || activeShape == smoothRandom);
            motionCache = { delayNow, depthNow, activeMode, centreDelayMs (activeMode, delayNow),
                            sweepMs (activeMode, delayNow, depthNow, catmullCurve) };
            motionCache.shape = activeShape;
            motionCache.revision = revision;
            motionCache.even = revision >= 2 && evenFlangeInRevision2 && activeMode == flange && motionCache.sweep > 0.0;

            if (motionCache.even)
            {
                const auto low = motionCache.centre - motionCache.sweep, high = motionCache.centre + motionCache.sweep;
                motionCache.geometric = std::sqrt (low * high);
                motionCache.halfOctaves = 0.5 * std::log2 (high / low);
            }
        }

        const auto centre = motionCache.centre;
        const auto sweep = motionCache.sweep;
        const auto msToSamples = 0.001 * rate;

        // The LFOs are worked out every lfoSegment samples and followed in straight lines between,
        // counted on the DSP's own clock so any block size gives the same output. Each segment starts
        // where the last ended, so the delays never jump.
        if (lfoSegmentLeft == 0)
        {
            // Phase 6 round 2 (P6-CHORUS-S3): Flange's LFO moves the log of the delay, worked out
            // at the segments' ends and written as the straight-line value that lands there.
            const auto even = motionCache.even;
            const auto warp = [&] (double value)
            {
                return even ? (motionCache.geometric * std::exp2 (motionCache.halfOctaves * value) - centre) / sweep : value;
            };

            for (int v = 0; v < maxVoices; ++v)
            {
                const auto base = phase + voiceOffsets[(size_t) v].getCurrent();

                for (int ch = 0; ch < 2; ++ch)
                {
                    const auto end = warp (lfoAt (v, ch, base + (double) lfoSegment * cyclesPerSample, rightOffset));
                    const auto start = lfoSegmentValid ? lfoEnd[(size_t) v][(size_t) ch] : warp (lfoAt (v, ch, base, rightOffset));
                    lfoNow[(size_t) v][(size_t) ch] = start;
                    lfoStep[(size_t) v][(size_t) ch] = (end - start) / (double) lfoSegment;
                    lfoEnd[(size_t) v][(size_t) ch] = end;
                }
            }

            lfoSegmentValid = true;
            lfoSegmentLeft = lfoSegment;
        }

        double wetSum[2] {}, feedbackSum[2] {};
        auto gainSum = 0.0;

        for (int v = 0; v < maxVoices; ++v)
        {
            const auto gain = voiceGains[(size_t) v].next();
            const auto position = voicePositions[(size_t) v].next() * widthNow;
            voiceOffsets[(size_t) v].next();   // read at each LFO segment's start

            if (gain == 0.0)
                continue;

            double y[2];

            for (int ch = 0; ch < 2; ++ch)
            {
                const auto ms = centre + sweep * lfoNow[(size_t) v][(size_t) ch];
                y[ch] = readLine (ch, std::max (minDelaySamples, ms * msToSamples));

                if (ch == 0)
                    column.delayMs[(size_t) v] = (float) ms;
            }

            feedbackSum[0] += gain * y[0];
            feedbackSum[1] += gain * y[1];
            gainSum += gain;

            // Narrowed and panned: Width 0 is mono; at the edges a voice sits on one side.
            const auto m = 0.5 * (y[0] + y[1]);
            const auto s = 0.5 * (y[0] - y[1]) * widthNow * (1.0 - std::abs (position));
            // The pan law, recalculated only when the voice's place moves.
            auto& pan = pans[(size_t) v];

            if (position != pan.position)
            {
                const auto angle = (position + 1.0) * 0.25 * pi;
                pan.position = position;
                pan.left = position == 0.0 ? 1.0 : std::cos (angle) * std::numbers::sqrt2;
                pan.right = position == 0.0 ? 1.0 : std::sin (angle) * std::numbers::sqrt2;
            }

            wetSum[0] += gain * (pan.left * m + s);
            wetSum[1] += gain * (pan.right * m - s);
        }

        for (int v = 0; v < maxVoices; ++v)
            for (int ch = 0; ch < 2; ++ch)
                lfoNow[(size_t) v][(size_t) ch] += lfoStep[(size_t) v][(size_t) ch];

        --lfoSegmentLeft;

        // Feedback, DC-blocked, back into the lines with the input.
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto summed = gainSum > 0.0 ? feedbackSum[ch] / gainSum : 0.0;
            const auto blocked = summed - dcIn[(size_t) ch] + dcCoefficient * dcOut[(size_t) ch];
            dcIn[(size_t) ch] = summed;
            dcOut[(size_t) ch] = std::abs (blocked) < 1.0e-20 ? 0.0 : blocked;

            const auto back = std::clamp (feedbackNow * dcOut[(size_t) ch], -feedbackLimit, feedbackLimit);
            lines[(size_t) ch][(size_t) writeIndex] = (float) (feed[ch] + back);
        }

        writeIndex = (writeIndex + 1) & lineMask;

        // The wet path's tone.
        const auto lowBlend = lowCutBlend.next();
        const auto highBlend = highCutBlend.next();
        const auto ageNow = age.next();
        const auto monoBlend = bassMonoBlend.next();

        // Phase 6, revision 1 (P6-CHORUS-3): an off and settled filter rests; it restarts from rest.
        if (revised)
        {
            const auto rest = [] (bool resting, bool& rested, auto&& resetFilters)
            {
                if (rested && ! resting)
                    resetFilters();

                rested = resting;
            };

            rest (lowCutBlend.isSettled() && lowBlend == 0.0, lowCutRested, [this] { for (auto& f : lowCuts) f.reset(); });
            rest (highCutBlend.isSettled() && highBlend == 0.0, highCutRested, [this] { for (auto& f : highCuts) f.reset(); });
            rest (bassMonoBlend.isSettled() && monoBlend == 0.0, bassMonoRested, [this] { bassMonoFilter.reset(); });
        }

        if (ageNow != ageCache.amount || revision != ageCache.revision)
        {
            ageCache.amount = ageNow;
            ageCache.revision = revision;
            ageCache.drive = ageDrive (ageNow, revision);   // 1 + 3 Age before revision 2
            ageCache.inverseDrive = 1.0 / ageCache.drive;
            ageCache.blend = std::min (1.0, 10.0 * ageNow);
            ageCache.hiss = std::pow (10.0, (-90.0 + 20.0 * ageNow) / 20.0) * 1.7320508075688772;
        }
        lowCutHz.next();
        highCutHz.next();

        double w[2] { wetSum[0] * norm, wetSum[1] * norm };

        for (int ch = 0; ch < 2; ++ch)
        {
            auto x = w[ch];

            if (! lowCutRested)
            {
                const auto low = lowCuts[(size_t) ch].tick (lowCutCoefficients, x).high;
                x += lowBlend * (low - x);
            }

            if (! highCutRested)
            {
                const auto high = highCuts[(size_t) ch].tick (highCutCoefficients, x).low;
                x += highBlend * (high - x);
            }

            if (ageNow > 0.0)
            {
                x = fastTanh (ageCache.drive * x) * ageCache.inverseDrive;

                const auto aged = ageFilters[(size_t) ch].tick (ageCoefficients, x).low;
                x += ageCache.blend * (aged - x);

                noiseState = noiseState * 1664525u + 1013904223u;
                const auto noise = (double) (noiseState >> 8) * (2.0 / 16777216.0) - 1.0;
                x += noise * ageCache.hiss;
            }

            w[ch] = x;
        }

        // Keep bass mono: the wet's side below Low cut is taken out.
        {
            const auto m = 0.5 * (w[0] + w[1]);
            auto s = 0.5 * (w[0] - w[1]);

            if (! bassMonoRested)
            {
                const auto highSide = bassMonoFilter.tick (bassMonoCoefficients, s).high;
                s += monoBlend * (highSide - s);
            }

            w[0] = m + s;
            w[1] = m - s;
        }

        // Ducking from the input's peak (docs/chorus.md, "Decisions").
        const auto duckAmount = ducking.next();
        const auto level = std::max (std::abs (in[0]), std::abs (in[1]));
        duckPeak = level > duckPeak ? level : duckPeak + (level - duckPeak) * duckPeakFall;
        auto duckGain = 1.0;

        if (duckAmount > 0.0 || duckDb > 0.0)
        {
            // P6-CHORUS-2: the dB test as a level test, to the bit.
            const auto above = std::max (duckPeak, 1.0e-9) >= duckOver;
            const auto wanted = above ? duckDepthDb * duckAmount : 0.0;

            if (wanted > duckDb)
                duckDb += (wanted - duckDb) * duckAttack;
            else
                duckDb = std::max (wanted, duckDb - duckRelease);

            if (duckDb < 1.0e-6)
                duckDb = 0.0;

            duckGain = duckDb == 0.0 ? 1.0 : std::pow (10.0, -duckDb / 20.0);   // P6-CHORUS-2: pow (10, -0) is 1
        }

        const auto wetGain = wet.next();
        const auto dryGain = dry.next();
        const auto outputGain = output.next();
        const auto bypassAmount = bypass.next();
        const auto listenAmount = listen.next();
        const auto fade = switchGain.next();

        double out[2];

        for (int ch = 0; ch < 2; ++ch)
        {
            const auto wetPath = w[ch] * duckGain * fade;
            auto mixed = wetPath * wetGain + in[ch] * dryGain;

            if (listenAmount > 0.0)
                mixed += listenAmount * (wetPath - mixed);

            mixed *= outputGain;

            if (bypassAmount > 0.0)
                mixed += (in[ch] - mixed) * bypassAmount;

            out[ch] = mixed;
        }

        if (numChannels > 1)
        {
            channels[0][i] = (float) out[0];
            channels[1][i] = (float) out[1];
        }
        else
        {
            channels[0][i] = (float) (0.5 * (out[0] + out[1]));
        }

        // The display's columns.
        if (++columnFill >= samplesPerColumn)
        {
            column.voices = voices;
            pushHistory (column);
            columnFill = 0;
        }

        phase += cyclesPerSample;

        // Free-running, the phase wraps after many cycles; a whole number of cycles changes nothing.
        if (! activeSync && phase >= 1048576.0)
            phase -= 1048576.0;

        ++now;
    }
}

void ChorusDsp::pushHistory (const HistoryColumn& value) noexcept
{
    const auto write = historyWrite.load (std::memory_order_relaxed);

    if (write - historyRead.load (std::memory_order_acquire) < historyCapacity)
    {
        history[(size_t) (write & (historyCapacity - 1))] = value;
        historyWrite.store (write + 1, std::memory_order_release);
    }
}

int ChorusDsp::popHistory (HistoryColumn* destination, int maxColumns) noexcept
{
    const auto read = historyRead.load (std::memory_order_relaxed);
    const auto count = std::min (historyWrite.load (std::memory_order_acquire) - read, maxColumns);

    for (int i = 0; i < count; ++i)
        destination[i] = history[(size_t) ((read + i) & (historyCapacity - 1))];

    historyRead.store (read + count, std::memory_order_release);
    return count;
}
