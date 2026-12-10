#include <fancy/dsp/LinearCrossover2.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace fancy::dsp
{

namespace
{
constexpr int basePartition = 512;
constexpr double kaiserBeta = 10.06; // about -100 dB in the stopband, as LinearCrossover

double besselI0 (double x) noexcept
{
    auto sum = 1.0, term = 1.0;

    for (int k = 1; k < 64; ++k)
    {
        term *= (x * 0.5 / (double) k) * (x * 0.5 / (double) k);
        sum += term;

        if (term < 1.0e-16 * sum)
            break;
    }

    return sum;
}
} // namespace

void LinearCrossover2::prepare (double sampleRate)
{
    rate = sampleRate;

    // The same time span at every sample rate, in whole doublings, as LinearCrossover.
    auto scale = 1;

    while (rate / (double) scale > 72000.0)
        scale *= 2;

    partition = basePartition * scale;
    length = partition * numPartitions - 1;

    convolver.prepare (partition, numChannels, maxBands, numPartitions, numChannels * maxBands);

    for (int band = 0; band < maxBands; ++band)
    {
        for (int channel = 0; channel < numChannels; ++channel)
        {
            const UniformConvolver::Pair pair { channel, band };
            convolver.setRouting (outputIndex (band, channel), &pair, 1);
        }
    }

    previousLow.assign ((size_t) length, 0.0);
    currentLow.assign ((size_t) length, 0.0);
    impulse.assign ((size_t) length, 0.0);

    const auto latency = getLatencySamples();
    auto ring = 1;

    while (ring < latency + partition + 1)
        ring *= 2;

    delayMask = ring - 1;
    delayWrite = 0;

    for (auto& line : delayLine)
        line.assign ((size_t) ring, 0.0f);

    for (auto& scratch : bandScratch)
        scratch.assign ((size_t) partition, 0.0f);

    convolver.reset (activeBands);
}

void LinearCrossover2::setBandCount (int bands) noexcept
{
    activeBands = bands;
    convolver.reset (bands);

    for (auto& line : delayLine)
        std::fill (line.begin(), line.end(), 0.0f);

    delayWrite = 0;
}

int LinearCrossover2::lowPassLength (double crossover) const noexcept
{
    if (! scaledTransitions)
        return length;

    // Kaiser's estimate for a transition of half the crossover at this beta's attenuation.
    const auto attenuation = kaiserBeta / 0.1102 + 8.7;
    const auto width = 2.285 * 2.0 * std::numbers::pi * 0.5 * crossover / rate;
    const auto taps = (int) std::ceil ((attenuation - 8.0) / width) + 1;
    return std::clamp (taps | 1, 3, length);
}

void LinearCrossover2::design (const double* crossovers, int bands) noexcept
{
    const auto slot = convolver.beginDesign();

    if (slot < 0)
        return;

    const auto centre = (length - 1) / 2;
    std::fill (previousLow.begin(), previousLow.end(), 0.0);

    for (int band = 0; band < bands; ++band)
    {
        std::fill (currentLow.begin(), currentLow.end(), 0.0);

        if (band < bands - 1)
        {
            // A windowed sinc of its own length, centred where the full-length one is.
            const auto cutoff = crossovers[band] / rate;
            const auto taps = lowPassLength (crossovers[band]);
            const auto half = (taps - 1) / 2;
            const auto i0Beta = besselI0 (kaiserBeta);
            auto sum = 0.0;

            for (int m = -half; m <= half; ++m)
            {
                const auto x = (double) m;
                const auto sinc = m == 0 ? 2.0 * cutoff
                                         : std::sin (2.0 * std::numbers::pi * cutoff * x) / (std::numbers::pi * x);
                const auto r = x / (double) half;
                const auto window = besselI0 (kaiserBeta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0Beta;
                currentLow[(size_t) (centre + m)] = sinc * window;
                sum += currentLow[(size_t) (centre + m)];
            }

            for (int m = -half; m <= half; ++m)
                currentLow[(size_t) (centre + m)] /= sum;
        }
        else
        {
            // The whole signal, so that the bands add up to a delta.
            currentLow[(size_t) centre] = 1.0;
        }

        for (int n = 0; n < length; ++n)
            impulse[(size_t) n] = currentLow[(size_t) n] - previousLow[(size_t) n];

        convolver.setKernel (slot, band, impulse.data(), length);
        std::swap (previousLow, currentLow);
    }

    convolver.publish (slot, bands);
}

void LinearCrossover2::copyLeftToRight() noexcept
{
    convolver.copyInput (0, 1);

    for (int band = 0; band < maxBands; ++band)
        convolver.copyOutput (outputIndex (band, 0), outputIndex (band, 1));

    std::copy (delayLine[0].begin(), delayLine[0].end(), delayLine[1].begin());
}

void LinearCrossover2::process (const float* left, const float* right, const float* keyLeft, const float* keyRight,
                                double* bands, double* keyBands, int stride, int numSamples, bool mono) noexcept
{
    const auto withKey = keyBands != nullptr;
    const std::array<const float*, numChannels> sources { left, mono ? nullptr : right,
                                                          withKey ? keyLeft : nullptr, withKey ? keyRight : nullptr };

    auto allWanted = true;

    for (int band = 0; band < activeBands; ++band)
        allWanted = allWanted && ((wantedBands >> band) & 1u) != 0;

    // MULTICOMP-6: with every band wanted, the last one comes from the others.
    const auto subtract = allWanted;
    const auto lastBand = activeBands - 1;
    const auto latency = getLatencySamples();

    const auto runs = [&] (int band) noexcept
    {
        if (band >= activeBands)
            return false;

        if (subtract)
            return band < lastBand;

        return ((wantedBands >> band) & 1u) != 0;
    };

    std::array<const float*, numChannels> inputs {};
    std::array<float*, numChannels * maxBands> outputs {};

    for (int done = 0; done < numSamples;)
    {
        const auto n = std::min (numSamples - done, convolver.samplesToBoundary());
        const auto fromKernels = convolver.hasKernels();

        for (int channel = 0; channel < numChannels; ++channel)
        {
            inputs[(size_t) channel] = sources[(size_t) channel] != nullptr ? sources[(size_t) channel] + done : nullptr;

            for (int band = 0; band < maxBands; ++band)
                outputs[(size_t) outputIndex (band, channel)] = (inputs[(size_t) channel] != nullptr && runs (band))
                                                                    ? bandScratch[(size_t) outputIndex (band, channel)].data()
                                                                    : nullptr;
        }

        convolver.process (inputs.data(), outputs.data(), n);

        for (int channel = 0; channel < numChannels; ++channel)
        {
            const auto* source = inputs[(size_t) channel];

            if (source == nullptr)
                continue;

            auto& line = delayLine[(size_t) channel];
            auto* destination = channel < 2 ? bands : keyBands;
            const auto side = channel % 2;

            for (int i = 0; i < n; ++i)
            {
                const auto write = (delayWrite + i) & delayMask;
                line[(size_t) write] = source[i];
                const auto delayed = (double) line[(size_t) ((write - latency) & delayMask)];
                const auto at = done + i;
                auto sum = 0.0;

                for (int band = 0; band < activeBands; ++band)
                {
                    double value;

                    if (subtract && band == lastBand)
                        value = fromKernels ? delayed - sum : 0.0;
                    else if (runs (band))
                        value = (double) bandScratch[(size_t) outputIndex (band, channel)][(size_t) i];
                    else
                        continue;

                    sum += value;

                    if (((wantedBands >> band) & 1u) != 0)
                        destination[(band * 2 + side) * stride + at] = value;
                }
            }
        }

        delayWrite = (delayWrite + n) & delayMask;
        done += n;
    }
}

} // namespace fancy::dsp
