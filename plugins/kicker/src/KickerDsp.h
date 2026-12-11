#pragma once

#include "SubGenerator.h"

#include <fancy/dsp/Biquad.h>
#include <fancy/dsp/Smoother.h>
#include <fancy/dsp/Svf.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <numbers>
#include <vector>

// See docs/kicker.md and, for Sub mode, docs/kicker-sub.md. Contains no JUCE types, so tests can
// drive it directly.
class KickerDsp
{
public:
    struct Targets
    {
        double frequencyHz = 50.0;
        double q = 2.0;
        double wetGain = 0.25;
        double dryGain = 1.0;
        double outputGain = 1.0;
        bool monoWet = false;
        bool softClip = false;
        bool bypass = false;

        // Sub mode.
        bool sub = false;
        double subCutoffHz = 100.0;
        int subDivisions = 2;
        double subGain = 0.35481338923357547; // -9 dB
        double subSensitivityGain = 0.01;     // -40 dB
        double subLowpassHz = 120.0;
        bool subMono = true;

        // Phase 4 Wave 1 (docs/kicker.md). The defaults leave Sub mode as it was, to the bit.
        double subLengthMs = 0.0;     // 0 is Off: the sub lasts as long as the kick
        bool roomCut = false;         // Make-room: a high-pass on the source kick
        double roomHz = 60.0;
        bool subPolarity = false;     // inverts the generated sub

        // Phase 6 round 2 (docs/phase6-design/kicker.md). The defaults are Kicker as it was.
        int dspRevision = 0;          // the instance's DSP revision (P6-CORE-1)
        double subLookaheadMs = 0.0;  // KICKER-S2: 0 is Off; Sub mode only
        double boostLengthMs = 0.0;   // KICKER-S5: 0 is Off
    };

    // Phase 6 (P6-CORE-1): Kicker's newest DSP revision. 1 is P6-CORE-6, the output ceiling held
    // as Soul Limit holds its true peak (in KickerProcessor); the engine itself is v1.7.4's.
    // 2 is round 2 (docs/phase6-design/kicker.md): each hit gets its own sub (KICKER-S1), the
    // sub's level from the band's peak over 25 ms (KICKER-1), Auto gain by loudness (KICKER-S3,
    // in KickerProcessor) and Sub length's fade as a raised cosine (KICKER-S4).
    static constexpr int latestDspRevision = 2;

    // KICKER-S2: the longest Lookahead, and the latency this engine adds now.
    static constexpr double maxLookaheadMs = 20.0;
    int getLatencySamples() const noexcept { return lookaheadTarget; }

    // Phase 4 Wave 1: the generated sub's peak level since the last call, for its meter.
    float takeSubPeak() noexcept { return subPeak.value.exchange (0.0f, std::memory_order_relaxed); }

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;

        logFrequency.setTime (30.0, sampleRate);
        logQ.setTime (30.0, sampleRate);
        wet.setTime (20.0, sampleRate);
        dry.setTime (20.0, sampleRate);
        output.setTime (20.0, sampleRate);
        monoAmount.setTime (20.0, sampleRate);
        softClipAmount.setTime (20.0, sampleRate);
        bypassAmount.setTime (10.0, sampleRate);

        modeAmount.setTime (20.0, sampleRate);
        subLevel.setTime (20.0, sampleRate);
        subLogCutoff.setTime (30.0, sampleRate);
        subLogLowpass.setTime (30.0, sampleRate);
        subMonoAmount.setTime (20.0, sampleRate);

        roomAmount.setTime (20.0, sampleRate);
        polarity.setTime (20.0, sampleRate);
        roomAmount.snapTo (0.0);
        polarity.snapTo (1.0);
        onsetSlowCoefficient = 1.0 - std::exp (-1.0 / (0.03 * sampleRate));
        lengthFadeSamples = std::max (1, (int) std::lround (0.02 * sampleRate));
        fadeRotation = { std::cos (std::numbers::pi / (double) lengthFadeSamples), std::sin (std::numbers::pi / (double) lengthFadeSamples) };

        // KICKER-S2: the delay lines, and the 5 ms dip while the delay changes.
        lookaheadSize = (int) std::lround (maxLookaheadMs * 0.001 * sampleRate) + 1;

