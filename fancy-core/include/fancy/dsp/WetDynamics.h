#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

// Ducking and a level gate for a reverb's wet signal, driven by a detector level (a peak sample
// value). The same arithmetic as Fancy Room's (docs/room.md, decision 7, and its Phase 4 Wave 1
// gate), shared so Fancy Verb has them too (docs/verb.md, Phase 4 Wave 2).
namespace fancy::dsp
{

inline double wetCoefficient (double milliseconds, double rate) noexcept
{
    return 1.0 - std::exp (-1.0 / (milliseconds * 0.001 * rate));
}

// The smallest level v, from 1e-9 up, for which 20 log10 (v) > thresholdDb, found by bisection
// over the doubles themselves, so "max (level, 1e-9) >= it" is the dB test to the bit with no
// log10 per sample (Phase 6, P6-CORE-10). NaN if no level passes, which no comparison passes
// either. Not for every sample: up to 64 log10 calls.
inline double smallestLevelOverDb (double thresholdDb) noexcept
{
    const auto over = [thresholdDb] (double level) { return 20.0 * std::log10 (level) > thresholdDb; };

    constexpr double floor = 1.0e-9;
    const auto infinity = std::numeric_limits<double>::infinity();

    if (over (floor))
        return floor;

    if (! over (infinity))
        return std::numeric_limits<double>::quiet_NaN();

    // Positive doubles sort as their bit patterns do. Under: not over; above: over.
    auto under = std::bit_cast<std::uint64_t> (floor);
    auto above = std::bit_cast<std::uint64_t> (infinity);

    while (above - under > 1)
    {
        const auto middle = under + (above - under) / 2;

        if (over (std::bit_cast<double> (middle)))
            above = middle;
        else
            under = middle;
    }

    return std::bit_cast<double> (above);
}

// A peak detector sets how far down the wet goes: up to 24 dB x amount, fully above -20 dBFS and
// not at all below -50. The reduction follows in dB with 10 ms attack and 300 ms release.
class WetDucker
{
public:
    static constexpr double depthDb = 24.0, fullDb = -20.0, noneDb = -50.0;

    void prepare (double rate) noexcept
    {
        attack = wetCoefficient (10.0, rate);
        release = wetCoefficient (300.0, rate);
        peakRelease = wetCoefficient (50.0, rate);   // rides over the waveform's zero crossings
        quietBelow = smallestLevelOverDb (noneDb);
        reset();
    }

    void reset() noexcept { envelope = peak = 0.0; }

    // The wet gain for this sample. Exactly 1 while amount is 0 and nothing is left to release.
    double process (double level, double amount) noexcept
    {
        peak = level > peak ? level : peak + (level - peak) * peakRelease;

        if (amount <= 0.0 && envelope <= 0.0)
            return 1.0;

        // At or under -50 dB the clamp gives 0: no log10 needed for a quiet wet (P6-CORE-10).
        const auto fraction = std::max (peak, 1.0e-9) < quietBelow
                                  ? 0.0
                                  : std::clamp ((20.0 * std::log10 (std::max (peak, 1.0e-9)) - noneDb) / (fullDb - noneDb), 0.0, 1.0);
        const auto wanted = depthDb * amount * fraction;
        envelope += (wanted - envelope) * (wanted > envelope ? attack : release);

        if (envelope < 1.0e-6)
            envelope = 0.0;

        // pow (10, 0) is exactly 1.
        return envelope == 0.0 ? 1.0 : std::pow (10.0, -envelope / 20.0);
    }

    bool isIdle() const noexcept { return envelope <= 0.0; }

private:
    double attack = 1.0, release = 1.0, peakRelease = 1.0;
    double envelope = 0.0, peak = 0.0;
    double quietBelow = 0.0;
};

// Open while the detector is over the threshold; after Hold under it, a linear fade over Decay.
// It opens again over 1 ms.
class WetGate
{
public:
    void prepare (double newRate) noexcept
    {
        rate = newRate;
        openStep = 1.0 / std::max (1.0, 0.001 * rate);
        reset();
    }

    void reset() noexcept
    {
        gain = 1.0;
        holdCount = 0;
    }

    // The wet gain for this sample. Exactly 1 while off and fully open.
    double process (double level, bool on, double thresholdDb, double holdMs, double decayMs) noexcept
    {
        if (! on && gain >= 1.0)
            return 1.0;

        const auto holdSamples = (int) (std::clamp (holdMs, 10.0, 500.0) * 0.001 * rate);
        const auto closeStep = 1.0 / std::max (1.0, std::clamp (decayMs, 5.0, 500.0) * 0.001 * rate);
        // The threshold as a level, found again only when it moves (P6-CORE-10).
        if (on && thresholdDb != cachedThresholdDb)
        {
            cachedThresholdDb = thresholdDb;
            openLevel = smallestLevelOverDb (thresholdDb);
        }

        const auto open = ! on || std::max (level, 1.0e-9) >= openLevel;

        if (open)
        {
            holdCount = holdSamples;
            gain = std::min (1.0, gain + openStep);
        }
        else if (holdCount > 0)
        {
            --holdCount;
            gain = std::min (1.0, gain + openStep);
        }
        else
        {
            gain = std::max (0.0, gain - closeStep);
        }

        return gain;
    }

    double getGain() const noexcept { return gain; }

private:
    double rate = 48000.0, openStep = 1.0, gain = 1.0;
    double cachedThresholdDb = std::numeric_limits<double>::quiet_NaN(), openLevel = 0.0;
    int holdCount = 0;
};

} // namespace fancy::dsp
