#include "VerbW3.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace verb
{

// SpectralFreeze -----------------------------------------------------------------------------

void SpectralFreeze::prepare (double sampleRate)
{
    // 4096 points at 44.1 and 48 kHz, twice that at 88.2 and 96, and so on: the same frame in time.
    auto factor = 1;

    while (sampleRate / 48000.0 >= 1.5 * (double) factor)
        factor *= 2;

    size = baseSize * factor;
    hop = size / 4;
    bins = size / 2 + 1;
    shortSize = size;
    longSize = longBaseSize * factor;
    useLong = capturing = false;

    // P6-VERB-S2: room for revision 2's eight long frames, and for the samples written while
    // they're analysed over a few chunks (at most eight chunks of under 512 samples, as a chunk of
    // 512 or more takes two frames or more), so none of theirs is overwritten before it's read.
    historySize = 1;

    while (historySize < longSize + (numFrames - 1) * (longSize / 4) + 8192 + 1)
        historySize <<= 1;

    historyMask = historySize - 1;

    auto order = 0;

    while ((1 << order) < size)
        ++order;

    fft = std::make_unique<juce::dsp::FFT> (order);
    buffer.assign ((size_t) (2 * size), 0.0f);
    window.resize ((size_t) size);

    for (int n = 0; n < size; ++n)
        window[(size_t) n] = (float) (0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * (double) n / (double) size));

    // Whatever scaling this FFT's inverse uses, the frames come back at the level they went in.
    std::fill (buffer.begin(), buffer.end(), 0.0f);
    buffer[0] = 1.0f;
    fft->performRealOnlyForwardTransform (buffer.data(), true);
    fft->performRealOnlyInverseTransform (buffer.data());
    inverseCorrection = std::abs (buffer[0]) > 1.0e-12f ? 1.0 / (double) buffer[0] : 1.0;

    // The same for the complex inverse that synthesises both channels at once.
    pairFft.prepare (order);
    packed.assign ((size_t) size, { 1.0f, 0.0f });
    unpacked.assign ((size_t) size, { 0.0f, 0.0f });
    pairFft.perform (packed.data(), unpacked.data(), true);
    complexCorrection = std::abs (unpacked[0].real()) > 1.0e-12f ? 1.0 / (double) unpacked[0].real() : 1.0;

    for (auto* buffer : { &captureRe, &captureIm, &captureOutRe, &captureOutIm })
        buffer->assign ((size_t) longSize, 0.0f);

    // P6-VERB-S2: the long frames' transform, window and correction, and room for their spectra.
    {
        auto longOrder = order;

        while ((1 << longOrder) < longSize)
            ++longOrder;

        longFft.prepare (longOrder);
        packed.assign ((size_t) longSize, { 1.0f, 0.0f });
        unpacked.assign ((size_t) longSize, { 0.0f, 0.0f });
        longFft.perform (packed.data(), unpacked.data(), true);
        longCorrection = std::abs (unpacked[0].real()) > 1.0e-12f ? 1.0 / (double) unpacked[0].real() : 1.0;
        std::fill (packed.begin(), packed.end(), juce::dsp::Complex<float> { 0.0f, 0.0f });
        std::fill (unpacked.begin(), unpacked.end(), juce::dsp::Complex<float> { 0.0f, 0.0f });

        longWindow.resize ((size_t) longSize);

        for (int n = 0; n < longSize; ++n)
            longWindow[(size_t) n] = (float) (0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * (double) n / (double) longSize));
    }

    stepCos.resize ((size_t) stepCount);
    stepSin.resize ((size_t) stepCount);

    for (int i = 0; i < stepCount; ++i)
    {
        stepCos[(size_t) i] = std::cos (2.0 * std::numbers::pi * (double) i / (double) stepCount);
        stepSin[(size_t) i] = std::sin (2.0 * std::numbers::pi * (double) i / (double) stepCount);
    }

    // Random phases add frames by power: a Hann window's mean square is 3/8, and four of them
    // overlapping at a quarter hop sum to 3/2 in power.
    scale = 1.0 / std::sqrt (0.375 * 1.5);

    const auto longBins = longSize / 2 + 1;

    for (int ch = 0; ch < 2; ++ch)
    {
        history[(size_t) ch].assign ((size_t) historySize, 0.0f);
        accumulator[(size_t) ch].assign ((size_t) longSize, 0.0f);
        magnitude[(size_t) ch].assign ((size_t) longBins, 0.0f);
        phaseRe[(size_t) ch].assign ((size_t) longBins, 1.0);
        phaseIm[(size_t) ch].assign ((size_t) longBins, 0.0);
        longPower[(size_t) ch].assign ((size_t) longBins, 0.0f);
        longPhaseRe[(size_t) ch].assign ((size_t) longBins, 1.0);
        longPhaseIm[(size_t) ch].assign ((size_t) longBins, 0.0);
    }

    reset();
}

