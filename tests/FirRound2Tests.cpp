// Phase 6 round 2 for Soul FIR (docs/phase6-design/fir.md): revision 2's summed detector (FIR-S1),
// Subtract's longer a priori SNR constant (FIR-S2), EQ mode without Reduce artifacts' smoothing
// (FIR-S4) and the realised curve the graph draws (FIR-S5). FIR-S3's Resonance tests are in
// FirQ27Tests.cpp, beside the Q2.7 tests they run at revision 2 too. LegacyFirV175Engine is the
// engine before round 2, for revisions 0 and 1. The figures come from
// docs/research/phase6/sound/fir-sound-model.py.

#include "FirShared.h"
#include "LegacyFirV175Engine.h"
#include "SpectralEngine.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double rate = 48000.0;
constexpr double pi = std::numbers::pi;

std::vector<float> whiteNoise (int numSamples, unsigned seed, double rms)
{
    std::mt19937 random (seed);
    std::normal_distribution<float> gauss (0.0f, 1.0f);
    std::vector<float> samples ((size_t) numSamples);

    for (auto& sample : samples)
        sample = (float) (rms * (double) gauss (random));

    return samples;
}

// Noise with a few tones and a level that moves, as FirP6Tests' programme.
std::vector<float> programme (int numSamples, unsigned seed, float level)
{
    std::mt19937 random (seed);
    std::normal_distribution<float> gauss (0.0f, 1.0f);
    std::vector<float> samples ((size_t) numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto t = (double) i / rate;
        const auto swell = 0.5 + 0.5 * std::sin (2.0 * pi * 1.3 * t);
        const auto tones = 0.3 * std::sin (2.0 * pi * 440.0 * t) + 0.2 * std::sin (2.0 * pi * 3150.0 * t) * swell;
        samples[(size_t) i] = level * (float) (swell * (double) gauss (random) * 0.3 + tones);
    }

    return samples;
}

template <typename Function>
void setCurve (fir::Shared& shared, int curve, Function&& valueAt)
{
    for (int i = 0; i < fir::curvePoints; ++i)
        shared.curves[(size_t) curve][(size_t) i].store ((float) valueAt (fir::curveHz (i)));

    shared.curveVersions[(size_t) curve].fetch_add (1);
}

void setFlatProfile (fir::Shared& shared, float power)
{
    for (auto& value : shared.profile)
        value.store (power);

    shared.hasProfile.store (true);
    shared.profileVersion.fetch_add (1);
}

struct Output
{
    std::vector<float> left, right;
    std::vector<float> reduction; // the largest display column after each block
    int latency = 0;
};

// Renders input (both channels) through an engine at the given revision.
template <typename Engine, typename Settings>
Output render (const std::vector<float>& left, const std::vector<float>& right, fir::Shared& shared, const Settings& settings,
               int size, int revision, int blockSize = 512, bool lowLatency = false)
{
    typename Engine::Config config { size, lowLatency, false };
    config.revision = revision;

    const auto owned = std::make_unique<Engine> (config, rate, shared);
    auto& engine = *owned;

    const auto numSamples = (int) left.size();
    Output out { std::vector<float> ((size_t) numSamples), std::vector<float> ((size_t) numSamples), {}, engine.getLatency() };

    for (int position = 0; position < numSamples; position += blockSize)
    {
        const auto count = std::min (blockSize, numSamples - position);

        engine.process (left.data() + position, right.data() + position, nullptr, nullptr,
                        out.left.data() + position, out.right.data() + position, 2, count, settings, true);

        auto largest = 0.0f;

        for (const auto& column : shared.reduction)
            largest = std::max (largest, column.load());

        out.reduction.push_back (largest);
    }

    return out;
}

// The gain at hz, in dB: the averaged cross-spectrum of output against input over 65536-point
// Hann segments, latency taken out, read at the nearest bin.
double transferDb (const std::vector<float>& output, const std::vector<float>& input, int latency, double hz, int from)
{
    constexpr int order = 16, size = 1 << order;

    juce::dsp::FFT fft (order);
    std::vector<float> x ((size_t) size * 2), y ((size_t) size * 2);

    const auto bin = (int) std::lround (hz * size / rate);
    std::complex<double> cross {};
    auto power = 0.0;

    for (int start = from; start + latency + size <= (int) output.size(); start += size / 2)
    {
        std::fill (x.begin(), x.end(), 0.0f);
        std::fill (y.begin(), y.end(), 0.0f);

        for (int i = 0; i < size; ++i)
        {
            const auto window = (float) (0.5 - 0.5 * std::cos (2.0 * pi * i / size));
            x[(size_t) i] = input[(size_t) (start + i)] * window;
            y[(size_t) i] = output[(size_t) (start + latency + i)] * window;
        }

        fft.performRealOnlyForwardTransform (x.data(), true);
        fft.performRealOnlyForwardTransform (y.data(), true);

        const std::complex<double> xs (x[(size_t) bin * 2], x[(size_t) bin * 2 + 1]), ys (y[(size_t) bin * 2], y[(size_t) bin * 2 + 1]);
        cross += ys * std::conj (xs);
        power += std::norm (xs);
    }

    return 20.0 * std::log10 (std::abs (cross) / power);
}

