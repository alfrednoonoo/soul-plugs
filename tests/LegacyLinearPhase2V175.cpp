#include "LegacyLinearPhase2V175.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace eq
{

namespace
{
constexpr int shortestLength = 2048;
constexpr int shortestOrder = 11;

int rateScale (double sampleRate) noexcept
{
    auto scale = 1;

    while (scale < 8 && sampleRate > 50000.0 * scale)
        scale *= 2;

    return scale;
}
} // namespace

void LegacyLinearPhase2V175::prepare (double sampleRate)
{
    rate = sampleRate;

    const auto scale = rateScale (sampleRate);
    baseLength = shortestLength * scale;

    const auto scaleOrder = scale == 8 ? 3 : (scale == 4 ? 2 : (scale == 2 ? 1 : 0));

    for (int i = 0; i < numLengths; ++i)
        designFfts[(size_t) i] = std::make_unique<juce::dsp::FFT> (shortestOrder + scaleOrder + i);

    const auto longest = firLength (numLengths - 1);

    // Inputs L and R, up to four kernels, outputs L and R; one partition size per length.
    convolver.prepare (partitionSize (numLengths - 1), 2, maxFirs, numPartitions, 2, numLengths);

    designSpectrum.assign ((size_t) longest * 2, 0.0f);
    designImpulse.assign ((size_t) longest, 0.0f);

    for (auto& gains : designGains)
        gains.assign ((size_t) longest / 2 + 1, 0.0f);

    for (auto& impulse : impulses)
        impulse.assign ((size_t) longest, 0.0);

    combined.assign ((size_t) longest, 0.0);

    setLength (0);
}

void LegacyLinearPhase2V175::clear() noexcept
{
    convolver.clear();
}

void LegacyLinearPhase2V175::setLength (int lengthIndex) noexcept
{
    convolver.setPartitionSize (partitionSize (lengthIndex), lengthIndex);
}

void LegacyLinearPhase2V175::design (const std::array<BandSpec, maxBands>& bands, int lengthIndex, bool stereoBus) noexcept
{
    const auto slot = convolver.beginDesign (partitionSize (lengthIndex));

    if (slot < 0)
        return;

    const auto length = firLength (lengthIndex);
    const auto half = length / 2;

    std::array<BandFilter, maxBands> filters;
    std::array<eq::Channel, maxBands> bandChannels;

    auto anyLeftRight = false, anyMidSide = false;

    for (int b = 0; b < maxBands; ++b)
    {
        const auto& spec = bands[(size_t) b];
        const auto channel = stereoBus && spec.on ? spec.channel : eq::Channel::stereo;

        filters[(size_t) b] = eq::design (spec, rate);
        bandChannels[(size_t) b] = channel;

        anyLeftRight = anyLeftRight || channel == eq::Channel::left || channel == eq::Channel::right;
        anyMidSide = anyMidSide || channel == eq::Channel::mid || channel == eq::Channel::side;
    }

    const auto routing = anyLeftRight ? (anyMidSide ? Routing::matrix : Routing::leftRight)
                                      : (anyMidSide ? Routing::midSide : Routing::same);
    const auto numFirs = routing == Routing::same ? 1 : (routing == Routing::matrix ? 4 : 2);

    // From here to the windowed impulses and the correction curve: LinearPhase::design, as it is.
    const auto gainsAt = [&] (double sinSquared, double* gains)
    {
        if (routing == Routing::same)
        {
            auto power = 1.0;

            for (const auto& filter : filters)
                power *= filter.powerAt (sinSquared);

            gains[0] = std::sqrt (power);
        }
        else if (routing != Routing::matrix)
        {
            const auto first = routing == Routing::leftRight ? eq::Channel::left : eq::Channel::mid;
            auto powerFirst = 1.0, powerSecond = 1.0;

            for (int b = 0; b < maxBands; ++b)
            {
                const auto power = filters[(size_t) b].powerAt (sinSquared);
                const auto channel = bandChannels[(size_t) b];

                if (channel == eq::Channel::stereo || channel == first)
                    powerFirst *= power;

                if (channel == eq::Channel::stereo || channel != first)
                    powerSecond *= power;
            }

            gains[0] = std::sqrt (powerFirst);
            gains[1] = std::sqrt (powerSecond);
        }
        else
        {
            double t00 = 1.0, t01 = 0.0, t10 = 0.0, t11 = 1.0;

            for (int b = 0; b < maxBands; ++b)
            {
                const auto h = std::sqrt (filters[(size_t) b].powerAt (sinSquared));

                switch (bandChannels[(size_t) b])
                {
                    case eq::Channel::left:  t00 *= h; t01 *= h; break;
                    case eq::Channel::right: t10 *= h; t11 *= h; break;

                    case eq::Channel::mid:
                    case eq::Channel::side:
                    {
                        const auto same = 0.5 * (h + 1.0);
                        const auto cross = bandChannels[(size_t) b] == eq::Channel::mid ? 0.5 * (h - 1.0) : 0.5 * (1.0 - h);

                        const auto n00 = same * t00 + cross * t10, n01 = same * t01 + cross * t11;
                        const auto n10 = cross * t00 + same * t10, n11 = cross * t01 + same * t11;

                        t00 = n00; t01 = n01; t10 = n10; t11 = n11;
                        break;
                    }

                    case eq::Channel::stereo:
                    default: t00 *= h; t01 *= h; t10 *= h; t11 *= h; break;
                }
            }

            gains[0] = t00;
            gains[1] = t01;
            gains[2] = t10;
            gains[3] = t11;
        }
    };

    for (int k = 0; k <= half; ++k)
    {
        const auto s = std::sin (std::numbers::pi * (double) k / (double) length);
        double gains[maxFirs] {};
        gainsAt (s * s, gains);

        for (int f = 0; f < numFirs; ++f)
            designGains[(size_t) f][(size_t) k] = (float) gains[f];
    }

    std::array<std::array<double, curvePoints>, maxFirs> realised {};
    std::array<double, curvePoints> pointW {};

    for (int point = 0; point < curvePoints; ++point)
        pointW[(size_t) point] = 2.0 * std::numbers::pi * std::min (curveHz (point), 0.499 * rate) / rate;

    for (int f = 0; f < numFirs; ++f)
    {
        std::fill (designSpectrum.begin(), designSpectrum.end(), 0.0f);

        for (int k = 0; k <= half; ++k)
            designSpectrum[(size_t) k * 2] = designGains[(size_t) f][(size_t) k];

        designFfts[(size_t) lengthIndex]->performRealOnlyInverseTransform (designSpectrum.data());

        for (int n = 0; n < length; ++n)
        {
            const auto phase = 2.0 * std::numbers::pi * (double) n / (double) length;
            const auto blackman = 0.42 - 0.5 * std::cos (phase) + 0.08 * std::cos (2.0 * phase);

            designImpulse[(size_t) n] = designSpectrum[(size_t) ((n + half) % length)] * (float) blackman;
        }

        for (int point = 0; point < curvePoints; ++point)
        {
            const auto twoCos = 2.0 * std::cos (pointW[(size_t) point]);
            auto previous = 1.0, now = twoCos * 0.5;
            auto sum = (double) designImpulse[(size_t) half];

            for (int m = 1; m < half; ++m)
            {
                sum += ((double) designImpulse[(size_t) (half + m)] + (double) designImpulse[(size_t) (half - m)]) * now;
                const auto next = twoCos * now - previous;
                previous = now;
                now = next;
            }

            realised[(size_t) f][(size_t) point] = sum;
        }

        for (int n = 0; n < length; ++n)
            impulses[(size_t) f][(size_t) n] = (double) designImpulse[(size_t) n];
    }

    const auto pathOf = [routing] (const double* a, int path)
    {
        switch (routing)
        {
            case Routing::same:      return a[0];
            case Routing::leftRight: return path == pathLeft ? a[0] : path == pathRight ? a[1] : 0.5 * (a[0] + a[1]);
            case Routing::midSide:   return path == pathMid ? a[0] : path == pathSide ? a[1] : 0.5 * (a[0] + a[1]);
            case Routing::matrix:
            default:
                return path == pathLeft ? a[0] : path == pathRight ? a[3]
                     : path == pathMid ? 0.5 * (a[0] + a[1] + a[2] + a[3]) : 0.5 * (a[0] - a[1] - a[2] + a[3]);
        }
    };

    for (int point = 0; point < curvePoints; ++point)
    {
        const auto s = std::sin (0.5 * pointW[(size_t) point]);
        double ideal[maxFirs] {}, actual[maxFirs] {};
        gainsAt (s * s, ideal);

        for (int f = 0; f < numFirs; ++f)
            actual[f] = realised[(size_t) f][(size_t) point];

        for (int path = 0; path < numPaths; ++path)
        {
            const auto wanted = std::abs (pathOf (ideal, path)), got = std::abs (pathOf (actual, path));
            const auto db = 20.0 * std::log10 (std::max (got, 1.0e-6) / std::max (wanted, 1.0e-6));
            correction[(size_t) path][(size_t) point].store ((float) db, std::memory_order_relaxed);
        }
    }

    // The kernels and each output's pairs for this routing.
    using Pair = fancy::dsp::UniformConvolver::Pair;

    const auto route = [&] (int output, Pair a, int count, Pair b = {})
    {
        const Pair pairs[] { a, b };
        convolver.setSlotRouting (slot, output, pairs, count);
    };

    switch (routing)
    {
        case Routing::same:
            convolver.setKernel (slot, 0, impulses[0].data(), length);
            route (0, { 0, 0 }, 1);
            route (1, { 1, 0 }, 1);
            break;

        case Routing::leftRight:
            convolver.setKernel (slot, 0, impulses[0].data(), length);
            convolver.setKernel (slot, 1, impulses[1].data(), length);
            route (0, { 0, 0 }, 1);
            route (1, { 1, 1 }, 1);
            break;

        case Routing::midSide:
            for (int n = 0; n < length; ++n)
                combined[(size_t) n] = 0.5 * (impulses[0][(size_t) n] + impulses[1][(size_t) n]);

            convolver.setKernel (slot, 0, combined.data(), length);

            for (int n = 0; n < length; ++n)
                combined[(size_t) n] = 0.5 * (impulses[0][(size_t) n] - impulses[1][(size_t) n]);

            convolver.setKernel (slot, 1, combined.data(), length);
            route (0, { 0, 0 }, 2, { 1, 1 });
            route (1, { 0, 1 }, 2, { 1, 0 });
            break;

        case Routing::matrix:
        default:
            for (int f = 0; f < 4; ++f)
                convolver.setKernel (slot, f, impulses[(size_t) f].data(), length);

            route (0, { 0, 0 }, 2, { 1, 1 });
            route (1, { 0, 2 }, 2, { 1, 3 });
            break;
    }

    convolver.publish (slot, lengthIndex);
}

void LegacyLinearPhase2V175::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    // In place: the convolver reads each piece of input before it writes that piece of output.
    // On a mono bus the left signal is both inputs, so a two-FIR design from before the bus was
    // known gives the left channel through its first FIR (L/R) or M FIR (M/S), as LinearPhase does.
    const float* inputs[2] { channels[0], numChannels > 1 ? channels[1] : channels[0] };
    float* outputs[2] { channels[0], numChannels > 1 ? channels[1] : nullptr };
    convolver.process (inputs, outputs, numSamples);
}

} // namespace eq
