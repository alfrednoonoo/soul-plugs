#pragma once

#include <cmath>

namespace fancy::dsp
{

// One-pole smoother. It lands exactly on the target once close, so a settled
// parameter produces bit-identical output and lets callers skip recalculation.
class Smoother
{
public:
    void setTime (double milliseconds, double sampleRate) noexcept
    {
        const auto samples = milliseconds * 0.001 * sampleRate;
        coefficient = samples > 0.0 ? 1.0 - std::exp (-1.0 / samples) : 1.0;
    }

    void snapTo (double value) noexcept
    {
        current = target = value;
    }

    void setTarget (double value) noexcept
    {
        target = value;
    }

    void snapToTarget() noexcept
    {
        current = target;
    }

    double next() noexcept
    {
        if (current != target)
        {
            const auto previous = current;
            current += (target - current) * coefficient;

            // Far from zero, a step can be smaller than half the spacing between doubles before
            // the 1e-9 test passes (0 to 20000 Hz at 20 ms stops 1.7e-9 short), and then it never
            // moves again. Landing there changes the value by under 2e-9 (P6-CORE-2); a smoother
            // that still moves is untouched, so its output is bit-identical.
            if (current == previous || std::abs (target - current) < 1.0e-9)
                current = target;
        }

        return current;
    }

    // Advances n samples, exactly as n calls to next() would, and stops early once settled.
    void skip (int numSamples) noexcept
    {
        for (int i = 0; i < numSamples && current != target; ++i)
            next();
    }

    bool isSettled() const noexcept { return current == target; }
    bool isSmoothing() const noexcept { return current != target; }
    double getTarget() const noexcept { return target; }
    double getCurrent() const noexcept { return current; }

private:
    double coefficient = 1.0;
    double current = 0.0;
    double target = 0.0;
};

} // namespace fancy::dsp