// A -12 dB cut a sixth of an octave wide (full width at half depth) at centreHz.
double notchDb (double hz, double centreHz)
{
    const auto sigma = (1.0 / 6.0) / 2.355;
    const auto octaves = std::log2 (std::max (hz, 20.0) / centreHz);
    return -12.0 * std::exp (-0.5 * (octaves / sigma) * (octaves / sigma));
}
} // namespace

// Revisions 0 and 1 ------------------------------------------------------------------------------

TEST_CASE ("FIR round 2: revisions 0 and 1 render as before round 2, in every mode", "[fir][round2]")
{
    const auto revision = GENERATE (0, 1);
    const auto mode = GENERATE (fir::eq, fir::gate, fir::compressor, fir::subtract, fir::resonance);
    const auto size = GENERATE (1024, 4096);

    INFO ("revision " << revision << ", mode " << mode << ", size " << size);

    constexpr int numSamples = 72000;
    const auto left = programme (numSamples, 1, 0.3f), right = programme (numSamples, 2, 0.15f);

    const auto prepare = [] (fir::Shared& shared)
    {
        setCurve (shared, fir::eq, [] (double hz) { return notchDb (hz, 120.0) + (hz > 3000.0 ? 3.0 : 0.0); });
        setCurve (shared, fir::gate, [] (double hz) { return hz < 1000.0 ? -30.0 : -45.0; });
        setCurve (shared, fir::compressor, [] (double hz) { return hz < 2000.0 ? -40.0 : -20.0; });
        setFlatProfile (shared, 2.0e-4f);
    };

    fir::Shared sharedNow, sharedOld;
    prepare (sharedNow);
    prepare (sharedOld);

    fir::FrameSettings now;
    fir::legacyV175::FrameSettings old;
    now.mode = old.mode = mode;
    now.compSlope = old.compSlope = 0.75;

    const auto a = render<fir::SpectralEngine> (left, right, sharedNow, now, size, revision, 300);
    const auto b = render<fir::legacyV175::SpectralEngine> (left, right, sharedOld, old, size, revision, 300);

    REQUIRE (a.left == b.left);
    REQUIRE (a.right == b.right);
    REQUIRE (a.reduction == b.reduction);
}

TEST_CASE ("FIR round 2: what revision 2 leaves alone renders as revision 1", "[fir][round2]")
{
    // EQ mode with Reduce artifacts off (S4 only skips the smoothing), and Subtract at 1024 and
    // 2048 at the default Smoothing, where 7 frames are shorter than its own 76.5 ms (S2).
    struct Case { int mode, size; bool reduce; };
    const auto c = GENERATE (Case { fir::eq, 4096, false }, Case { fir::eq, 1024, false },
                             Case { fir::subtract, 1024, true }, Case { fir::subtract, 2048, true });

    INFO ("mode " << c.mode << ", size " << c.size);

    constexpr int numSamples = 72000;
    const auto left = programme (numSamples, 3, 0.3f), right = programme (numSamples, 4, 0.2f);

    const auto prepare = [] (fir::Shared& shared)
    {
        setCurve (shared, fir::eq, [] (double hz) { return notchDb (hz, 250.0) - (hz > 5000.0 ? 4.0 : 0.0); });
        setFlatProfile (shared, 2.0e-4f);
    };

    fir::Shared sharedNow, sharedOld;
    prepare (sharedNow);
    prepare (sharedOld);

    fir::FrameSettings now;
    fir::legacyV175::FrameSettings old;
    now.mode = old.mode = c.mode;
    now.reduceArtifacts = old.reduceArtifacts = c.reduce;

    const auto a = render<fir::SpectralEngine> (left, right, sharedNow, now, c.size, 2);
    const auto b = render<fir::legacyV175::SpectralEngine> (left, right, sharedOld, old, c.size, 1);

    REQUIRE (a.left == b.left);
    REQUIRE (a.right == b.right);
}

// FIR-S1 -----------------------------------------------------------------------------------------