void SpectralFreeze::reset() noexcept
{
    for (int ch = 0; ch < 2; ++ch)
    {
        std::fill (history[(size_t) ch].begin(), history[(size_t) ch].end(), 0.0f);
        std::fill (accumulator[(size_t) ch].begin(), accumulator[(size_t) ch].end(), 0.0f);
        std::fill (magnitude[(size_t) ch].begin(), magnitude[(size_t) ch].end(), 0.0f);
        std::fill (phaseRe[(size_t) ch].begin(), phaseRe[(size_t) ch].end(), 1.0);
        std::fill (phaseIm[(size_t) ch].begin(), phaseIm[(size_t) ch].end(), 0.0);
    }

    historyWrite = 0;
    position = 0;
    accumulatorStart = 0;
    seed = 0x9e3779b9u;

    // Back to the short frames, as prepare() leaves them.
    size = shortSize;
    hop = size / 4;
    bins = size / 2 + 1;
    useLong = capturing = false;
    framesDone = 0;
}

void SpectralFreeze::push (double left, double right) noexcept
{
    history[0][(size_t) historyWrite] = std::isfinite (left) ? (float) left : 0.0f;
    history[1][(size_t) historyWrite] = std::isfinite (right) ? (float) right : 0.0f;
    historyWrite = (historyWrite + 1) & historyMask;
}

// A random step: the generator's top stepBits bits pick one of stepCount angles round the circle.
int SpectralFreeze::nextStep() noexcept
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return (int) (seed >> (32 - stepBits));
}

void SpectralFreeze::capture() noexcept
{
    // Revisions 0 and 1 always freeze in short frames (P6-VERB-S2 is revision 2's).
    size = shortSize;
    hop = size / 4;
    bins = size / 2 + 1;
    useLong = capturing = false;

    if (pairedCapture)
    {
        analysePaired();

        for (int ch = 0; ch < 2; ++ch)
        {
            for (auto& value : magnitude[(size_t) ch])
                value = std::sqrt (value / (float) numFrames);

            std::fill (accumulator[(size_t) ch].begin(), accumulator[(size_t) ch].end(), 0.0f);
        }

        position = 0;
        accumulatorStart = 0;

        for (int offset = 3; offset >= 0; --offset)
            addFrame (offset);

        return;
    }

    for (int ch = 0; ch < 2; ++ch)
    {
        auto& power = magnitude[(size_t) ch];
        std::fill (power.begin(), power.end(), 0.0f);

        for (int frame = 0; frame < numFrames; ++frame)
        {
            const auto start = historyWrite - size - (numFrames - 1 - frame) * hop;

            for (int n = 0; n < size; ++n)
                buffer[(size_t) n] = window[(size_t) n] * history[(size_t) ch][(size_t) ((start + n) & historyMask)];

            std::fill (buffer.begin() + size, buffer.end(), 0.0f);
            fft->performRealOnlyForwardTransform (buffer.data(), true);

            for (int k = 0; k < bins; ++k)
            {
                const auto re = (double) buffer[(size_t) (2 * k)], im = (double) buffer[(size_t) (2 * k + 1)];
                const auto squared = re * re + im * im;
                power[(size_t) k] += (float) squared;

                if (frame == numFrames - 1)
                {
                    const auto length = std::sqrt (squared);
                    phaseRe[(size_t) ch][(size_t) k] = length > 1.0e-20 ? re / length : 1.0;
                    phaseIm[(size_t) ch][(size_t) k] = length > 1.0e-20 ? im / length : 0.0;
                }
            }
        }

        for (auto& value : power)
            value = std::sqrt (value / (float) numFrames);

        std::fill (accumulator[(size_t) ch].begin(), accumulator[(size_t) ch].end(), 0.0f);
    }

    position = 0;
    accumulatorStart = 0;

    for (int offset = 3; offset >= 0; --offset)
        addFrame (offset);
}