        for (auto& line : lookaheadLines)
            line.assign ((size_t) lookaheadSize, 0.0f);

        duckLine.assign ((size_t) lookaheadSize, 1.0f);
        lookaheadTarget = 0; // until the targets come, in this rate's samples
        switchStep = 1.0 / (0.005 * sampleRate);

        // KICKER-S5: the hit finder on the band below 150 Hz, and the boost's fades.
        boostDetectorCoefficients[0].set (150.0, 0.54119610014619698, sampleRate);
        boostDetectorCoefficients[1].set (150.0, 1.3065629648763766, sampleRate);
        boostOnsetAttack = 1.0 - std::exp (-1.0 / (0.0005 * sampleRate));
        boostOnsetRelease = 1.0 - std::exp (-1.0 / (0.010 * sampleRate));
        boostOnsetAverage = 1.0 - std::exp (-1.0 / (0.040 * sampleRate));
        boostOnsetGap = (int) (0.04 * sampleRate);
        boostUpSamples = std::max (1, (int) (0.002 * sampleRate));
        boostFadeSamples = std::max (1, (int) (0.02 * sampleRate));

        for (auto& filter : subsonic)
            filter.setButterworthHighPass (15.0, sampleRate);

        for (auto& generator : generators)
            generator.prepare (sampleRate);

        reset();
    }

    void reset()
    {
        for (auto& filter : svf)
            filter.reset();

        for (auto& filter : subsonic)
            filter.reset();

        for (auto& generator : generators)
            generator.reset();

        for (auto& filter : roomFilters)
            filter.reset();

        lengthCount.fill (0);
        onsetSlow.fill (0.0);
        wasRunning.fill (false);
        fadeCos.fill (1.0);
        fadeSin.fill (0.0);

        for (auto& line : lookaheadLines)
            std::fill (line.begin(), line.end(), 0.0f);

        std::fill (duckLine.begin(), duckLine.end(), 1.0f);
        lookaheadWrite = 0;
        lookaheadNow = lookaheadTarget;
        switchGain = 1.0;

        for (auto& filter : boostDetector)
            filter.reset();

        boostOnsetFast = boostOnsetSlow = 0.0;
        boostOnsetSince = 1 << 30;
        boostCount = boostUpSamples;
        boostShare = 1.0;
        boostStart = 1.0;
    }

    void setTargets (const Targets& targets)
    {
        // Sub's generators start afresh when they come back into use.
        if (targets.sub && modeAmount.isSettled() && modeAmount.getCurrent() == 0.0)
            for (auto& generator : generators)
                generator.reset();

        // Switching Mono sub fades from one set of generators to the other; the incoming set
        // starts afresh rather than from wherever it stopped.
        if (targets.subMono != subMonoOn)
        {
            if (targets.subMono)
                generators[0].reset();
            else
                generators[1].reset(), generators[2].reset();

            subMonoOn = targets.subMono;
        }

        applyTargets (targets, [] (fancy::dsp::Smoother& smoother, double value) { smoother.setTarget (value); });
    }

    // Jumps straight to the targets, for use before processing starts.
    void snapToTargets (const Targets& targets)
    {
        subMonoOn = targets.subMono;
        applyTargets (targets, [] (fancy::dsp::Smoother& smoother, double value) { smoother.snapTo (value); });
        lookaheadNow = lookaheadTarget;
        switchGain = 1.0;
        updateCoefficients (logFrequency.getCurrent(), logQ.getCurrent());
        updateSubSettings();
    }

    // Phase 4 (docs/kicker.md, sidechain Duck and the oversampled clipper). With `deferred`,
    // process() leaves each output sample before its soft clip and bypass mix, and records the
    // sample's clip and bypass amounts there, so the caller can clip it oversampled and mix the
    // bypass with a delayed input. With neither argument, it's Kicker as it was, to the bit.
    // `input`, if given, receives the input the bypass mixes back: delayed with the dry path
    // while Lookahead is on (KICKER-S2), otherwise the input itself.
    struct Deferred
    {
        float* clip = nullptr;
        float* bypass = nullptr;
        float* const* input = nullptr;
    };

    // `duckGain`, if given, is a gain per sample on the whole output, before the soft clip.
    void process (float* const* channels, int numChannels, int numSamples, const float* duckGain = nullptr, const Deferred* deferred = nullptr)
    {
        if (modeAmount.isSettled() && modeAmount.getCurrent() == 0.0 && lookaheadNow == 0 && switchGain >= 1.0)
            processBoost (channels, numChannels, numSamples, duckGain, deferred);
        else
            processWithSub (channels, numChannels, numSamples, duckGain, deferred);

        guardAgainstBadInput();
    }

    static double softClip (double x) noexcept
    {
        constexpr double knee = 0.7;
        const auto magnitude = std::abs (x);

        if (magnitude <= knee)
            return x;

        return std::copysign (knee + (1.0 - knee) * std::tanh ((magnitude - knee) / (1.0 - knee)), x);
    }

    // Phase 6 (P6-KICKER-2): a NaN or infinite input sample becomes silence before anything reads
    // it, so it can't stick in the filters or the sub generators. Finite input is untouched.
    static void sanitise (float* const* channels, int numChannels, int numSamples) noexcept
    {
        for (int ch = 0; ch < numChannels; ++ch)
            for (int i = 0; i < numSamples; ++i)
                if (! std::isfinite (channels[ch][i]))
                    channels[ch][i] = 0.0f;
    }

    // For tests: the generator used with Mono sub on.
    const SubGenerator& getMonoGenerator() const noexcept { return generators[0]; }