TEST_CASE ("FIR round 2 S1: a sine reads its level wherever it falls between bins", "[fir][round2]")
{
    // Compressor mode, Threshold -30 dB, 2:1, a sine at -20 dB: 5 dB of reduction if the sine
    // reads -20. The display's largest column is the largest bin's. Model: within 0.006 dB of the
    // level at every offset; the loudest bin read up to 2.1 dB low half-way.
    const auto size = GENERATE (1024, 4096, 16384);
    const auto offset = GENERATE (0.0, 0.25, 0.5);
    const auto bin = std::round (4000.0 * size / rate);
    const auto hz = (bin + offset) * rate / size;

    std::vector<float> input ((size_t) (2.5 * rate));

    for (size_t i = 0; i < input.size(); ++i)
        input[i] = (float) (0.1 * std::sin (2.0 * pi * hz * (double) i / rate));

    const auto reductionAt = [&] (int revision)
    {
        fir::Shared shared;
        setCurve (shared, fir::compressor, [] (double) { return -30.0; });

        fir::FrameSettings settings;
        settings.mode = fir::compressor;
        settings.compSlope = 0.5;

        return (double) render<fir::SpectralEngine> (input, input, shared, settings, size, revision).reduction.back();
    };

    const auto now = reductionAt (2), before = reductionAt (1);

    std::printf ("fir round 2 S1: size %d, %.2f bins over, reduction %.3f dB (revision 1: %.3f)\n", size, offset, now, before);

    CHECK (std::abs (now - 5.0) < 0.05);

    if (offset == 0.5)
        CHECK (before < 4.5);
}

TEST_CASE ("FIR round 2 S1: a note with vibrato reads steady, and Gate under it stays open", "[fir][round2]")
{
    // A 1 kHz note at -20 dB with +/-30 Hz of vibrato at 5.5 Hz, at 4096. Model: it reads -20.28 to
    // -20.0 dB (the loudest bin: -24.7 to -20.4), so Gate at -21 dB never shuts; the output's
    // 1024-sample level dips at most 1.4 dB (revision 1: 41 dB).
    constexpr int size = 4096;
    std::vector<float> input ((size_t) (4.0 * rate));
    auto phase = 0.0;

    for (size_t i = 0; i < input.size(); ++i)
    {
        phase += 2.0 * pi * (1000.0 + 30.0 * std::sin (2.0 * pi * 5.5 * (double) i / rate)) / rate;
        input[i] = (float) (0.1 * std::sin (phase));
    }

    const auto deepestDip = [&] (int revision)
    {
        fir::Shared shared;
        setCurve (shared, fir::gate, [] (double) { return -21.0; });

        fir::FrameSettings settings;
        settings.mode = fir::gate;
        settings.gateFloorGain = 0.01;

        const auto out = render<fir::SpectralEngine> (input, input, shared, settings, size, revision);

        auto deepest = 0.0;

        for (int start = 48000; start + out.latency + 1024 <= (int) input.size(); start += 1024)
        {
            auto in = 0.0, outPower = 0.0;

            for (int i = 0; i < 1024; ++i)
            {
                in += (double) input[(size_t) (start + i)] * (double) input[(size_t) (start + i)];
                outPower += (double) out.left[(size_t) (start + out.latency + i)] * (double) out.left[(size_t) (start + out.latency + i)];
            }

            deepest = std::min (deepest, 10.0 * std::log10 (outPower / in));
        }

        return deepest;
    };

    const auto now = deepestDip (2), before = deepestDip (1);
    std::printf ("fir round 2 S1: vibrato through Gate at -21 dB, deepest dip %.2f dB (revision 1: %.2f)\n", now, before);

    CHECK (now > -2.0);
    CHECK (before < -10.0);

    // Compressor at 4:1, Threshold -30 dB: 7.5 dB of cut, swinging under 0.5 dB (the reading's 0.28
    // dB times 0.75).
    fir::Shared shared;
    setCurve (shared, fir::compressor, [] (double) { return -30.0; });

    fir::FrameSettings settings;
    settings.mode = fir::compressor;
    settings.compSlope = 0.75;

    const auto out = render<fir::SpectralEngine> (input, input, shared, settings, size, 2);
    const auto first = (size_t) (48000 / 512);
    const auto [low, high] = std::minmax_element (out.reduction.begin() + (long) first, out.reduction.end() - 2);

    std::printf ("fir round 2 S1: vibrato at 4:1, cut %.2f to %.2f dB\n", (double) *low, (double) *high);

    CHECK (*high - *low < 0.5f);
    CHECK (std::abs (*high - 7.5f) < 0.3f);
}

// FIR-S2 -----------------------------------------------------------------------------------------