// P6-VERB-5: each frame's L + iR in one complex transform (unscaled, as JUCE's real-only forward),
// each channel's spectrum taken from the conjugate symmetry; then the powers and the last frame's
// phases as capture() takes them.
void SpectralFreeze::analysePaired() noexcept
{
    for (auto& power : magnitude)
        std::fill (power.begin(), power.end(), 0.0f);

    for (int frame = 0; frame < numFrames; ++frame)
    {
        const auto start = historyWrite - size - (numFrames - 1 - frame) * hop;

        for (int n = 0; n < size; ++n)
        {
            const auto at = (size_t) ((start + n) & historyMask);
            captureRe[(size_t) n] = window[(size_t) n] * history[0][at];
            captureIm[(size_t) n] = window[(size_t) n] * history[1][at];
        }

        pairFft.performSplit (captureRe.data(), captureIm.data(), captureOutRe.data(), captureOutIm.data(), false);

        for (int k = 0; k < bins; ++k)
        {
            const auto j = (size_t) ((size - k) & (size - 1));
            const auto zr = captureOutRe[(size_t) k], zi = captureOutIm[(size_t) k];
            const auto wr = captureOutRe[j], wi = captureOutIm[j];

            const double parts[2][2] { { 0.5 * ((double) zr + (double) wr), 0.5 * ((double) zi - (double) wi) },
                                       { 0.5 * ((double) zi + (double) wi), 0.5 * ((double) wr - (double) zr) } };

            for (int ch = 0; ch < 2; ++ch)
            {
                const auto re = parts[ch][0], im = parts[ch][1];
                const auto squared = re * re + im * im;
                magnitude[(size_t) ch][(size_t) k] += (float) squared;

                if (frame == numFrames - 1)
                {
                    const auto length = std::sqrt (squared);
                    phaseRe[(size_t) ch][(size_t) k] = length > 1.0e-20 ? re / length : 1.0;
                    phaseIm[(size_t) ch][(size_t) k] = length > 1.0e-20 ? im / length : 0.0;
                }
            }
        }
    }
}

void SpectralFreeze::addFrame (int offset) noexcept
{
    // One random step per bin, turning both channels alike.
    for (int k = 0; k < bins; ++k)
    {
        const auto step = (size_t) nextStep();
        const auto c = stepCos[step], s = stepSin[step];

        for (int ch = 0; ch < 2; ++ch)
        {
            auto& re = phaseRe[(size_t) ch][(size_t) k];
            auto& im = phaseIm[(size_t) ch][(size_t) k];
            const auto newRe = re * c - im * s;
            const auto newIm = re * s + im * c;
            const auto norm = 1.5 - 0.5 * (newRe * newRe + newIm * newIm);
            re = newRe * norm;
            im = newIm * norm;
        }
    }

    const auto skip = offset * hop;
    const auto gain = (float) ((useLong ? longCorrection : complexCorrection) * scale);
    const auto& frameWindow = useLong ? longWindow : window;

    // Z = L + i R over the whole circle: L and R are each conjugate-symmetric, so the inverse is
    // left in the real part and right in the imaginary part.
    for (int k = 0; k < bins; ++k)
    {
        const auto edge = k == 0 || k == bins - 1;
        const auto ml = (double) magnitude[0][(size_t) k], mr = (double) magnitude[1][(size_t) k];
        const auto lr = ml * phaseRe[0][(size_t) k], li = edge ? 0.0 : ml * phaseIm[0][(size_t) k];
        const auto rr = mr * phaseRe[1][(size_t) k], ri = edge ? 0.0 : mr * phaseIm[1][(size_t) k];

        packed[(size_t) k] = { (float) (lr - ri), (float) (li + rr) };

        if (! edge)
            packed[(size_t) (size - k)] = { (float) (lr + ri), (float) (rr - li) };
    }

    (useLong ? longFft : pairFft).perform (packed.data(), unpacked.data(), true);

    auto& left = accumulator[0];
    auto& right = accumulator[1];

    // Sample n - skip of the accumulator is at (accumulatorStart + n - skip) & (size - 1): in two
    // runs, up to the end of the ring and from its start.
    const auto first = accumulatorStart - skip;   // where sample n of the frame goes, less n
    const auto split = std::clamp (size - first, skip, size);

    for (int n = skip; n < split; ++n)
    {
        const auto w = frameWindow[(size_t) n] * gain;
        left[(size_t) (first + n)] += unpacked[(size_t) n].real() * w;
        right[(size_t) (first + n)] += unpacked[(size_t) n].imag() * w;
    }

    for (int n = split; n < size; ++n)
    {
        const auto w = frameWindow[(size_t) n] * gain;
        left[(size_t) (first + n - size)] += unpacked[(size_t) n].real() * w;
        right[(size_t) (first + n - size)] += unpacked[(size_t) n].imag() * w;
    }
}

