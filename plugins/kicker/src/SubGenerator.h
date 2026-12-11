#pragma once

#include <fancy/dsp/Biquad.h>
#include <fancy/dsp/Svf.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

// Fancy Kicker's Sub mode, Divider engine (docs/kicker-sub.md): follows the zero crossings of
// the band below Cutoff and plays a sine at half (or a quarter of) its frequency, locked to
// every second (or fourth) crossing, at the band's own level. Zero latency. No JUCE types.
//
// Revision 2 (Phase 6 round 2, docs/phase6-design/kicker.md): each hit gets its own sub
// (KICKER-S1), found on the band's own rise, with the sub's phase restarted from the band's last
// upward crossing and its pitch from Cutoff's; and the level follows the band's peak over 25 ms
// (KICKER-1). Revisions 0 and 1 run the code as it was, to the bit.
class SubGenerator
{
public:
    struct Settings
    {
        double cutoffHz = 100.0;
        int divisions = 2;          // 2: -1 oct, 4: -2 oct
        double sensitivityGain = 0.01; // -40 dB
        double lowpassHz = 120.0;
        int revision = 0;           // Phase 6: 2 and up is round 2's engine
    };

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        attack = 1.0 - std::exp (-1.0 / (0.001 * sampleRate));
        release = 1.0 - std::exp (-1.0 / (0.030 * sampleRate));
        gateStep = 1.0 / (0.005 * sampleRate);

        // Revision 2: the onset follower (0.5 ms up, 10 ms down, against its 40 ms average), the
        // restart's 2 ms crossfade, and the envelope's 25 ms window.
        onsetAttack = 1.0 - std::exp (-1.0 / (0.0005 * sampleRate));
        onsetRelease = 1.0 - std::exp (-1.0 / (0.010 * sampleRate));
        onsetAverage = 1.0 - std::exp (-1.0 / (0.040 * sampleRate));
        onsetGap = (int) (0.04 * sampleRate);
        crossfadeStep = 1.0 / (0.002 * sampleRate);
        windowLength = std::max (1, (int) (0.025 * sampleRate));
        peaks.assign ((size_t) windowLength + 2, Peak {});
        highPass20.set (20.0, std::numbers::sqrt2 * 0.5, sampleRate);
        subsonic.setButterworthHighPass (15.0, sampleRate);
        reset();
    }

    void reset()
    {
        for (auto& f : detector) f.reset();
        for (auto& f : output) f.reset();
        dcBlock.reset();
        subsonic.reset();

        envelope = 0.0;
        previous = 0.0;
        armed = false;
        candidate = -1.0;
        lastCrossing = -1.0;
        lastPeriod = -1.0;
        previousPeriod = -1.0;
        crossings = 0;
        phase = 0.0;
        increment = 0.0;
        correction = 0.0;
        correctionLeft = 0;
        running = false;
        gate = 0.0;
        now = 0.0;

        // Revision 2: the first crossing counts (round 2's A), and the onset rule starts afresh.
        armed = settings.revision >= 2;
        onsetFast = onsetSlow = 0.0;
        onsetSince = 1 << 30;
        onsetsFound = 0;
        lastUp = -1.0;
        oldPhase = oldIncrement = crossfade = 0.0;
        peakFront = peakCount = 0;
    }

    // Recomputes the filters. Call when a setting moves; cheap enough to call per sample then.
    void setSettings (const Settings& newSettings) noexcept
    {
        // Revision 2 arms the tracker while it's stopped, so a revision set after reset() starts
        // as one set before it.
        if (newSettings.revision >= 2 && settings.revision < 2 && ! running)
            armed = true;

        settings = newSettings;
        settings.cutoffHz = std::clamp (settings.cutoffHz, 20.0, 0.45 * sampleRate);
        settings.lowpassHz = std::clamp (settings.lowpassHz, 20.0, 0.45 * sampleRate);

        // 4th-order Butterworth sections.
        detectorCoefficients[0].set (settings.cutoffHz, 0.54119610014619698, sampleRate);
        detectorCoefficients[1].set (settings.cutoffHz, 1.3065629648763766, sampleRate);
        outputCoefficients[0].set (settings.lowpassHz, 0.54119610014619698, sampleRate);
        outputCoefficients[1].set (settings.lowpassHz, 1.3065629648763766, sampleRate);
    }

    // One input sample in, one sub sample out.
    double process (double input) noexcept
    {
        if (settings.revision >= 2)
            return processPerHit (input);

        now += 1.0;

        // The detector band: below Cutoff, without DC.
        auto band = dcBlock.tick (highPass20, input).high;
        band = detector[0].tick (detectorCoefficients[0], band).low;
        band = detector[1].tick (detectorCoefficients[1], band).low;

        const auto magnitude = std::abs (band);
        envelope += (magnitude > envelope ? attack : release) * (magnitude - envelope);

        trackCrossings (band);

        // The gate: open while the band is above Sensitivity, fading over 5 ms.
        const auto open = envelope > settings.sensitivityGain;
        gate = std::clamp (gate + (open && running ? gateStep : -gateStep), 0.0, 1.0);

        if (! open && gate <= 0.0)
            running = false;

        auto sub = 0.0;

        if (running)
        {
            auto step = increment;

            if (correctionLeft > 0)
            {
                step += correction;
                --correctionLeft;
            }

            phase += step;
            phase -= std::floor (phase);
            sub = std::sin (2.0 * std::numbers::pi * phase) * envelope * gate;
        }

        sub = output[0].tick (outputCoefficients[0], sub).low;
        sub = output[1].tick (outputCoefficients[1], sub).low;
        return subsonic.process (sub);
    }

    bool isRunning() const noexcept { return running; }
    double getEnvelope() const noexcept { return envelope; }

    // For tests: the sub's frequency now, as a share of the sample rate, and how many hits
    // revision 2 has found since reset().
    double getIncrement() const noexcept { return increment; }
    int getOnsetCount() const noexcept { return onsetsFound; }

