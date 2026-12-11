#include "HarmonyDsp.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace
{
constexpr double pi = std::numbers::pi;

long long nextPowerOfTwo (long long value)
{
    long long size = 1;

    while (size < value)
        size <<= 1;

    return size;
}

// numpy's round(): halves go to the even neighbour.
long long roundHalfEven (double value)
{
    const auto floor = std::floor (value);
    const auto diff = value - floor;

    if (diff > 0.5)
        return (long long) floor + 1;

    if (diff < 0.5)
        return (long long) floor;

    const auto whole = (long long) floor;
    return (whole % 2 == 0) ? whole : whole + 1;
}

double hzToSemitones (double hz)
{
    return 69.0 + 12.0 * std::log2 (hz / 440.0);
}

double semitonesToHz (double semitones)
{
    return 440.0 * std::exp2 ((semitones - 69.0) / 12.0);
}

double timeConstant (double ms, double stepMs)
{
    return ms > 0.0 ? 1.0 - std::exp (-stepMs / ms) : 1.0;
}

double clarityThreshold (double sensitivity)
{
    const auto s = sensitivity / 100.0;
    return s <= 0.5 ? 0.95 - 0.30 * s : 0.80 - 0.40 * (s - 0.5);
}

std::uint32_t hashValue (std::uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
} // namespace

// Static helpers ----------------------------------------------------------------

double HarmonyDsp::rangeFloorHz (int range) noexcept
{
    return range == lowRange ? 60.0 : range == highRange ? 150.0 : 80.0;
}

int HarmonyDsp::hopFor (double sampleRate) noexcept
{
    return (int) roundHalfEven (sampleRate * hopMs / 1000.0);
}

int HarmonyDsp::latencyFor (double sampleRate, int range) noexcept
{
    const auto periodMax = sampleRate / rangeFloorHz (range);
    return (int) roundHalfEven (2.0 * periodMax + (double) hopFor (sampleRate));
}

int HarmonyDsp::decimationFor (double sampleRate, bool highQuality) noexcept
{
    if (highQuality)
        return 1;

    auto d = 1;

    while (sampleRate / (double) d > 24000.0)
        ++d;

    return d;
}

const std::vector<int>& HarmonyDsp::scaleSteps (int scale)
{
    static const std::vector<int> scales[numScales] {
        { 0, 2, 4, 5, 7, 9, 11 },   // Major
        { 0, 2, 3, 5, 7, 8, 10 },   // Natural minor
        { 0, 2, 3, 5, 7, 8, 11 },   // Harmonic minor
        { 0, 2, 3, 5, 7, 9, 11 },   // Melodic minor
        { 0, 2, 3, 5, 7, 9, 10 },   // Dorian
        { 0, 2, 4, 5, 7, 9, 10 },   // Mixolydian
        { 0, 2, 4, 7, 9 },          // Major pentatonic
        { 0, 3, 5, 7, 10 },         // Minor pentatonic
    };

    return scales[juce::jlimit (0, numScales - 1, scale)];
}

std::array<int, 3> HarmonyDsp::assignNotes (const int* notes, int count) noexcept
{
    if (count <= 0)
        return { -1, -1, -1 };

    if (count == 1)
        return { notes[0], notes[0], notes[0] };

    if (count == 2)
        return { notes[0], notes[1], notes[1] };

    return { notes[count - 3], notes[count - 2], notes[count - 1] };
}

// ScaleChooser ------------------------------------------------------------------

void HarmonyDsp::ScaleChooser::setScale (int key, int scale)
{
    const auto& steps = scaleSteps (scale);
    count = 0;

    for (int m = 0; m < 128; ++m)
    {
        const auto pitchClass = ((m - key) % 12 + 12) % 12;

        if (std::find (steps.begin(), steps.end(), pitchClass) != steps.end())
            notes[(size_t) count++] = (double) m;
    }

    index = -1;
}

int HarmonyDsp::ScaleChooser::nearest (double centre) const noexcept
{
    auto best = 0;

    for (int i = 1; i < count; ++i)
        if (std::abs (notes[(size_t) i] - centre) < std::abs (notes[(size_t) best] - centre))
            best = i;

    return best;
}

int HarmonyDsp::ScaleChooser::note (double centre)
{
    if (index < 0)
    {
        index = nearest (centre);
        return index;
    }

    const auto now = notes[(size_t) index];

    if (centre > now && index + 1 < count)
    {
        const auto mid = 0.5 * (now + notes[(size_t) index + 1]);

        if (centre > mid + hysteresisSemitones)
            index = nearest (centre);
    }
    else if (centre < now && index > 0)
    {
        const auto mid = 0.5 * (now + notes[(size_t) index - 1]);

        if (centre < mid - hysteresisSemitones)
            index = nearest (centre);
    }

    return index;
}

// Set-up --------------------------------------------------------------------------

HarmonyDsp::HarmonyDsp()
{
    for (auto& frame : hopNotes)
        frame = { -1, -1, -1 };
}

void HarmonyDsp::prepare (double sampleRate)
{
    rate = sampleRate;
    (void) scaleSteps (0);   // builds the scale table here, never on the audio thread

    // The worst case: Low range, Quality High.
    const auto periodMax = rate / rangeFloorHz (lowRange) * searchMargin;
    const auto worstLatency = latencyFor (rate, lowRange);
    maxGrainHalf = 6.0 * rate / rangeFloorHz (lowRange);
    const auto maxDecimation = decimationFor (rate, false);

    ringSize = (int) nextPowerOfTwo ((long long) (worstLatency + maxGrainHalf + 10.0 * periodMax + 64.0 * maxDecimation + 4096.0));
    ringMask = ringSize - 1;

    for (auto& channel : input)
        channel.assign ((size_t) ringSize, 0.0f);

    decimated.assign ((size_t) ringSize, 0.0f);
    decimatedMask = ringMask;
    antiAlias.assign ((size_t) (32 * maxDecimation + 1), 0.0f);
    filterScratch.assign ((size_t) (32 * maxDecimation + 1), 0.0f);

    for (auto& shifter : shifters)
        for (auto& channel : shifter.output)
            channel.assign ((size_t) ringSize, 0.0f);

    const auto maxWindow = (int) std::ceil (2.0 * rate / rangeFloorHz (lowRange));
    auto maxOrder = 4;

    while ((1 << maxOrder) < 2 * maxWindow)
        ++maxOrder;

    ffts.clear();
    ffts.resize ((size_t) maxOrder + 1);

    for (int order = 4; order <= maxOrder; ++order)
        ffts[(size_t) order].prepare (order);

    fftReal.assign ((size_t) 1 << maxOrder, 0.0f);
    fftLags.assign ((size_t) 1 << maxOrder, 0.0f);
    fftBins.assign (((size_t) 1 << (maxOrder - 1)) + 1, {});
    segment.assign ((size_t) maxWindow + 2, 0.0);
    nsdfValues.assign ((size_t) maxWindow + 2, 0.0);
    prefix.assign ((size_t) maxWindow + 3, 0.0);

    marks.assign ((size_t) markCapacity, 0.0);

    lagSize = (int) nextPowerOfTwo ((long long) (rate * (maxLagMs * 1.2 + 2.0 * humanizeTimingMs) / 1000.0) + 8);
    lagMask = lagSize - 1;

    for (auto& voice : lagLines)
        for (auto& channel : voice)
            channel.assign ((size_t) lagSize, 0.0f);

    for (auto* smoother : { &wet, &dry, &output, &formant })
        smoother->setTime (smoother == &formant ? 50.0 : 30.0, rate);

    for (auto& smoother : voiceFormants)   // Phase 6 round 2: as Formant
        smoother.setTime (50.0, rate);

    for (auto* smoother : { &bypass, &listen, &snapBlend, &lowCutBlend, &highCutBlend })
        smoother->setTime (10.0, rate);

    for (auto* smoother : { &lowCutFreq, &highCutFreq })
        smoother->setTime (30.0, rate);

    for (int v = 0; v < numVoices; ++v)
    {
        levels[(size_t) v].setTime (30.0, rate);
        pans[(size_t) v].setTime (30.0, rate);
        lags[(size_t) v].setTime (30.0, rate);
    }

    prepared = true;
    reset();
}

void HarmonyDsp::configure() noexcept
{
    activeRange = current.range;
    activeHighQuality = current.highQuality;
    activeStereo = current.stereoInput;

    hop = hopFor (rate);
    hopMsActual = 1000.0 * (double) hop / rate;
    latency = latencyFor (rate, activeRange);
    decimation = decimationFor (rate, activeHighQuality);
    decimatedRate = rate / (double) decimation;

    const auto periodMax = decimatedRate / rangeFloorHz (activeRange);
    window = (int) std::ceil (2.0 * periodMax);
    halfWindow = window / 2;
    tauMin = decimatedRate / (maxHz * searchMargin);
    tauMax = periodMax * searchMargin;
    centreHops = (int) roundHalfEven (centreMs / hopMsActual);

    // The peak search reads lags up to tauMax + 3 only. A circular autocorrelation of size N has no
    // wrap-around at lag tau while N >= window + tau + 1, so N covers window + lagCount, not 2 window.
    lagCount = std::min (window, (int) tauMax + 3);
    fftOrder = 4;

    while ((1 << fftOrder) < window + lagCount)
        ++fftOrder;

    std::fill (fftReal.begin(), fftReal.end(), 0.0f);   // computeFrame() writes only the window

    // The model's lowpass_fir(): a windowed sinc, cut-off 0.45 of the new Nyquist, Blackman window.
    std::fill (antiAlias.begin(), antiAlias.end(), 0.0f);

    if (decimation > 1)
    {
        const auto taps = 32 * decimation + 1;
        const auto cutoff = 0.45 / (double) decimation;
        double sum = 0.0;
        std::vector<double>& work = nsdfValues;   // sized for a window, which is longer than the taps

        for (int i = 0; i < taps; ++i)
        {
            const auto x = (double) i - (double) (taps - 1) / 2.0;
            const auto arg = 2.0 * cutoff * x;
            const auto sinc = x == 0.0 ? 1.0 : std::sin (pi * arg) / (pi * arg);
            const auto blackman = 0.42 - 0.5 * std::cos (2.0 * pi * i / (taps - 1)) + 0.08 * std::cos (4.0 * pi * i / (taps - 1));
            work[(size_t) i] = 2.0 * cutoff * sinc * blackman;
            sum += work[(size_t) i];
        }

        for (int i = 0; i < taps; ++i)
            antiAlias[(size_t) i] = (float) (work[(size_t) i] / sum);
    }

    envelopeStep = 1000.0 / (crossfadeMs * rate);
    activeStep = 1000.0 / (midiFadeMs * rate);
}

void HarmonyDsp::clearState() noexcept
{
    for (auto& channel : input)
        std::fill (channel.begin(), channel.end(), 0.0f);

    std::fill (decimated.begin(), decimated.end(), 0.0f);

    for (auto& shifter : shifters)
    {
        for (auto& channel : shifter.output)
            std::fill (channel.begin(), channel.end(), 0.0f);

        shifter.run = 0;
        shifter.phi = 0.0;
        shifter.plan.valid = false;
    }

    for (auto& voice : lagLines)
        for (auto& channel : voice)
            std::fill (channel.begin(), channel.end(), 0.0f);

    n = decimatedCount = framesDone = scanPos = nextHopAt = 0;
    scanInRun = false;
    frames.fill (Frame {});

    voicingState = hasLast = false;
    lastPitch = previousOut = 0.0;
    pendingCount = historyCount = 0;
    centrePitches.fill (0.0);
    centreStart = -1;
    centreTotal = 0.0;
    chooser.reset();

    glided.fill (0.0);
    lastRaw.fill (0.0);
    glideStarted.fill (false);
    noteStartHop.fill (0);
    vibratoPhase.fill (0.0);
    snapState = 0.0;
    snapStarted = false;
    slideHopsLeft = 0;

    // Phase 6 round 2.
    outputVoiced = false;
    outputActive.fill (false);
    timingHeld.fill (false);
    heldTiming.fill (0.0);
    followNow = current.followVibrato;
    followA = followB = 0.0;
    followNote = followIndex = followSnapLeft = 0;
    followStarted = false;

    for (auto& frame : hopNotes)
        frame = heldNow;

    markCount = runCount = markRun = 0;
    runs.fill (Run {});

    envelope = 0.0;
    activeEnvelope.fill (current.mode == midiMode ? 0.0 : 1.0);
    lagWrite = 0;

    for (auto& filter : lowCuts)
        filter.reset();

    for (auto& filter : highCuts)
        filter.reset();
}

void HarmonyDsp::reset()
{
    if (! prepared)
        return;

    held.fill (false);
    heldNow = { -1, -1, -1 };
    heldTenor.store (-1);
    heldAlto.store (-1);
    heldSoprano.store (-1);

    chooserKey = current.key;
    chooserScale = current.scale;
    chooser.setScale (chooserKey, chooserScale);
    lastSettings = current;

    configure();
    clearState();
    reconfiguring = false;

    wet.snapTo (current.wetGain);
    dry.snapTo (current.dryGain);
    output.snapTo (current.outputGain);
    bypass.snapTo (current.bypass ? 1.0 : 0.0);
    listen.snapTo (current.listen ? 1.0 : 0.0);
    formant.snapTo (current.formant);

    for (int v = 0; v < numVoices; ++v)
        voiceFormants[(size_t) v].snapTo (current.voiceFormants[(size_t) v]);

    snapBlend.snapTo (current.snapLead && current.mode == scaleMode ? 1.0 : 0.0);
    switchLevel = 1.0;
    lowCutBlend.snapTo (current.lowCutOn ? 1.0 : 0.0);
    highCutBlend.snapTo (current.highCutOn ? 1.0 : 0.0);
    lowCutFreq.snapTo (current.lowCutHz);
    highCutFreq.snapTo (current.highCutHz);
    lastLowCut = lastHighCut = -1.0;

    for (int v = 0; v < numVoices; ++v)
    {
        levels[(size_t) v].snapTo (current.on[(size_t) v] ? current.levels[(size_t) v] : 0.0);
        pans[(size_t) v].snapTo (current.pans[(size_t) v]);
        lags[(size_t) v].snapTo (current.lagMs * (0.8 + 0.2 * v) * rate / 1000.0);
    }

    displayRead.store (0);
    displayWrite.store (0);
}

// Input and decimation ------------------------------------------------------------

float HarmonyDsp::inputSample (int channel, long long index) const noexcept
{
    if (index < 0 || index >= n + 1)
        return 0.0f;

    return input[(size_t) channel][(size_t) (index & ringMask)];
}

double HarmonyDsp::inputAt (int channel, double position) const noexcept
{
    const auto whole = (long long) std::floor (position);
    const auto frac = position - (double) whole;
    const auto a = (double) inputSample (channel, whole);
    const auto b = (double) inputSample (channel, whole + 1);
    return a + (b - a) * frac;
}

double HarmonyDsp::inputAtInRange (int channel, double position) const noexcept
{
    // position >= 0, so the cast is floor; whole and whole + 1 are both from 0 to n.
    const auto whole = (long long) position;
    const auto frac = position - (double) whole;
    const auto& ring = input[(size_t) channel];
    const auto a = (double) ring[(size_t) (whole & ringMask)];
    const auto b = (double) ring[(size_t) ((whole + 1) & ringMask)];
    return a + (b - a) * frac;
}

void HarmonyDsp::writeInput (float left, float right) noexcept
{
    const auto index = (size_t) (n & ringMask);
    input[0][index] = left;
    input[1][index] = right;
    input[2][index] = 0.5f * (left + right);
}

void HarmonyDsp::decimate() noexcept
{
    if (decimation == 1)
    {
        decimated[(size_t) (n & decimatedMask)] = input[2][(size_t) (n & ringMask)];
        decimatedCount = n + 1;
        return;
    }

    // y[k] = sum h[i] x[k d - 16 d + i]: centred, so it's ready 16 d samples later. h is symmetric,
    // so each pair of taps either side of the centre shares a multiply. The input is read straight
    // from the ring, or through filterScratch where it starts before 0 or wraps; the sum is the same
    // either way. Four running sums, in float.
    const auto offset = 16LL * decimation;
    const auto halfTaps = 16 * decimation;
    const auto taps = 2 * halfTaps + 1;
    const auto* h = antiAlias.data();
    const auto* mono = input[2].data();

    while (decimatedCount * decimation + offset <= n)
    {
        const auto first = decimatedCount * decimation - offset;
        const float* x;

        if (first >= 0 && (first & ringMask) + taps <= ringSize)
        {
            x = mono + (first & ringMask);
        }
        else
        {
            for (int i = 0; i < taps; ++i)
                filterScratch[(size_t) i] = inputSample (2, first + i);

            x = filterScratch.data();
        }

        float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
        const auto* end = x + taps - 1;
        auto i = 0;

        for (; i + 4 <= halfTaps; i += 4)
        {
            s0 += h[i] * (x[i] + end[-i]);
            s1 += h[i + 1] * (x[i + 1] + end[-i - 1]);
            s2 += h[i + 2] * (x[i + 2] + end[-i - 2]);
            s3 += h[i + 3] * (x[i + 3] + end[-i - 3]);
        }

        for (; i < halfTaps; ++i)
            s0 += h[i] * (x[i] + end[-i]);

        decimated[(size_t) (decimatedCount & decimatedMask)] = (s0 + s1) + (s2 + s3) + h[halfTaps] * x[halfTaps];
        ++decimatedCount;
    }
}

void HarmonyDsp::runDetectorOnly (const float* mono, int numSamples, bool withFrames) noexcept
{
    if (! prepared)
        return;

    juce::ScopedNoDenormals noDenormals;

    for (int i = 0; i < numSamples; ++i)
    {
        writeInput (mono[i], mono[i]);
        decimate();

        if (withFrames)
            computeFrames();

        ++n;
    }
}

// Detector --------------------------------------------------------------------------

void HarmonyDsp::computeFrames() noexcept
{
    for (;;)
    {
        const auto h = framesDone;
        const auto centre = roundHalfEven ((double) h * (double) hop / (double) decimation);
        const auto last = centre - halfWindow + window - 1;

        if (last >= decimatedCount)
            return;

        computeFrame (h);
        finishHop (h);
        ++framesDone;
    }
}

void HarmonyDsp::computeFrame (long long h) noexcept
{
    auto& frame = frames[(size_t) (h & frameMask)];
    frame = Frame {};

    const auto centre = roundHalfEven ((double) h * (double) hop / (double) decimation);
    const auto first = centre - halfWindow;
    const auto length = window;

    double sumSquares = 0.0, mean = 0.0;

    // The window ends before decimatedCount (computeFrames()), so only its start can be out of range.
    const auto before = (int) std::clamp (-first, 0LL, (long long) length);

    for (int j = 0; j < before; ++j)
        segment[(size_t) j] = 0.0;

    for (int j = before; j < length; ++j)
    {
        const auto value = (double) decimated[(size_t) ((first + j) & decimatedMask)];
        segment[(size_t) j] = value;
        sumSquares += value * value;
        mean += value;
    }

    // The level gate, levelGateDb on the window's RMS, as a mean square.
    if (sumSquares < (double) length * std::pow (10.0, levelGateDb / 10.0))
        return;

    // Remove the mean, and keep the running energy for the NSDF's m(tau) as it goes.
    mean /= (double) length;
    prefix[0] = 0.0;

    for (int j = 0; j < length; ++j)
    {
        const auto value = segment[(size_t) j] - mean;
        segment[(size_t) j] = value;
        fftReal[(size_t) j] = (float) value;
        prefix[(size_t) j + 1] = prefix[(size_t) j] + value * value;
    }

    const auto energy = prefix[(size_t) length];

    if (energy <= 1.0e-20)
        return;

    // The autocorrelation by FFT, normalised so its lag 0 is the energy. fftReal is zero past the window.
    const auto size = 1 << fftOrder;
    auto& fft = ffts[(size_t) fftOrder];
    fft.forward (fftReal.data(), fftBins.data());

    for (int k = 0; k <= size / 2; ++k)
    {
        const auto& c = fftBins[(size_t) k];
        fftBins[(size_t) k] = { c.real() * c.real() + c.imag() * c.imag(), 0.0f };
    }

    fft.inverse (fftBins.data(), fftLags.data());

    const auto zero = (double) fftLags[0];

    if (std::abs (zero) <= 0.0)
        return;

    const auto scale = energy / zero;

    for (int tau = 0; tau < lagCount; ++tau)
    {
        const auto m = prefix[(size_t) (length - tau)] + (prefix[(size_t) length] - prefix[(size_t) tau]);
        nsdfValues[(size_t) tau] = m > 1.0e-12 ? 2.0 * (double) fftLags[(size_t) tau] * scale / m : 0.0;
    }

    // McLeod's peak choice: the first positive-lobe maximum above 0.9 x the highest one,
    // in two passes so nothing is stored.
    const auto* d = nsdfValues.data();
    auto start = 0;

    while (start < lagCount && d[start] > 0.0)
        ++start;

    if (start >= lagCount)
        return;

    const auto limit = std::min (length - 1, (int) tauMax + 2);

    const auto forEachPeak = [&] (auto&& visit)
    {
        auto i = start;

        while (i < limit)
        {
            while (i < limit && d[i] <= 0.0)
                ++i;

            auto j = i, best = i;

            while (j < limit && d[j] > 0.0)
            {
                if (d[j] > d[best])
                    best = j;

                ++j;
            }

            if (i < limit && (double) best >= tauMin && (double) best <= tauMax && best > 0 && best < length - 1)
                if (visit (best))
                    return;

            i = j;
        }
    };

    auto top = -1.0;
    forEachPeak ([&] (int p) { top = std::max (top, d[p]); return false; });

    if (top < 0.0)
        return;

    auto chosen = -1;
    forEachPeak ([&] (int p) { if (d[p] >= 0.9 * top) { chosen = p; return true; } return false; });

    if (chosen < 0)
        return;

    const auto a = d[chosen - 1], b = d[chosen], c = d[chosen + 1];
    const auto den = a - 2.0 * b + c;
    const auto shift = den != 0.0 ? 0.5 * (a - c) / den : 0.0;
    const auto lag = (double) chosen + shift;

    frame.clarity = b - 0.25 * (a - c) * shift;
    frame.rawPitch = hzToSemitones (decimatedRate / lag);
    frame.rawVoiced = frame.clarity >= clarityThreshold (current.sensitivity);
}

void HarmonyDsp::finishHop (long long h) noexcept
{
    auto& frame = frames[(size_t) (h & frameMask)];
    const auto rawVoiced = frame.rawVoiced;

    // Voicing: two frames in a row must agree before the state changes.
    if (rawVoiced != voicingState && h > 0 && frames[(size_t) ((h - 1) & frameMask)].rawVoiced == rawVoiced)
        voicingState = rawVoiced;

    const auto voiced = voicingState;
    double out = 0.0;

    if (! voiced || ! rawVoiced)
    {
        if (! voiced)
        {
            hasLast = false;
            pendingCount = 0;
            historyCount = 0;
        }

        out = (h > 0 && voiced) ? previousOut : 0.0;
    }
    else
    {
        auto p = frame.rawPitch;

        // The octave guard: a jump of more than 9 semitones must hold for three frames.
        if (hasLast && std::abs (p - lastPitch) > octaveGuardSemitones)
        {
            auto kept = 0;

            for (int i = 0; i < pendingCount; ++i)
                if (std::abs (pending[(size_t) i] - p) < 1.0)
                    pending[(size_t) kept++] = pending[(size_t) i];

            pending[(size_t) kept++] = p;
            pendingCount = kept;

            if (pendingCount < octaveGuardFrames)
                p = lastPitch;
            else
                pendingCount = 0;
        }
        else
        {
            pendingCount = 0;
        }

        lastPitch = p;
        hasLast = true;

        if (historyCount < 3)
        {
            history[(size_t) historyCount++] = p;
        }
        else
        {
            history[0] = history[1];
            history[1] = history[2];
            history[2] = p;
        }

        if (historyCount == 1)
        {
            out = history[0];
        }
        else if (historyCount == 2)
        {
            out = 0.5 * (history[0] + history[1]);
        }
        else
        {
            const auto a = history[0], b = history[1], c = history[2];
            out = std::max (std::min (a, b), std::min (std::max (a, b), c));
        }
    }

    previousOut = out;
    frame.pitch = out;
    frame.voiced = voiced;

    // The centre: the mean over the last 200 ms of the voiced run.
    centrePitches[(size_t) (h & frameMask)] = out;
    double centre = 0.0;

    if (! voiced)
    {
        centreStart = -1;
        centreTotal = 0.0;
    }
    else
    {
        if (centreStart < 0)
            centreStart = h;

        centreTotal += out;

        if (h - centreStart >= centreHops)
            centreTotal -= centrePitches[(size_t) ((h - centreHops) & frameMask)];

        centre = centreTotal / (double) std::min ((long long) centreHops, h - centreStart + 1);
    }

    frame.centre = centre;

    // Settings: a change of mode, key, scale or interval slides over 20 ms when Glide is 0.
    const auto& s = current;

    if (s.mode != lastSettings.mode || s.key != lastSettings.key || s.scale != lastSettings.scale || s.steps != lastSettings.steps
        || s.semis != lastSettings.semis || s.octaves != lastSettings.octaves)
        slideHopsLeft = (int) std::ceil (parameterSlideMs / hopMsActual);

    lastSettings = s;

    if (s.key != chooserKey || s.scale != chooserScale)
    {
        chooserKey = s.key;
        chooserScale = s.scale;
        chooser.setScale (chooserKey, chooserScale);
    }

    const auto wasVoiced = h > 0 && frames[(size_t) ((h - 1) & frameMask)].voiced;
    int sungIndex = -1;

    if (! voiced)
        chooser.reset();
    else if (s.mode == scaleMode)
        sungIndex = chooser.note (centre);

    // Phase 6 round 2 (P6-HARMONY-S3): the reference, a 2 Hz two-pole low-pass of the sung pitch,
    // snapped to it when a voiced run starts and when the sung note changes: the nearest semitone
    // moving more than the hysteresis from the last note, in every mode, and in Scale mode the
    // chooser's note too. It keeps snapping for followSnapHops hops after, while the detector's
    // median moves onto the new note. Follow glides over 20 ms.
    auto followCorrection = 0.0;
    {
        const auto wanted = juce::jlimit (0.0, 1.0, s.followVibrato);
        followNow = std::abs (wanted - followNow) < 1.0e-6 ? wanted : followNow + timeConstant (parameterSlideMs, hopMsActual) * (wanted - followNow);

        if (voiced)
        {
            auto newNote = ! followStarted || ! wasVoiced || std::abs (out - (double) followNote) > followHysteresis;

            if (s.mode == scaleMode && sungIndex != followIndex)
                newNote = true;

            if (newNote)
            {
                followNote = (int) std::lround (out);
                followIndex = s.mode == scaleMode ? sungIndex : -1;
                followSnapLeft = followSnapHops;
                followStarted = true;
            }

            if (followSnapLeft > 0)
            {
                --followSnapLeft;
                followNote = (int) std::lround (out);
                followA = followB = out;
            }

            const auto k = timeConstant (1000.0 / (2.0 * pi * followHz), hopMsActual);
            followA += k * (out - followA);
            followB += k * (followA - followB);

            if (followNow < 1.0)
                followCorrection = -(1.0 - followNow) * (out - followB);
        }
        else
        {
            followStarted = false;
        }
    }

    const auto& notes = hopNotes[(size_t) (h & frameMask)];
    const auto glideK = s.glideMs > 0.0 ? timeConstant (s.glideMs, hopMsActual)
                                        : (slideHopsLeft > 0 ? timeConstant (parameterSlideMs, hopMsActual) : 1.0);
    const auto seconds = (double) h * (double) hop / rate;

    for (int v = 0; v < numVoices; ++v)
    {
        // The voices take the held notes (tenor, alto, soprano) from the lowest.
        const auto note = notes[(size_t) (numVoices - 1 - v)];
        auto raw = lastRaw[(size_t) v];
        auto active = true;

        if (s.mode == midiMode)
            active = note >= 0;

        if (voiced)
        {
            if (s.mode == fixedMode)
            {
                raw = (double) s.semis[(size_t) v];
            }
            else if (s.mode == scaleMode)
            {
                const auto target = juce::jlimit (0, chooser.count - 1, sungIndex + s.steps[(size_t) v]);
                raw = chooser.notes[(size_t) target] - chooser.notes[(size_t) sungIndex];
            }
            else if (note >= 0)
            {
                raw = (double) note + 12.0 * (double) s.octaves[(size_t) v] - centre;
            }
        }

        if (! glideStarted[(size_t) v])
        {
            glided[(size_t) v] = raw;
            glideStarted[(size_t) v] = true;
        }
        else
        {
            glided[(size_t) v] += glideK * (raw - glided[(size_t) v]);
        }

        // Vibrato fades in after each new note, or a voiced run's start.
        if (std::abs (raw - lastRaw[(size_t) v]) > 0.01 || (voiced && ! wasVoiced))
            noteStartHop[(size_t) v] = h;

        lastRaw[(size_t) v] = raw;

        vibratoPhase[(size_t) v] += s.vibRateHz * (double) hop / rate;
        vibratoPhase[(size_t) v] -= std::floor (vibratoPhase[(size_t) v]);
        const auto fade = std::min (1.0, (double) (h - noteStartHop[(size_t) v]) * hopMsActual / vibratoFadeInMs);
        const auto vibrato = s.vibrato * vibratoCents / 100.0 * fade * std::sin (2.0 * pi * (vibratoPhase[(size_t) v] + (double) v / 3.0));
        const auto drift = s.humanize * humanizeCents / 100.0 * humanizeDrift (v, 1, seconds);

        frame.offsets[(size_t) v] = glided[(size_t) v] + vibrato + drift;

        if (followCorrection != 0.0)   // Phase 6 round 2 (P6-HARMONY-S3); 0 at Follow 100 %
            frame.offsets[(size_t) v] += followCorrection;
        frame.active[(size_t) v] = active;
    }

    // Snap lead to scale: move the centre to the nearest note of the key's scale.
    if (voiced)
    {
        auto best = chooser.notes[0];

        for (int i = 1; i < chooser.count; ++i)
            if (std::abs (chooser.notes[(size_t) i] - centre) < std::abs (best - centre))
                best = chooser.notes[(size_t) i];

        const auto raw = best - centre;
        snapState = snapStarted ? snapState + timeConstant (snapMs, hopMsActual) * (raw - snapState) : raw;
        snapStarted = true;
    }
    else
    {
        snapStarted = false;
    }

    frame.snapOffset = snapState;

    if (slideHopsLeft > 0)
        --slideHopsLeft;

    // The display.
    const auto write = displayWrite.load (std::memory_order_relaxed);
    const auto next = (write + 1) % displayCapacity;

    if (next != displayRead.load (std::memory_order_acquire))
    {
        auto& point = display[(size_t) write];
        point.sung = (float) out;
        point.voiced = voiced;

        for (int v = 0; v < numVoices; ++v)
        {
            point.voices[(size_t) v] = (float) (out + frame.offsets[(size_t) v]);
            point.active[(size_t) v] = voiced && frame.active[(size_t) v] && s.on[(size_t) v];
        }

        displayWrite.store (next, std::memory_order_release);
    }
}

double HarmonyDsp::humanizeDrift (int voice, int which, double seconds) const noexcept
{
    // Smooth random: a value at each step of 1 / 0.7 s, cosine-interpolated, fixed seed per voice.
    const auto position = seconds * humanizeHz;
    const auto step = (long long) std::floor (position);
    const auto frac = position - (double) step;
    const auto valueAt = [voice, which] (long long index)
    {
        const auto seed = hashValue ((std::uint32_t) index * 2654435761u ^ (std::uint32_t) (voice * 977 + which * 7919 + 12345));
        return (double) seed / 2147483647.5 - 1.0;
    };

    const auto blend = 0.5 - 0.5 * std::cos (pi * frac);
    return valueAt (step) + (valueAt (step + 1) - valueAt (step)) * blend;
}

// The per-sample track ------------------------------------------------------------------

bool HarmonyDsp::voicedKnownAt (long long sample) const noexcept
{
    return sample >= 0 && roundHalfEven ((double) sample / (double) hop) < framesDone;
}

bool HarmonyDsp::voicedAt (long long sample) const noexcept
{
    if (! voicedKnownAt (sample))
        return false;

    return frames[(size_t) (roundHalfEven ((double) sample / (double) hop) & frameMask)].voiced;
}

bool HarmonyDsp::pitchKnownAt (long long sample) const noexcept
{
    return sample >= 0 && (long long) std::floor ((double) sample / (double) hop) + 1 < framesDone;
}

double HarmonyDsp::pitchAt (long long sample) const noexcept
{
    const auto t = (double) sample / (double) hop;
    const auto h = (long long) std::floor (t);
    const auto frac = t - (double) h;
    auto a = frameKnown (h) ? frames[(size_t) (h & frameMask)].pitch : 0.0;
    auto b = frameKnown (h + 1) ? frames[(size_t) ((h + 1) & frameMask)].pitch : a;

    // At a run's edge one side is unvoiced (0): use the voiced side's pitch, so the first
    // period isn't stretched by interpolating towards 0 (the model interpolates there).
    if (a <= 0.0)
        a = b;

    if (b <= 0.0)
        b = a;

    return a + (b - a) * frac;
}

double HarmonyDsp::periodAt (long long sample) const noexcept
{
    const auto p = pitchAt (sample);

    if (p <= 0.0)
        return rate / rangeFloorHz (activeRange);

    return rate / semitonesToHz (p);
}

double HarmonyDsp::offsetAt (int shifter, double sample) const noexcept
{
    const auto t = std::max (0.0, sample / (double) hop);
    auto h = (long long) std::floor (t);
    const auto lastKnown = framesDone - 1;

    if (lastKnown < 0)
        return 0.0;

    const auto valueAt = [this, shifter] (long long index)
    {
        const auto& frame = frames[(size_t) (index & frameMask)];
        return shifter == snapShifter ? frame.snapOffset : frame.offsets[(size_t) shifter];
    };

    if (h >= lastKnown)
        return valueAt (lastKnown);

    const auto frac = t - (double) h;
    const auto a = valueAt (h), b = valueAt (h + 1);
    return a + (b - a) * frac;
}

// Pitch marks ----------------------------------------------------------------------------

void HarmonyDsp::scanVoicing() noexcept
{
    // voicedKnownAt() and voicedAt(), with the hop worked out once per sample (scanPos >= 0).
    for (;;)
    {
        const auto h = scanHop.at (scanPos, hop);   // P6-HARMONY-2 (H1)

        if (h >= framesDone)
            return;

        const auto voiced = frames[(size_t) (h & frameMask)].voiced;

        if (voiced && ! scanInRun)
        {
            auto& run = runs[(size_t) (runCount & (runCapacity - 1))];
            run = Run {};
            run.start = scanPos;
            ++runCount;
            scanInRun = true;
        }
        else if (! voiced && scanInRun)
        {
            runs[(size_t) ((runCount - 1) & (runCapacity - 1))].end = scanPos;
            scanInRun = false;
        }

        ++scanPos;
    }
}

void HarmonyDsp::advanceMarks() noexcept
{
    const auto available = n;   // the newest input sample

    const auto argmaxSigned = [this] (long long from, long long to, double sign)   // inclusive
    {
        auto best = from;
        auto bestValue = sign * (double) inputSample (2, from);

        for (auto i = from + 1; i <= to; ++i)
        {
            const auto value = sign * (double) inputSample (2, i);

            if (value > bestValue)
            {
                bestValue = value;
                best = i;
            }
        }

        return best;
    };

    for (;;)
    {
        if (markRun >= runCount)
            return;

        auto& run = runs[(size_t) (markRun & (runCapacity - 1))];

        if (run.finished)
        {
            ++markRun;
            continue;
        }

        if (! run.started)
        {
            const auto s = run.start;

            if (! run.startKnown)
            {
                if (! pitchKnownAt (s))
                    return;

                run.startEnd = s + (long long) periodAt (s);   // fixed once the pitch at s is known
                run.startKnown = true;
            }

            const auto end = run.startEnd;

            if (end > available)
                return;

            auto highest = -1.0e30, lowest = 1.0e30;

            for (auto i = s; i <= end; ++i)
            {
                const auto value = (double) inputSample (2, i);
                highest = std::max (highest, value);
                lowest = std::min (lowest, value);
            }

            run.sign = highest >= -lowest ? 1.0 : -1.0;
            run.started = true;
            run.firstMark = markCount;
            run.candidate = argmaxSigned (s, end, run.sign);
            run.hasCandidate = true;
        }

        if (run.hasCandidate)
        {
            const auto m = run.candidate;
            bool accept;

            if (run.end >= 0)
                accept = m < run.end;
            else if (scanPos <= m)
                return;   // voicing at m isn't known yet
            else
                accept = true;

            if (! accept)
            {
                run.finished = true;
                ++markRun;
                continue;
            }

            if (m + 1 > available)
                return;

            // To a fraction of a sample: the vertex of the parabola through the peak.
            auto mark = (double) m;

            if (m > 0)
            {
                const auto a = run.sign * (double) inputSample (2, m - 1);
                const auto b = run.sign * (double) inputSample (2, m);
                const auto c = run.sign * (double) inputSample (2, m + 1);
                const auto den = a - 2.0 * b + c;

                if (den < 0.0)
                    mark += 0.5 * (a - c) / den;
            }

            marks[(size_t) (markCount & (markCapacity - 1))] = mark;
            ++markCount;
            ++run.count;
            run.lastMark = m;
            run.hasCandidate = false;
            run.windowKnown = false;
        }

        // The next mark: the largest sample within a quarter period of one period on.
        const auto m = run.lastMark;

        if (! run.windowKnown)
        {
            if (! pitchKnownAt (m))
                return;

            const auto period = periodAt (m);   // fixed once the pitch at m is known
            run.windowLow = (long long) ((double) m + 0.75 * period);
            run.windowHigh = (long long) ((double) m + 1.25 * period) + 1;
            run.windowKnown = true;
        }

        const auto low = run.windowLow, high = run.windowHigh;

        if (run.end >= 0 && low >= run.end)
        {
            run.finished = true;
            ++markRun;
            continue;
        }

        if (high - 1 > available)
            return;

        run.candidate = argmaxSigned (low, high - 1, run.sign);
        run.hasCandidate = true;
        run.windowKnown = false;
    }
}

// The shifter -----------------------------------------------------------------------------

void HarmonyDsp::placeGrains (int index, long long outputTime) noexcept
{
    auto& shifter = shifters[(size_t) index];
    const auto available = n;
    const auto isSnap = index == snapShifter;
    const auto stereo = isSnap || activeStereo;

    for (;;)
    {
        if (shifter.run >= runCount)
            return;

        const auto& run = runs[(size_t) (shifter.run & (runCapacity - 1))];

        if (run.finished && run.count < 2)
        {
            ++shifter.run;
            shifter.phi = 0.0;
            continue;
        }

        if (run.count < 2)
            return;

        const auto last = (long long) run.count - 1;

        if (run.finished && shifter.phi > (double) last)
        {
            ++shifter.run;
            shifter.phi = 0.0;
            continue;
        }

        auto& plan = shifter.plan;
        // Phase 6 round 2 (P6-HARMONY-8): each voice's own formant on top; + 0.0 leaves it exact.
        const auto formantNow = isSnap ? formant.getCurrent() : formant.getCurrent() + voiceFormants[(size_t) index].getCurrent();

        if (! (plan.valid && plan.run == shifter.run && plan.phi == shifter.phi && plan.count == run.count
               && plan.finished == run.finished && plan.framesDone == framesDone && plan.formant == formantNow
               && plan.keepFormants == current.keepFormants))
        {
            const auto markOf = [this, &run] (long long j) { return markAt (run.firstMark + j); };
            const auto gap = [&markOf] (long long j) { return markOf (j + 1) - markOf (j); };

            const auto phi = shifter.phi;
            const auto below = (long long) std::floor (phi);
            auto extrapolated = false, provisional = false;
            double ts;

            if (below < last)
                ts = markOf (below) + (phi - (double) below) * gap (below);
            else if (phi == (double) last)
                ts = markOf (last);
            else
            {
                ts = markOf (last) + (phi - (double) last) * gap (last - 1);
                extrapolated = true;
            }

            auto j = roundHalfEven (phi);

            if (j > last)
                j = last;

            double spacing;

            if (j == 0)
                spacing = gap (0);
            else if (j == last)
            {
                spacing = gap (last - 1);
                provisional = ! run.finished;
            }
            else
                spacing = 0.5 * (gap (j - 1) + gap (j));

            const auto sampleIndex = std::floor (ts);
            const auto ratio = std::exp2 (offsetAt (index, sampleIndex) / 12.0);
            const auto timeFactor = isSnap ? 1.0 : std::exp2 (formantNow / 12.0) * (current.keepFormants ? 1.0 : ratio);
            const auto half = std::min (spacing / timeFactor, maxGrainHalf);

            plan.valid = true;
            plan.run = shifter.run;
            plan.framesDone = framesDone;
            plan.phi = shifter.phi;
            plan.formant = formantNow;
            plan.count = run.count;
            plan.finished = run.finished;
            plan.keepFormants = current.keepFormants;
            plan.ts = ts;
            plan.half = half;
            plan.ratio = ratio;
            plan.timeFactor = timeFactor;
            plan.analysisMark = markOf (j);
            plan.spacing = spacing;
            plan.first = (long long) std::ceil (ts - half);
            plan.lastSample = (long long) std::floor (ts + half);
            plan.extrapolated = extrapolated;
            plan.provisional = provisional;
        }

        const auto ts = plan.ts, half = plan.half, ratio = plan.ratio, timeFactor = plan.timeFactor;
        const auto analysisMark = plan.analysisMark;
        const auto first = plan.first, lastSample = plan.lastSample;

        const auto ready = ! plan.extrapolated && ! plan.provisional && analysisMark + plan.spacing < (double) available;
        const auto due = first <= outputTime;

        if (! ready && ! due)
            return;

        if (! silent[(size_t) index])
        {
            // Power-normalised to the input: grains 2 ta / g long every ta / ratio.
            const auto gain = std::sqrt (timeFactor / ratio);
            const auto oldest = (double) (available - ringSize + 4);

            // The Hann window's cos (pi u) by rotation: u steps by 1 / half each sample, so four
            // trig calls per grain instead of one per sample (the error stays near 1e-13).
            const auto start = std::max (first, outputTime);
            const auto step = pi / half;
            const auto cosStep = std::cos (step), sinStep = std::sin (step);
            auto cosine = std::cos (pi * ((double) start - ts) / half);
            auto sine = std::sin (pi * ((double) start - ts) / half);

            for (auto k = start; k <= lastSample; ++k)
            {
                const auto offset = (double) k - ts;
                const auto source = analysisMark + offset * timeFactor;
                const auto w = gain * 0.5 * (1.0 + cosine);

                const auto nextCosine = cosine * cosStep - sine * sinStep;
                sine = sine * cosStep + cosine * sinStep;
                cosine = nextCosine;

                if (source < 0.0 || source >= (double) available || source < oldest)
                    continue;

                const auto slot = (size_t) (k & ringMask);

                // P6-HARMONY-2: the test above keeps source from 0 to below the newest sample.
                if (stereo)
                {
                    shifter.output[0][slot] += (float) (w * inputAtInRange (0, source));
                    shifter.output[1][slot] += (float) (w * inputAtInRange (1, source));
                }
                else
                {
                    shifter.output[0][slot] += (float) (w * inputAtInRange (2, source));
                }
            }
        }

        shifter.phi += 1.0 / ratio;
    }
}

// MIDI ----------------------------------------------------------------------------------

void HarmonyDsp::handleMidi (const juce::MidiMessage& message) noexcept
{
    if (current.midiChannel > 0 && message.getChannel() != current.midiChannel)
        return;

    if (message.isNoteOn())
        held[(size_t) message.getNoteNumber()] = true;
    else if (message.isNoteOff())
        held[(size_t) message.getNoteNumber()] = false;
    else if (message.isAllNotesOff() || message.isAllSoundOff())
        held.fill (false);
    else
        return;

    int notes[128];
    auto count = 0;

    for (int i = 0; i < 128; ++i)
        if (held[(size_t) i])
            notes[count++] = i;

    heldNow = assignNotes (notes, count);
    heldTenor.store (heldNow[0], std::memory_order_relaxed);
    heldAlto.store (heldNow[1], std::memory_order_relaxed);
    heldSoprano.store (heldNow[2], std::memory_order_relaxed);
}

std::array<int, HarmonyDsp::numVoices> HarmonyDsp::getHeldAssignment() const noexcept
{
    return { heldTenor.load (std::memory_order_relaxed), heldAlto.load (std::memory_order_relaxed),
             heldSoprano.load (std::memory_order_relaxed) };
}

int HarmonyDsp::popDisplay (DisplayPoint* destination, int maxPoints) noexcept
{
    auto read = displayRead.load (std::memory_order_relaxed);
    const auto write = displayWrite.load (std::memory_order_acquire);
    auto count = 0;

    while (read != write && count < maxPoints)
    {
        destination[count++] = display[(size_t) read];
        read = (read + 1) % displayCapacity;
    }

    displayRead.store (read, std::memory_order_release);
    return count;
}

// Processing ------------------------------------------------------------------------------

void HarmonyDsp::process (float* const* channels, int numChannels, int numSamples, const juce::MidiBuffer& midi) noexcept
{
    if (! prepared || numChannels <= 0)
        return;

    const auto& t = current;

    // A change of range, quality or input fades out, resets the analysis and fades back in.
    if (t.range != activeRange || t.highQuality != activeHighQuality || t.stereoInput != activeStereo)
        reconfiguring = true;

    wet.setTarget (t.wetGain);
    dry.setTarget (t.dryGain);
    output.setTarget (t.outputGain);
    bypass.setTarget (t.bypass ? 1.0 : 0.0);
    listen.setTarget (t.listen ? 1.0 : 0.0);
    formant.setTarget (t.formant);

    for (int v = 0; v < numVoices; ++v)
        voiceFormants[(size_t) v].setTarget (juce::jlimit (-6.0, 6.0, t.voiceFormants[(size_t) v]));
    snapBlend.setTarget (t.snapLead && t.mode == scaleMode ? 1.0 : 0.0);
    lowCutBlend.setTarget (t.lowCutOn ? 1.0 : 0.0);
    highCutBlend.setTarget (t.highCutOn ? 1.0 : 0.0);
    lowCutFreq.setTarget (juce::jlimit (10.0, 0.45 * rate, t.lowCutHz));
    highCutFreq.setTarget (juce::jlimit (10.0, 0.45 * rate, t.highCutHz));

    for (int v = 0; v < numVoices; ++v)
    {
        levels[(size_t) v].setTarget (t.on[(size_t) v] ? t.levels[(size_t) v] : 0.0);
        pans[(size_t) v].setTarget (t.pans[(size_t) v]);
    }

    // Lag and Humanize's timing drift, set on the hop clock so any block size renders the same.
    const auto setLagTargets = [this, &t]
    {
        const auto seconds = (double) n / rate;

        for (int v = 0; v < numVoices; ++v)
        {
            // Phase 6 round 2 (P6-HARMONY-S1): from revision 1 the timing is read once at the start
            // of each voiced run and held through it, so a held note doesn't slide in pitch; between
            // runs it follows the curve, so the next run starts from a new value.
            auto timing = humanizeDrift (v, 0, seconds);

            if (t.dspRevision >= 1)
            {
                const auto vi = (size_t) v;

                if (outputVoiced && outputActive[vi])
                {
                    if (! timingHeld[vi])
                    {
                        heldTiming[vi] = timing;
                        timingHeld[vi] = true;
                    }

                    timing = heldTiming[vi];
                }
                else
                {
                    timingHeld[vi] = false;
                }
            }

            const auto lagMs = t.lagMs * (0.8 + 0.2 * v) + t.humanize * humanizeTimingMs * timing;
            lags[(size_t) v].setTarget (juce::jlimit (0.0, (double) lagSize - 4.0, std::max (0.0, lagMs) * rate / 1000.0));
        }
    };

    const auto breathsGain = t.breaths <= 0.0 ? 0.0 : std::pow (10.0, (-60.0 + 60.0 * t.breaths) / 20.0);
    const auto stereoBus = numChannels >= 2;

    auto midiIterator = midi.cbegin();
    const auto midiEnd = midi.cend();

    for (int i = 0; i < numSamples; ++i)
    {
        while (midiIterator != midiEnd && (*midiIterator).samplePosition <= i)
        {
            handleMidi ((*midiIterator).getMessage());
            ++midiIterator;
        }

        // A linear 10 ms fade either side of a reconfiguration.
        if (reconfiguring)
        {
            switchLevel = std::max (0.0, switchLevel - envelopeStep);

            if (switchLevel == 0.0)
            {
                configure();
                clearState();
                reconfiguring = false;
            }
        }
        else if (switchLevel < 1.0 && n >= latency)   // fade in once the new clock's output is real
        {
            switchLevel = std::min (1.0, switchLevel + envelopeStep);
        }

        for (int v = 0; v < numVoices; ++v)
            silent[(size_t) v] = levels[(size_t) v].isSettled() && levels[(size_t) v].getCurrent() == 0.0;

        silent[(size_t) snapShifter] = snapBlend.isSettled() && snapBlend.getCurrent() == 0.0;

        const auto left = channels[0][i];
        const auto right = stereoBus ? channels[1][i] : left;

        writeInput (left, right);

        if (n == nextHopAt)
        {
            hopNotes[(size_t) ((n / hop) & frameMask)] = heldNow;
            setLagTargets();
            nextHopAt += hop;
        }

        decimate();
        computeFrames();
        scanVoicing();
        advanceMarks();

        const auto outputTime = n - latency;

        for (int s = 0; s < numShifters; ++s)
            placeGrains (s, outputTime);

        // The output for analysis time outputTime.
        formant.next();

        for (auto& smoother : voiceFormants)   // Phase 6 round 2
            smoother.next();

        // P6-HARMONY-2 (H1): no division per sample; the index is only read when outputTime >= 0.
        const auto frameIndex = outputTime >= 0 ? outputHop.at (outputTime, hop) : 0;
        const auto frameReady = outputTime >= 0 && frameKnown (frameIndex);
        const auto voiced = frameReady && frames[(size_t) (frameIndex & frameMask)].voiced;   // voicedAt (outputTime)
        envelope = voiced ? std::min (1.0, envelope + envelopeStep) : std::max (0.0, envelope - envelopeStep);
        outputVoiced = voiced;   // Phase 6 round 2 (P6-HARMONY-S1)

        const auto slot = (size_t) (outputTime & ringMask);
        const double x[3] { (double) inputSample (0, outputTime), (double) inputSample (1, outputTime), (double) inputSample (2, outputTime) };

        // Filters, recomputed every 16 samples while their frequency moves.
        const auto lowHz = lowCutFreq.next(), highHz = highCutFreq.next();

        if ((i & 15) == 0 && (lowHz != lastLowCut || highHz != lastHighCut))
        {
            lowCutCoefficients.set (lowHz, std::numbers::sqrt2 / 2.0, rate);
            highCutCoefficients.set (highHz, std::numbers::sqrt2 / 2.0, rate);
            lastLowCut = lowHz;
            lastHighCut = highHz;
        }

        double wetSum[2] { 0.0, 0.0 };
        const auto writeSlot = (size_t) (lagWrite & lagMask);

        for (int v = 0; v < numVoices; ++v)
        {
            const auto vi = (size_t) v;
            auto& shifter = shifters[vi];
            const auto active = ! frameReady ? activeEnvelope[vi] >= 0.5 : frames[(size_t) (frameIndex & frameMask)].active[vi];
            activeEnvelope[vi] = active ? std::min (1.0, activeEnvelope[vi] + activeStep) : std::max (0.0, activeEnvelope[vi] - activeStep);
            outputActive[vi] = active;   // Phase 6 round 2 (P6-HARMONY-S1)

            const auto gain = levels[vi].next() * activeEnvelope[vi];
            double voice[2];

            if (activeStereo)
            {
                for (int c = 0; c < 2; ++c)
                {
                    voice[c] = envelope * (double) shifter.output[(size_t) c][slot] + (1.0 - envelope) * breathsGain * x[c];
                    shifter.output[(size_t) c][slot] = 0.0f;
                }
            }
            else
            {
                voice[0] = voice[1] = envelope * (double) shifter.output[0][slot] + (1.0 - envelope) * breathsGain * x[2];
                shifter.output[0][slot] = 0.0f;
            }

            // Lag, with Humanize's timing drift: a fractional delay after the shifter.
            const auto delay = lags[vi].next();
            const auto whole = (int) delay;
            const auto frac = delay - (double) whole;
            const auto pan = pans[vi].next();

            for (int c = 0; c < 2; ++c)
            {
                auto& line = lagLines[vi][(size_t) c];
                line[writeSlot] = (float) (voice[c] * gain);
                const auto a = (double) line[(size_t) ((lagWrite - whole) & lagMask)];
                const auto b = (double) line[(size_t) ((lagWrite - whole - 1) & lagMask)];
                voice[c] = a + (b - a) * frac;
            }

            if (! stereoBus)
            {
                wetSum[0] += voice[0];
            }
            else if (activeStereo)
            {
                // Pan as a balance.
                wetSum[0] += voice[0] * std::min (1.0, 1.0 - pan);
                wetSum[1] += voice[1] * std::min (1.0, 1.0 + pan);
            }
            else
            {
                // Constant power, its gains worked out again only when Pan moves.
                if (pan != panAt[vi])
                {
                    const auto angle = (pan + 1.0) * pi / 4.0;
                    panLeft[vi] = std::cos (angle);
                    panRight[vi] = std::sin (angle);
                    panAt[vi] = pan;
                }

                wetSum[0] += voice[0] * panLeft[vi];
                wetSum[1] += voice[1] * panRight[vi];
            }
        }

        ++lagWrite;

        // Snap lead to scale, on the lead's own channels.
        auto& snap = shifters[(size_t) snapShifter];
        const auto blend = snapBlend.next();
        double lead[2] { x[0], x[1] };

        if (blend > 0.0)
        {
            for (int c = 0; c < 2; ++c)
            {
                const auto shifted = envelope * (double) snap.output[(size_t) c][slot] + (1.0 - envelope) * x[c];
                lead[c] = x[c] + blend * (shifted - x[c]);
            }
        }

        snap.output[0][slot] = snap.output[1][slot] = 0.0f;

        const auto wetGain = wet.next();
        const auto dryGain = dry.next() * (1.0 - listen.next());
        const auto outGain = output.next();
        const auto bypassAmount = bypass.next();
        const auto switchAmount = switchLevel;
        const auto lowBlend = lowCutBlend.next(), highBlend = highCutBlend.next();

        for (int c = 0; c < (stereoBus ? 2 : 1); ++c)
        {
            auto w = wetSum[c];
            const auto low = lowCuts[(size_t) c].tick (lowCutCoefficients, w).high;
            w += lowBlend * (low - w);
            const auto high = highCuts[(size_t) c].tick (highCutCoefficients, w).low;
            w += highBlend * (high - w);

            auto out = (w * wetGain + lead[c] * dryGain) * outGain;

            if (bypassAmount > 0.0)
                out += (x[c] - out) * bypassAmount;

            channels[c][i] = (float) (out * switchAmount);
        }

        ++n;
    }

    // P6-HARMONY-5: MIDI in a block with no samples, or timed past its end, is applied now rather
    // than dropped, so no note is lost or left hanging.
    for (; midiIterator != midiEnd; ++midiIterator)
        handleMidi ((*midiIterator).getMessage());
}