void SpectralFreeze::next (double& left, double& right) noexcept
{
    const auto at = (size_t) ((accumulatorStart + position) & (size - 1));
    left = (double) accumulator[0][at];
    right = (double) accumulator[1][at];

    if (++position < hop)
        return;

    // P6-VERB-8: the hop just played becomes the ring's zeroed end.
    for (auto& sum : accumulator)
        std::fill (sum.begin() + accumulatorStart, sum.begin() + accumulatorStart + hop, 0.0f);

    accumulatorStart = (accumulatorStart + hop) & (size - 1);
    position = 0;
    addFrame (0);
}

// P6-VERB-S2 (revision 2): long frames, analysed over a few chunks ------------------------------

void SpectralFreeze::beginCapture() noexcept
{
    captureWrite = historyWrite;
    framesDone = 0;
    capturing = true;

    for (auto& power : longPower)
        std::fill (power.begin(), power.end(), 0.0f);
}

bool SpectralFreeze::analyse (int maxFrames) noexcept
{
    if (! capturing)
        return false;

    const auto longHop = longSize / 4, longBins = longSize / 2 + 1;
    const auto last = std::min (numFrames, framesDone + std::max (1, maxFrames));

    for (; framesDone < last; ++framesDone)
    {
        const auto start = captureWrite - longSize - (numFrames - 1 - framesDone) * longHop;

        for (int n = 0; n < longSize; ++n)
        {
            const auto at = (size_t) ((start + n) & historyMask);
            captureRe[(size_t) n] = longWindow[(size_t) n] * history[0][at];
            captureIm[(size_t) n] = longWindow[(size_t) n] * history[1][at];
        }

        longFft.performSplit (captureRe.data(), captureIm.data(), captureOutRe.data(), captureOutIm.data(), false);

        const auto lastFrame = framesDone == numFrames - 1;

        for (int k = 0; k < longBins; ++k)
        {
            const auto j = (size_t) ((longSize - k) & (longSize - 1));
            const auto zr = captureOutRe[(size_t) k], zi = captureOutIm[(size_t) k];
            const auto wr = captureOutRe[j], wi = captureOutIm[j];

            const double parts[2][2] { { 0.5 * ((double) zr + (double) wr), 0.5 * ((double) zi - (double) wi) },
                                       { 0.5 * ((double) zi + (double) wi), 0.5 * ((double) wr - (double) zr) } };

            for (int ch = 0; ch < 2; ++ch)
            {
                const auto re = parts[ch][0], im = parts[ch][1];
                const auto squared = re * re + im * im;
                longPower[(size_t) ch][(size_t) k] += (float) squared;

                if (lastFrame)
                {
                    const auto length = std::sqrt (squared);
                    longPhaseRe[(size_t) ch][(size_t) k] = length > 1.0e-20 ? re / length : 1.0;
                    longPhaseIm[(size_t) ch][(size_t) k] = length > 1.0e-20 ? im / length : 0.0;
                }
            }
        }
    }

    return framesDone >= numFrames;
}

void SpectralFreeze::finishCapture() noexcept
{
    capturing = false;
    useLong = true;
    size = longSize;
    hop = size / 4;
    bins = size / 2 + 1;

    for (int ch = 0; ch < 2; ++ch)
    {
        for (int k = 0; k < bins; ++k)
        {
            magnitude[(size_t) ch][(size_t) k] = std::sqrt (longPower[(size_t) ch][(size_t) k] / (float) numFrames);
            phaseRe[(size_t) ch][(size_t) k] = longPhaseRe[(size_t) ch][(size_t) k];
            phaseIm[(size_t) ch][(size_t) k] = longPhaseIm[(size_t) ch][(size_t) k];
        }

        std::fill (accumulator[(size_t) ch].begin(), accumulator[(size_t) ch].end(), 0.0f);
    }

    position = 0;
    accumulatorStart = 0;

    for (int offset = 3; offset >= 0; --offset)
        addFrame (offset);
}