private:
    // Revision 2 (KICKER-S1 and KICKER-1). docs/phase6-design/kicker-model.py's SubGenE, with the
    // 25 ms window.
    double processPerHit (double input) noexcept
    {
        now += 1.0;

        auto band = dcBlock.tick (highPass20, input).high;
        band = detector[0].tick (detectorCoefficients[0], band).low;
        band = detector[1].tick (detectorCoefficients[1], band).low;

        // The band's last upward crossing, whatever its size: a new hit's first.
        if (previous <= 0.0 && band > 0.0)
            lastUp = now - 1.0 + (-previous) / (band - previous);

        if (isOnset (band) && running && lastUp > 0.0 && now - lastUp < sampleRate / (0.8 * settings.cutoffHz))
            restartAtHit();

        // The level: the band's peak over the last 25 ms, then 1 ms up and 30 ms down.
        const auto magnitude = windowPeak (std::abs (band));
        envelope += (magnitude > envelope ? attack : release) * (magnitude - envelope);

        const auto wasRunning = running;
        trackCrossings (band);

        // A start from silence plays at Cutoff's pitch, and measures the period from the next two
        // crossings rather than from this one.
        if (running && ! wasRunning)
        {
            increment = 1.0 / ((double) settings.divisions * sampleRate / settings.cutoffHz);
            lastCrossing = -1.0;
        }

        const auto open = envelope > settings.sensitivityGain;
        gate = std::clamp (gate + (open && running ? gateStep : -gateStep), 0.0, 1.0);

        if (! open && gate <= 0.0)
        {
            running = false;
            armed = true;
        }

        auto sub = 0.0;

        if (running)
        {
            auto step = increment;

            if (correctionLeft > 0)
            {
                step += correction;
                --correctionLeft;
            }

            phase += step;
            phase -= std::floor (phase);
            sub = std::sin (2.0 * std::numbers::pi * phase) * envelope * gate;

            // The old phase fades out over 2 ms after a restart.
            if (crossfade > 0.0)
            {
                oldPhase += oldIncrement;
                oldPhase -= std::floor (oldPhase);
                const auto w = crossfade;
                crossfade = std::max (0.0, crossfade - crossfadeStep);
                sub = sub * (1.0 - w) + std::sin (2.0 * std::numbers::pi * oldPhase) * envelope * gate * w;
            }
        }

        sub = output[0].tick (outputCoefficients[0], sub).low;
        sub = output[1].tick (outputCoefficients[1], sub).low;
        return subsonic.process (sub);
    }

    // A hit: the band's 0.5 ms / 10 ms peak over twice its own 40 ms average, above Sensitivity,
    // at least 40 ms after the last.
    bool isOnset (double band) noexcept
    {
        const auto magnitude = std::abs (band);
        onsetFast += (magnitude > onsetFast ? onsetAttack : onsetRelease) * (magnitude - onsetFast);
        onsetSince = std::min (onsetSince + 1, 1 << 30);

        const auto hit = onsetFast > 2.0 * onsetSlow && onsetFast > settings.sensitivityGain && onsetSince > onsetGap;

        if (hit)
        {
            onsetSince = 0;
            ++onsetsFound;
        }

        onsetSlow += (onsetFast - onsetSlow) * onsetAverage;
        return hit;
    }

    // Forgets the old pitch and restarts the sub as if it had begun at the band's last upward
    // crossing, the hit's first, crossfading from the old phase.
    void restartAtHit() noexcept
    {
        oldPhase = phase;
        oldIncrement = increment;
        crossfade = 1.0;

        lastPeriod = previousPeriod = -1.0;
        lastCrossing = -1.0;

        const auto period = sampleRate / settings.cutoffHz;
        increment = 1.0 / ((double) settings.divisions * period);
        crossings = 0;
        correctionLeft = 0;

        phase = (now - lastUp + groupDelaySamples (settings.cutoffHz)) * increment;
        phase -= std::floor (phase);

        armed = false;
        candidate = -1.0;
    }

    // The largest value over the last windowLength samples: a running maximum, its queue
    // allocated at prepare.
    double windowPeak (double value) noexcept
    {
        const auto size = (int) peaks.size();

        while (peakCount > 0 && peaks[(size_t) ((peakFront + peakCount - 1) % size)].value <= value)
            --peakCount;

        peaks[(size_t) ((peakFront + peakCount) % size)] = { value, now };
        ++peakCount;

        while (peaks[(size_t) peakFront].index <= now - (double) windowLength)
        {
            peakFront = (peakFront + 1) % size;
            --peakCount;
        }

        return peaks[(size_t) peakFront].value;
    }

    void trackCrossings (double band) noexcept
    {
        const auto hysteresis = 0.1 * envelope;

        // Where an upward zero crossing happened, between the last sample and this one.
        if (previous <= 0.0 && band > 0.0)
            candidate = now - 1.0 + (-previous) / (band - previous);

        previous = band;

        if (band < -hysteresis)
            armed = true;

        if (! armed || band <= hysteresis || candidate < 0.0 || envelope <= settings.sensitivityGain)
            return;

        // A confirmed crossing.
        armed = false;
        const auto crossing = candidate;
        candidate = -1.0;

        // Revision 2: a start from silence forgets the last note's pitch.
        if (settings.revision >= 2 && ! running)
        {
            lastPeriod = previousPeriod = -1.0;
            lastCrossing = -1.0;
        }

        const auto period = lastCrossing >= 0.0 ? crossing - lastCrossing : -1.0;
        lastCrossing = crossing;

        const auto minPeriod = sampleRate / 400.0, maxPeriod = sampleRate / 15.0;
        const auto validPeriod = period >= minPeriod && period <= maxPeriod;

        if (validPeriod)
        {
            previousPeriod = lastPeriod;
            lastPeriod = period;
        }

        // The next period, predicted from the last two: a kick's pitch falls roughly
        // geometrically, so the trend carries on. Clamped, so one odd crossing can't throw it.
        auto usePeriod = lastPeriod > 0.0 ? lastPeriod : sampleRate / (0.8 * settings.cutoffHz);

        if (lastPeriod > 0.0 && previousPeriod > 0.0)
            usePeriod = lastPeriod * std::clamp (lastPeriod / previousPeriod, 0.77, 1.3);
        increment = 1.0 / ((double) settings.divisions * usePeriod);

        // The detector's filters delay the band. Its crossing really happened that much
        // earlier, so the sub lines up with the kick itself.
        const auto delay = groupDelaySamples (sampleRate / usePeriod);
        const auto since = now - crossing + delay;

        if (! running)
        {
            running = true;
            crossings = 0;
            phase = since * increment;
            phase -= std::floor (phase);
            correctionLeft = 0;
            return;
        }

        crossings = (crossings + 1) % settings.divisions;

        // Where a perfect divider's phase would be now, and the error spread over the next period.
        auto target = (double) crossings / (double) settings.divisions + since * increment;
        target -= std::floor (target);

        auto error = target - phase;
        error -= std::round (error);

        correctionLeft = std::max (1, (int) usePeriod);
        correction = error / (double) correctionLeft;
    }

    // The detector's delay at a frequency, from its phase: the 4th-order low-pass at Cutoff and
    // the 2nd-order high-pass at 20 Hz.
    double groupDelaySamples (double hz) const noexcept
    {
        const auto lowPassPhase = [] (double ratio, double q) { return std::atan2 (ratio / q, 1.0 - ratio * ratio); };

        const auto r = hz / settings.cutoffHz;
        const auto lag = lowPassPhase (r, 0.54119610014619698) + lowPassPhase (r, 1.3065629648763766);
        const auto lead = std::numbers::pi - lowPassPhase (hz / 20.0, std::numbers::sqrt2 * 0.5);
        const auto radians = lag - lead;

        // Negative where the 20 Hz high-pass's lead wins: the band's crossing came early.
        return radians / (2.0 * std::numbers::pi * hz) * sampleRate;
    }

    double sampleRate = 48000.0;
    Settings settings;

    fancy::dsp::SvfCoefficients highPass20, detectorCoefficients[2], outputCoefficients[2];
    fancy::dsp::Svf dcBlock, detector[2], output[2];
    fancy::dsp::Biquad subsonic;

    double attack = 0.0, release = 0.0, gateStep = 0.0;
    double envelope = 0.0, previous = 0.0, candidate = -1.0, lastCrossing = -1.0, lastPeriod = -1.0, previousPeriod = -1.0;
    bool armed = false, running = false;
    int crossings = 0;
    double phase = 0.0, increment = 0.0, correction = 0.0;
    int correctionLeft = 0;
    double gate = 0.0;
    double now = 0.0;

    // Revision 2.
    struct Peak
    {
        double value = 0.0, index = -1.0e30;
    };

    double onsetAttack = 0.0, onsetRelease = 0.0, onsetAverage = 0.0, crossfadeStep = 0.0;
    int onsetGap = 1920, windowLength = 1200;
    double onsetFast = 0.0, onsetSlow = 0.0;
    int onsetSince = 1 << 30, onsetsFound = 0;
    double lastUp = -1.0, oldPhase = 0.0, oldIncrement = 0.0, crossfade = 0.0;
    std::vector<Peak> peaks;
    int peakFront = 0, peakCount = 0;
};