TEST_CASE ("FIR round 2 S2: Subtract meets Reduction at 4096 and 8192, and a tone keeps its level", "[fir][round2]")
{
    // White noise at -40 dB rms with its own profile, the defaults (Reduction -18 dB, Smoothing
    // 35 %). Model: the residual is -17.3 dB at 4096 and -17.5 at 8192 (revision 1: -15.4 and
    // -15.0); a -50 dBFS tone loses 0.57 and 0.54 dB either way.
    const auto size = GENERATE (4096, 8192);
    constexpr int numSamples = (int) (8.0 * rate);

    const auto noise = whiteNoise (numSamples, 7, 0.01);
    const auto toneHz = std::round (1000.0 * size / rate) * rate / size;

    auto withTone = noise;

    for (int i = 0; i < numSamples; ++i)
        withTone[(size_t) i] += (float) (std::pow (10.0, -50.0 / 20.0) * std::sin (2.0 * pi * toneHz * i / rate));

    const auto run = [&] (const std::vector<float>& input, int revision)
    {
        fir::Shared shared;
        setFlatProfile (shared, 1.0e-4f);

        fir::FrameSettings settings;
        settings.mode = fir::subtract;
        settings.source = fir::learnedSource;

        return render<fir::SpectralEngine> (input, input, shared, settings, size, revision);
    };

    const auto residualDb = [&] (const Output& out)
    {
        auto in = 0.0, outPower = 0.0;

        for (int i = 48000; i + out.latency < numSamples; ++i)
        {
            in += (double) noise[(size_t) i] * (double) noise[(size_t) i];
            outPower += (double) out.left[(size_t) (i + out.latency)] * (double) out.left[(size_t) (i + out.latency)];
        }

        return 10.0 * std::log10 (outPower / in);
    };

    // The tone's part of the output: its projection on the tone.
    const auto toneDb = [&] (const Output& out)
    {
        std::complex<double> sum {};
        auto count = 0;

        for (int i = 48000; i + out.latency < numSamples; ++i, ++count)
            sum += (double) out.left[(size_t) (i + out.latency)] * std::polar (1.0, -2.0 * pi * toneHz * i / rate);

        return 20.0 * std::log10 (2.0 * std::abs (sum) / count / std::pow (10.0, -50.0 / 20.0));
    };

    const auto now = residualDb (run (noise, 2)), before = residualDb (run (noise, 1));
    const auto toneNow = toneDb (run (withTone, 2)), toneBefore = toneDb (run (withTone, 1));

    std::printf ("fir round 2 S2: size %d, residual %.2f dB (revision 1: %.2f), -50 dBFS tone %.2f dB (revision 1: %.2f)\n",
                 size, now, before, toneNow, toneBefore);

    CHECK (std::abs (now - 20.0 * std::log10 (0.125)) < 1.0);
    CHECK (before > -16.5);
    CHECK (std::abs (toneNow - toneBefore) < 0.1);
}

// FIR-S4 and S5 ----------------------------------------------------------------------------------

TEST_CASE ("FIR round 2 S4 and S5: EQ mode realises the curve the graph draws", "[fir][round2]")
{
    // A -12 dB cut a sixth of an octave wide at 60 Hz, and at 1 kHz. Model 5: 60 Hz is heard at
    // -7.05 dB at 4096 without the smoothing (-3.3 with it, revision 1), 1 kHz at -11.9. The engine's
    // response, measured, meets realisedCurve within 0.2 dB.
    const auto size = GENERATE (1024, 4096, 16384);
    const auto revision = GENERATE (1, 2);
    const auto centre = GENERATE (60.0, 1000.0);

    INFO ("size " << size << ", revision " << revision << ", centre " << centre);

    const auto input = whiteNoise (1 << 20, 9, 0.1);

    fir::Shared shared;
    setCurve (shared, fir::eq, [&] (double hz) { return notchDb (hz, centre); });

    std::vector<float> table ((size_t) fir::curvePoints);

    for (int i = 0; i < fir::curvePoints; ++i)
        table[(size_t) i] = shared.curves[(size_t) fir::eq][(size_t) i].load();

    fir::FrameSettings settings;
    settings.mode = fir::eq;

    const auto out = render<fir::SpectralEngine> (input, input, shared, settings, size, revision);

    std::vector<float> realised;
    fir::SpectralEngine::realisedCurve (size, false, revision, rate, table.data(), true, realised);

    // The curve point nearest the centre.
    auto point = 0;

    for (int i = 1; i < fir::curvePoints; ++i)
        if (std::abs (std::log (fir::curveHz (i) / centre)) < std::abs (std::log (fir::curveHz (point) / centre)))
            point = i;

    const auto hz = fir::curveHz (point);
    const auto measured = transferDb (out.left, input, out.latency, hz, 2 * size);

    std::printf ("fir round 2 S5: size %d, revision %d, cut at %.0f Hz: measured %.2f dB, drawn %.2f dB\n",
                 size, revision, centre, measured, (double) realised[(size_t) point]);

    CHECK (std::abs (measured - (double) realised[(size_t) point]) < 0.2);

    if (size == 4096 && centre == 60.0)
        CHECK (std::abs (measured - (revision == 2 ? -7.05 : -3.3)) < 0.3);
}