// ShimmerLoop --------------------------------------------------------------------------------

void ShimmerLoop::prepare (double sampleRate, int maxPiece)
{
    rate = sampleRate;
    loopDelay = std::clamp ((int) std::lround (baseDelay * rate / 48000.0), 32, maxPiece);

    ringSize = 1;

    while (ringSize < loopDelay + maxPiece + 1)
        ringSize <<= 1;

    ringMask = ringSize - 1;

    for (auto& channel : ring)
        channel.assign ((size_t) ringSize, 0.0f);

    inputPeak.assign ((size_t) maxPiece, 0.0f);

    highpass.set (highpassHz, 0.70710678118654752, rate);
    shifter.prepare (rate);
    shifter.setMode (correlated ? fancy::dsp::PitchShifter::Mode::correlated : fancy::dsp::PitchShifter::Mode::plain);

    rmsCoefficient = 1.0 - std::exp (-1.0 / (rmsMs * 0.001 * rate));
    attackCoefficient = 1.0 - std::exp (-1.0 / (attackMs * 0.001 * rate));
    releaseCoefficient = 1.0 - std::exp (-1.0 / (releaseMs * 0.001 * rate));

    reset();
}

void ShimmerLoop::reset() noexcept
{
    for (auto& channel : ring)
        std::fill (channel.begin(), channel.end(), 0.0f);

    for (auto& filter : highpassFilters)
        filter.reset();

    shifter.reset();
    position = 0;
    inputEnvelope = feedbackEnvelope = peak = 0.0;
    guardGain = 1.0;
    holdLeft = 0;
}

void ShimmerLoop::addFeedback (float* left, float* right, int numSamples, double rt60Seconds) noexcept
{
    const auto rt60 = std::max (0.05, rt60Seconds) * rate;
    const auto hold = (int) std::min (rt60, 60.0 * rate);
    const auto letGo = std::pow (10.0, -6.0 / rt60); // in power: 60 dB per RT60

    for (int i = 0; i < numSamples; ++i)
    {
        const auto l = (double) left[i], r = (double) right[i];
        inputEnvelope += (0.5 * (l * l + r * r) - inputEnvelope) * rmsCoefficient;

        if (inputEnvelope >= peak)
        {
            peak = inputEnvelope;
            holdLeft = hold;
        }
        else if (holdLeft > 0)
        {
            --holdLeft;
        }
        else
        {
            peak *= letGo;
        }

        inputPeak[(size_t) i] = (float) peak;

        const auto at = (size_t) ((position + i) & ringMask);
        left[i] += ring[0][at];
        right[i] += ring[1][at];
        ring[0][at] = ring[1][at] = 0.0f;
    }
}

void ShimmerLoop::feed (double left, double right, int index, double ratio, double gain) noexcept
{
    const double in[2] { highpassFilters[0].tick (highpass, left).high, highpassFilters[1].tick (highpass, right).high };
    double shifted[2];
    shifter.process (in, shifted, 2, ratio);

    const auto l = gain * trim * shifted[0], r = gain * trim * shifted[1];
    feedbackEnvelope += (0.5 * (l * l + r * r) - feedbackEnvelope) * rmsCoefficient;

    const auto reference = (double) inputPeak[(size_t) index];
    const auto wanted = feedbackEnvelope > reference && feedbackEnvelope > 1.0e-30 ? std::sqrt (reference / feedbackEnvelope) : 1.0;
    guardGain += (wanted - guardGain) * (wanted < guardGain ? attackCoefficient : releaseCoefficient);

    const auto at = (size_t) ((position + loopDelay) & ringMask);
    const auto outLeft = l * guardGain, outRight = r * guardGain;
    ring[0][at] = std::isfinite (outLeft) ? (float) outLeft : 0.0f;
    ring[1][at] = std::isfinite (outRight) ? (float) outRight : 0.0f;

    position = (position + 1) & ringMask;
}

} // namespace verb