private:
    // Boost mode, settled: exactly the v1.2.0 code, so it stays bit-identical (docs/kicker-sub.md).
    void processBoost (float* const* channels, int numChannels, int numSamples, const float* duckGain, const Deferred* deferred)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            if (! logFrequency.isSettled() || ! logQ.isSettled())
            {
                const auto nextLogFrequency = logFrequency.next();
                updateCoefficients (nextLogFrequency, logQ.next());
            }

            const auto wetGain = wet.next();
            const auto dryGain = dry.next();
            const auto outputGain = output.next();
            const auto mono = monoAmount.next();
            const auto clip = softClipAmount.next();
            const auto bypass = bypassAmount.next();

            advanceSubSmoothers();

            if (deferred != nullptr)
            {
                deferred->clip[i] = (float) clip;
                deferred->bypass[i] = (float) bypass;
            }

            const auto mid = numChannels > 1 ? 0.5 * ((double) channels[0][i] + (double) channels[1][i])
                                             : (double) channels[0][i];

            // KICKER-S2: the delay lines keep the input while a Lookahead is chosen, so they're
            // full when Sub mode takes them up.
            if (lookaheadChosen)
                writeLookahead (channels, numChannels, i, duckGain);

            // KICKER-S5: the boost's share at this sample. Off and settled, it's left out.
            const auto boostOn = boostLengthSamples > 0 || boostShare < 1.0;
            const auto share = boostOn ? nextBoostShare (mid) : 1.0;

            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto in = (double) channels[ch][i];

                if (deferred != nullptr && deferred->input != nullptr)
                    deferred->input[ch][i] = channels[ch][i];

                // The filters keep running under bypass, so they are ready when it ends.
                const auto wetOut = subsonic[ch].process (svf[ch].tick (coefficients, in + (mid - in) * mono).band * coefficients.k);

                if (bypass >= 1.0)
                    continue;

                auto out = boostOn ? (in * dryGain + wetOut * wetGain * share) * outputGain
                                   : (in * dryGain + wetOut * wetGain) * outputGain;

                if (duckGain != nullptr)
                    out *= (double) duckGain[i];

                if (deferred != nullptr)
                {
                    channels[ch][i] = (float) out;
                    continue;
                }

                if (clip > 0.0)
                    out += (softClip (out) - out) * clip;

                channels[ch][i] = (float) (out + (in - out) * bypass);
            }
        }
    }

    // Phase 4 Wave 1: Sub length. A new hit is the generator starting, or its level jumping
    // over its own recent average; from there the sub plays for Sub length, then fades over 20 ms
    // (60 dB, in dB steps) to silence. Off, it's always 1.
    double lengthGain (int g) noexcept
    {
        if (lengthSamples == 0)
            return 1.0;

        auto& generator = generators[(size_t) g];
        const auto envelope = generator.getEnvelope();
        const auto running = generator.isRunning();
        auto& slow = onsetSlow[(size_t) g];

        if ((running && ! wasRunning[(size_t) g]) || (envelope > 1.6 * slow && lengthCount[(size_t) g] > lengthFadeSamples))
            lengthCount[(size_t) g] = 0;

        wasRunning[(size_t) g] = running;
        slow += (envelope - slow) * onsetSlowCoefficient;

        const auto count = lengthCount[(size_t) g]++;

        if (count < lengthSamples)
            return 1.0;

        const auto fade = count - lengthSamples;

        if (fade >= lengthFadeSamples)
            return 0.0;

        if (dspRevision < 2)
            return std::pow (10.0, -3.0 * (double) fade / (double) lengthFadeSamples);

        // Revision 2 (KICKER-S4): a raised cosine over the same 20 ms, by a recursive rotation.
        auto& c = fadeCos[(size_t) g];
        auto& s = fadeSin[(size_t) g];

        if (fade == 0)
            c = 1.0, s = 0.0;

        const auto gain = 0.5 + 0.5 * c;
        const auto nextC = c * fadeRotation[0] - s * fadeRotation[1];
        s = s * fadeRotation[0] + c * fadeRotation[1];
        c = nextC;
        return gain;
    }

    // KICKER-S2: writes this sample's input (and Duck's gain) into the delay lines.
    void writeLookahead (const float* const* channels, int numChannels, int i, const float* duckGain) noexcept
    {
        for (int ch = 0; ch < numChannels; ++ch)
            lookaheadLines[(size_t) ch][(size_t) lookaheadWrite] = channels[ch][i];

        duckLine[(size_t) lookaheadWrite] = duckGain != nullptr ? duckGain[i] : 1.0f;
        lookaheadRead = (lookaheadWrite - lookaheadNow + lookaheadSize) % lookaheadSize;
        lookaheadWrite = (lookaheadWrite + 1) % lookaheadSize;
    }

    // KICKER-S5: the Boost path's share of the output. At each hit (found as Sub's hits are, on
    // the band below 150 Hz, above -40 dBFS) it fades in over 2 ms, holds for Boost length, then
    // fades out over 20 ms, both as raised cosines. Turned Off, it comes back to 1 over 20 ms.
    double nextBoostShare (double mid) noexcept
    {
        if (boostLengthSamples == 0)
        {
            boostShare = std::min (1.0, boostShare + 1.0 / (double) boostFadeSamples);
            boostCount = boostUpSamples;
            return boostShare;
        }

        auto band = boostDetector[0].tick (boostDetectorCoefficients[0], mid).low;
        band = boostDetector[1].tick (boostDetectorCoefficients[1], band).low;

        const auto magnitude = std::abs (band);
        boostOnsetFast += (magnitude > boostOnsetFast ? boostOnsetAttack : boostOnsetRelease) * (magnitude - boostOnsetFast);
        boostOnsetSince = std::min (boostOnsetSince + 1, 1 << 30);

        if (boostOnsetFast > 2.0 * boostOnsetSlow && boostOnsetFast > 0.01 && boostOnsetSince > boostOnsetGap)
        {
            boostOnsetSince = 0;
            boostCount = 0;
            boostStart = boostShare;
        }

        boostOnsetSlow += (boostOnsetFast - boostOnsetSlow) * boostOnsetAverage;

        const auto count = boostCount;
        boostCount = std::min (boostCount + 1, 1 << 30);

        if (count < boostUpSamples)
            boostShare = boostStart + (1.0 - boostStart) * (0.5 - 0.5 * std::cos (std::numbers::pi * (double) count / (double) boostUpSamples));
        else if (count < boostLengthSamples)
            boostShare = 1.0;
        else if (count < boostLengthSamples + boostFadeSamples)
            boostShare = 0.5 + 0.5 * std::cos (std::numbers::pi * (double) (count - boostLengthSamples) / (double) boostFadeSamples);
        else
            boostShare = 0.0;

        return boostShare;
    }

    // Sub mode, or a crossfade between the modes.
    void processWithSub (float* const* channels, int numChannels, int numSamples, const float* duckGain, const Deferred* deferred)
    {
        auto peakHere = 0.0;

        for (int i = 0; i < numSamples; ++i)
        {
            if (! logFrequency.isSettled() || ! logQ.isSettled())
            {
                const auto nextLogFrequency = logFrequency.next();
                updateCoefficients (nextLogFrequency, logQ.next());
            }

            const auto wetGain = wet.next();
            const auto dryGain = dry.next();
            const auto outputGain = output.next();
            const auto mono = monoAmount.next();
            const auto clip = softClipAmount.next();
            const auto bypass = bypassAmount.next();
            const auto mode = modeAmount.next();
            const auto subGain = subLevel.next();
            const auto subMono = subMonoAmount.next();

            if (deferred != nullptr)
            {
                deferred->clip[i] = (float) clip;
                deferred->bypass[i] = (float) bypass;
            }

            if (! subLogCutoff.isSettled() || ! subLogLowpass.isSettled())
            {
                subLogCutoff.next();
                subLogLowpass.next();
                updateSubSettings();
            }

            const auto mid = numChannels > 1 ? 0.5 * ((double) channels[0][i] + (double) channels[1][i])
                                             : (double) channels[0][i];

            // KICKER-S2: the dry and Boost paths, the bypass and Duck's gain from the delay lines
            // while a Lookahead is on or the delay is changing (a 5 ms dip either side of the
            // change); the sub's generators take the input as it comes, so they hear each kick
            // early. Off and settled, nothing is delayed.
            writeLookahead (channels, numChannels, i, duckGain);
            const auto delaying = lookaheadNow > 0 || lookaheadTarget > 0 || switchGain < 1.0;
            auto dip = 1.0;
            std::array<double, 2> delayed {};
            auto delayedMid = mid;
            auto delayedDuck = 1.0;

            if (delaying)
            {
                if (lookaheadNow != lookaheadTarget)
                {
                    switchGain -= switchStep;

                    if (switchGain <= 0.0)
                    {
                        switchGain = 0.0;
                        lookaheadNow = lookaheadTarget;
                    }
                }
                else
                {
                    switchGain = std::min (1.0, switchGain + switchStep);
                }

                dip = switchGain;

                for (int ch = 0; ch < numChannels; ++ch)
                    delayed[(size_t) ch] = (double) lookaheadLines[(size_t) ch][(size_t) lookaheadRead];

                delayedMid = numChannels > 1 ? 0.5 * (delayed[0] + delayed[1]) : delayed[0];
                delayedDuck = (double) duckLine[(size_t) lookaheadRead];
            }

            // KICKER-S5: the boost's share, on the signal the Boost path hears.
            const auto boostOn = boostLengthSamples > 0 || boostShare < 1.0;
            const auto share = boostOn ? nextBoostShare (delayedMid) : 1.0;

            // The sub: one generator from L+R with Mono sub on, one per channel with it off.
            std::array<double, 2> sub {};

            if (subMono > 0.0)
            {
                const auto shared = generators[0].process (mid) * lengthGain (0);
                sub[0] = sub[1] = shared * subMono;
            }

            if (subMono < 1.0)
                for (int ch = 0; ch < numChannels; ++ch)
                    sub[(size_t) ch] += generators[(size_t) ch + 1].process ((double) channels[ch][i]) * lengthGain (ch + 1) * (1.0 - subMono);

            // Phase 4 Wave 1: polarity, and the sub meter.
            const auto flip = polarity.isSettled() && polarity.getCurrent() == 1.0 ? 1.0 : polarity.next();

            if (flip != 1.0)
                for (auto& value : sub)
                    value *= flip;

            peakHere = std::max (peakHere, std::max (std::abs (sub[0]), std::abs (sub[1])) * subGain * mode);

            const auto room = roomAmount.isSettled() && roomAmount.getCurrent() == 0.0 ? 0.0 : roomAmount.next();

            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto in = delaying ? delayed[(size_t) ch] : (double) channels[ch][i];

                if (deferred != nullptr && deferred->input != nullptr)
                    deferred->input[ch][i] = delaying ? (float) (in * dip) : channels[ch][i];

                const auto wetOut = subsonic[ch].process (svf[ch].tick (coefficients, in + (delayedMid - in) * mono).band * coefficients.k);

                if (bypass >= 1.0)
                {
                    if (delaying)
                        channels[ch][i] = (float) (in * dip);

                    continue;
                }

                const auto boost = boostOn ? in * dryGain + wetOut * wetGain * share : in * dryGain + wetOut * wetGain;

                // Make-room: the source kick through a high-pass in Sub mode, so the sub has the
                // low end to itself. The filter runs only while it's in use.
                auto source = in;

                if (room > 0.0)
                    source += (roomFilters[ch].tick (roomCoefficients, in).high - in) * room;

                const auto withSub = source * dryGain + sub[(size_t) ch] * subGain;
                auto out = (boost + (withSub - boost) * mode) * outputGain;

                if (delaying)
                    out *= delayedDuck;
                else if (duckGain != nullptr)
                    out *= (double) duckGain[i];

                if (deferred != nullptr)
                {
                    channels[ch][i] = delaying ? (float) (out * dip) : (float) out;
                    continue;
                }

                if (clip > 0.0)
                    out += (softClip (out) - out) * clip;

                channels[ch][i] = delaying ? (float) ((out + (in - out) * bypass) * dip) : (float) (out + (in - out) * bypass);
            }
        }

        auto shown = subPeak.value.load (std::memory_order_relaxed);

        while ((float) peakHere > shown && ! subPeak.value.compare_exchange_weak (shown, (float) peakHere, std::memory_order_relaxed))
        {
        }
    }

    // Sub's smoothers move in Boost too, so its settings are current when it's switched on.
    void advanceSubSmoothers() noexcept
    {
        modeAmount.next();
        subLevel.next();
        subMonoAmount.next();

        if (! subLogCutoff.isSettled() || ! subLogLowpass.isSettled())
        {
            subLogCutoff.next();
            subLogLowpass.next();
            updateSubSettings();
        }
    }

    template <typename Assign>
    void applyTargets (const Targets& targets, Assign assign)
    {
        const auto nyquistLimit = 0.45 * sampleRate;

        assign (logFrequency, std::log (std::min (targets.frequencyHz, nyquistLimit)));
        assign (logQ, std::log (targets.q));
        assign (wet, targets.wetGain);
        assign (dry, targets.dryGain);
        assign (output, targets.outputGain);
        assign (monoAmount, targets.monoWet ? 1.0 : 0.0);
        assign (softClipAmount, targets.softClip ? 1.0 : 0.0);
        assign (bypassAmount, targets.bypass ? 1.0 : 0.0);

        assign (modeAmount, targets.sub ? 1.0 : 0.0);
        assign (subLevel, targets.subGain);
        assign (subLogCutoff, std::log (std::min (targets.subCutoffHz, nyquistLimit)));
        assign (subLogLowpass, std::log (std::min (targets.subLowpassHz, nyquistLimit)));
        assign (subMonoAmount, targets.subMono ? 1.0 : 0.0);

        // Phase 4 Wave 1.
        assign (roomAmount, targets.roomCut ? 1.0 : 0.0);
        assign (polarity, targets.subPolarity ? -1.0 : 1.0);
        lengthSamples = targets.subLengthMs > 0.0 ? std::max (1, (int) std::lround (targets.subLengthMs * 0.001 * sampleRate)) : 0;

        // Phase 6 round 2.
        dspRevision = targets.dspRevision;
        const auto lookaheadMs = std::clamp (targets.subLookaheadMs, 0.0, maxLookaheadMs);
        lookaheadChosen = lookaheadMs > 0.0;
        lookaheadTarget = targets.sub && lookaheadChosen ? std::min (lookaheadSize - 1, (int) std::lround (lookaheadMs * 0.001 * sampleRate)) : 0;
        boostLengthSamples = targets.boostLengthMs > 0.0 ? std::max (boostUpSamples + 1, (int) std::lround (targets.boostLengthMs * 0.001 * sampleRate)) : 0;

        if (targets.roomHz != roomHz || ! roomReady)
        {
            roomHz = targets.roomHz;
            roomCoefficients.set (std::min (roomHz, 0.45 * sampleRate), 0.9, sampleRate);
            roomReady = true;
        }

        subDivisions = targets.subDivisions;
        subSensitivity = targets.subSensitivityGain;

        if (generatorsReady)
            updateSubSettings();
    }

    void updateSubSettings() noexcept
    {
        SubGenerator::Settings settings;
        settings.cutoffHz = std::exp (subLogCutoff.getCurrent());
        settings.lowpassHz = std::exp (subLogLowpass.getCurrent());
        settings.divisions = subDivisions;
        settings.sensitivityGain = subSensitivity;
        settings.revision = dspRevision;

        for (auto& generator : generators)
            generator.setSettings (settings);

        generatorsReady = true;
    }

    void updateCoefficients (double logHz, double logOfQ) noexcept
    {
        coefficients.set (std::exp (logHz), std::exp (logOfQ), sampleRate);
    }

    void guardAgainstBadInput() noexcept
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            if (! svf[ch].isFinite() || ! subsonic[ch].isFinite())
            {
                svf[ch].reset();
                subsonic[ch].reset();
            }
        }
    }

    double sampleRate = 48000.0;

    fancy::dsp::SvfCoefficients coefficients;
    fancy::dsp::Svf svf[2];
    fancy::dsp::Biquad subsonic[2];

    fancy::dsp::Smoother logFrequency, logQ, wet, dry, output, monoAmount, softClipAmount, bypassAmount;

    // Sub mode: generators[0] for Mono sub, [1] and [2] for each channel.
    std::array<SubGenerator, 3> generators;
    fancy::dsp::Smoother modeAmount, subLevel, subLogCutoff, subLogLowpass, subMonoAmount;
    int subDivisions = 2;
    double subSensitivity = 0.01;
    bool generatorsReady = false;
    bool subMonoOn = true;

    // Phase 4 Wave 1.
    fancy::dsp::Smoother roomAmount, polarity;
    fancy::dsp::SvfCoefficients roomCoefficients;
    fancy::dsp::Svf roomFilters[2];
    double roomHz = 60.0;
    bool roomReady = false;
    int lengthSamples = 0, lengthFadeSamples = 960;
    std::array<int, 3> lengthCount {};
    std::array<double, 3> onsetSlow {};
    std::array<bool, 3> wasRunning {};
    double onsetSlowCoefficient = 0.001;

    // Phase 6 round 2: the revision, Sub length's raised cosine (KICKER-S4), Lookahead's delay
    // lines (KICKER-S2) and Boost length (KICKER-S5).
    int dspRevision = 0;
    std::array<double, 3> fadeCos { 1.0, 1.0, 1.0 }, fadeSin {};
    std::array<double, 2> fadeRotation { 1.0, 0.0 };

    std::array<std::vector<float>, 2> lookaheadLines;
    std::vector<float> duckLine;
    int lookaheadSize = 1, lookaheadWrite = 0, lookaheadRead = 0;
    int lookaheadTarget = 0, lookaheadNow = 0;
    bool lookaheadChosen = false;
    double switchGain = 1.0, switchStep = 0.01;

    fancy::dsp::SvfCoefficients boostDetectorCoefficients[2];
    fancy::dsp::Svf boostDetector[2];
    double boostOnsetAttack = 0.0, boostOnsetRelease = 0.0, boostOnsetAverage = 0.0;
    double boostOnsetFast = 0.0, boostOnsetSlow = 0.0;
    int boostOnsetGap = 1920, boostOnsetSince = 1 << 30;
    int boostLengthSamples = 0, boostUpSamples = 96, boostFadeSamples = 960, boostCount = 96;
    double boostShare = 1.0, boostStart = 1.0;
    // The sub meter's peak for the UI. Wrapped so the engine stays copyable (the tests build
    // one by value); a copy just takes the current reading.
    struct PeakCell
    {
        std::atomic<float> value { 0.0f };
        PeakCell() = default;
        PeakCell (const PeakCell& other) noexcept : value (other.value.load (std::memory_order_relaxed)) {}
        PeakCell& operator= (const PeakCell& other) noexcept { value.store (other.value.load (std::memory_order_relaxed), std::memory_order_relaxed); return *this; }
    };

    PeakCell subPeak;
};
