// Phase 6 round 2 for Soul Verb (docs/phase6-design/verb.md): Air (P6-VERB-S1), Freeze in long
// frames (S2), Shimmer's correlated crossfade (S3) and softer early reflections (S4). Every limit
// was run first through the note's model, docs/phase6-design/verb-model.py, measuring what the
// test measures; the figures are in the note's As built.

#include "AllocationCount.h"
#include "IrBuilder.h"
#include "VerbChain.h"
#include "VerbDsp.h"
#include "VerbLibrary.h"
#include "VerbProcessor.h"
#include "VerbW3.h"

#include <fancy/dsp/PitchShifter.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double rate = 48000.0;
constexpr double pi = std::numbers::pi;
constexpr int second = 48000;
using verb::ModuleType;
using Mode = verb::Convolver::Mode;

verb::ModuleSpec reverbSpec (std::initializer_list<std::pair<const char*, float>> values, int seed)
{
    verb::ModuleSpec module;
    module.type = ModuleType::reverb;
    module.seed = seed;

    const auto& settings = verb::settingsOf (ModuleType::reverb);

    for (size_t i = 0; i < settings.size(); ++i)
        module.values[i] = settings[i].defaultValue;

    for (const auto& [id, value] : values)
        for (size_t i = 0; i < settings.size(); ++i)
            if (juce::String (settings[i].id) == id)
                module.values[i] = value;

    return module;
}

// Concert Hall's recipe (plugins/verb/library/recipes.json), one path, as the model's replica.
verb::ModuleSpec concertHall (float air)
{
    return reverbSpec ({ { "length", 3.8f }, { "decay", 2.2f }, { "density", 90.0f }, { "damping", 40.0f }, { "spread", 100.0f },
                         { "lowDecay", 1.3f }, { "highDecay", 0.65f }, { "size", 28.0f }, { "buildUp", 90.0f }, { "early", 2.0f },
                         { "air", air } },
                       203);
}

verb::BuiltIr build (const verb::ModuleSpec& module, int revision = 0)
{
    verb::ChainSpec chain;
    chain.modules.push_back (module);
    chain.revision = revision;
    return verb::buildIr (chain, rate);
}

std::vector<double> channelOf (const juce::AudioBuffer<float>& audio, int channel)
{
    const auto* samples = audio.getReadPointer (channel);
    return { samples, samples + audio.getNumSamples() };
}

bool sameAudio (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples())
        return false;

    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        if (! std::equal (a.getReadPointer (ch), a.getReadPointer (ch) + a.getNumSamples(), b.getReadPointer (ch)))
            return false;

    return true;
}

int orderFor (size_t length)
{
    auto order = 0;

    while (((size_t) 1 << order) < length)
        ++order;

    return order;
}

// A brick-wall octave band around fc, by FFT over twice the length (the model's octave_brick).
std::vector<double> octaveBrick (const std::vector<double>& x, double fc)
{
    const auto order = orderFor (2 * x.size());
    const auto size = (size_t) 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> data (2 * size, 0.0f);

    for (size_t i = 0; i < x.size(); ++i)
        data[i] = (float) x[i];

    fft.performRealOnlyForwardTransform (data.data(), true);

    for (size_t k = 0; k <= size / 2; ++k)
    {
        const auto hz = (double) k * rate / (double) size;

        if (! (hz >= fc / std::sqrt (2.0) && hz < fc * std::sqrt (2.0)))
            data[2 * k] = data[2 * k + 1] = 0.0f;
    }

    fft.performRealOnlyInverseTransform (data.data());
    return { data.begin(), data.begin() + (std::ptrdiff_t) x.size() };
}

// T30: a line fitted to the Schroeder curve from -5 to -35 dB (the model's t30).
double t30 (const std::vector<double>& x)
{
    std::vector<double> edc (x.size());
    auto sum = 0.0;

    for (size_t i = x.size(); i-- > 0;)
    {
        sum += x[i] * x[i];
        edc[i] = sum;
    }

    // The total first: converting edc[0] in place would divide every later value by 0 dB's 0.
    const auto total = edc.empty() ? 0.0 : edc[0];

    if (total <= 0.0)
        return 0.0;

    for (auto& value : edc)
        value = 10.0 * std::log10 (value / total + 1.0e-300);

    const auto first = (size_t) (std::find_if (edc.begin(), edc.end(), [] (double v) { return v <= -5.0; }) - edc.begin());
    const auto last = (size_t) (std::find_if (edc.begin(), edc.end(), [] (double v) { return v <= -35.0; }) - edc.begin());

    if (last <= first + 1 || last >= edc.size())
        return 0.0;

    auto st = 0.0, se = 0.0, stt = 0.0, ste = 0.0;
    const auto n = (double) (last - first);

    for (auto i = first; i < last; ++i)
    {
        const auto t = (double) i / rate;
        st += t;
        se += edc[i];
        stt += t * t;
        ste += t * edc[i];
    }

    const auto slope = (n * ste - st * se) / (n * stt - st * st);
    return -60.0 / slope;
}

std::vector<double> gaussian (int n, unsigned seed, double scale = 1.0)
{
    std::mt19937 random (seed);
    std::normal_distribution<double> noise (0.0, scale);
    std::vector<double> x ((size_t) n);

    for (auto& value : x)
        value = noise (random);

    return x;
}

// The mean power folded over a period, smoothed over 1 ms and read peak to peak in dB (the model's
// folded()), with the level against the input's.
std::pair<double, double> foldedRipple (const std::vector<double>& y, const std::vector<double>& x, size_t skip, size_t period)
{
    std::vector<double> profile (period, 0.0);
    const auto cycles = (y.size() - skip) / period;

    for (size_t c = 0; c < cycles; ++c)
        for (size_t i = 0; i < period; ++i)
            profile[i] += y[skip + c * period + i] * y[skip + c * period + i] / (double) cycles;

    constexpr size_t smooth = 48;
    std::vector<double> smoothed (period, 0.0);

    for (size_t i = 0; i < period; ++i)
        for (size_t j = 0; j < smooth; ++j)
            smoothed[i] += profile[(i + j) % period] / (double) smooth;

    const auto [low, high] = std::minmax_element (smoothed.begin(), smoothed.end());

    auto inPower = 0.0, outPower = 0.0;

    for (auto i = skip; i < y.size(); ++i)
    {
        outPower += y[i] * y[i];
        inPower += x[i] * x[i];
    }

    return { 10.0 * std::log10 (outPower / inPower), 10.0 * std::log10 (*high / *low) };
}

std::vector<double> shift (const std::vector<double>& x, fancy::dsp::PitchShifter::Mode mode, double ratio = 2.0)
{
    fancy::dsp::PitchShifter shifter;
    shifter.prepare (rate);
    shifter.setMode (mode);

    std::vector<double> y (x.size());

    for (size_t i = 0; i < x.size(); ++i)
        shifter.process (&x[i], &y[i], 1, ratio);

    return y;
}

// The RMS of the 20-300 Hz fluctuation of the envelope (|analytic signal|), in % of its mean (the
// round-2 model's freeze_fluctuation). x.size() must be a power of two.
double fluctuation (const std::vector<double>& x)
{
    const auto n = x.size();
    const auto order = orderFor (n);
    juce::dsp::FFT fft (order);
    std::vector<juce::dsp::Complex<float>> in (n), out (n);

    for (size_t i = 0; i < n; ++i)
        in[i] = { (float) x[i], 0.0f };

    fft.perform (in.data(), out.data(), false);

    for (size_t k = 1; k < n; ++k)
        out[k] *= k < n / 2 ? 2.0f : (k == n / 2 ? 1.0f : 0.0f);

    fft.perform (out.data(), in.data(), true);

    std::vector<float> envelope (2 * n, 0.0f);
    auto mean = 0.0;

    for (size_t i = 0; i < n; ++i)
    {
        envelope[i] = std::abs (in[i]);
        mean += (double) envelope[i] / (double) n;
    }

    for (size_t i = 0; i < n; ++i)
        envelope[i] -= (float) mean;

    fft.performRealOnlyForwardTransform (envelope.data(), true);
    auto band = 0.0;

    for (size_t k = 0; k <= n / 2; ++k)
    {
        const auto hz = (double) k * rate / (double) n;

        if (hz >= 20.0 && hz <= 300.0)
            band += (double) envelope[2 * k] * envelope[2 * k] + (double) envelope[2 * k + 1] * envelope[2 * k + 1];
    }

    return 100.0 * std::sqrt (2.0 * band) / (double) n / mean;
}

// Verb's wet path, as Verb W3's tests render it, at a DSP revision (the convolver's too).
struct Render
{
    std::vector<float> left, right;
};

std::vector<float> decayingNoise (double seconds, double rt, unsigned seed)
{
    const auto noise = gaussian ((int) (seconds * rate), seed, 0.05);
    std::vector<float> ir (noise.size());

    for (size_t i = 0; i < ir.size(); ++i)
        ir[i] = (float) (noise[i] * std::exp (-6.907755 * (double) i / rate / rt));

    return ir;
}

std::vector<float> chord (int n)
{
    std::vector<float> x ((size_t) n, 0.0f);

    for (int i = 0; i < (int) (1.2 * rate) && i < n; ++i)
    {
        const auto t = (double) i / rate;
        auto sum = 0.0;

        for (const auto f0 : { 196.0, 246.9, 293.7 })
            for (int k = 1; k <= 5; ++k)
                sum += std::sin (2.0 * pi * f0 * k * t) / k;

        x[(size_t) i] = (float) (sum * std::min (1.0, t / 0.01) * std::exp (-t / 0.8) * 0.1);
    }

    return x;
}

Render render (const std::vector<float>& input, int revision, int blockSize, int freezeAt, int* blocksToCapture = nullptr, int* allocations = nullptr)
{
    const auto left = decayingNoise (3.5, 2.5, 1), right = decayingNoise (3.5, 2.5, 2);
    auto convolver = std::make_unique<verb::Convolver> (left.data(), right.data(), (int) left.size(), Mode::zeroLatency, 8192, nullptr, revision);
    convolver->setLoopInfo (1.0, 2.5);

    VerbDsp dsp;
    dsp.prepare (rate, verb::Convolver::latencyOf (Mode::zeroLatency));
    dsp.offer (std::move (convolver));

    VerbDsp::Targets targets;
    targets.wet = 1.0;
    targets.dry = 0.0;
    targets.dspRevision = revision;
    dsp.snapToTargets (targets);

    Render out { input, input };
    auto capturing = -1;

    for (int start = 0; start < (int) input.size(); start += blockSize)
    {
        const auto count = std::min (blockSize, (int) input.size() - start);
        targets.freeze = freezeAt >= 0 && start >= freezeAt;
        dsp.setTargets (targets);

        float* channels[] { out.left.data() + start, out.right.data() + start };

        if (allocations != nullptr && start >= freezeAt - 4 * blockSize)
            fancy::test::beginAllocationCount();

        dsp.process (channels, 2, count, true);

        if (allocations != nullptr && start >= freezeAt - 4 * blockSize)
            *allocations += fancy::test::endAllocationCount();

        if (targets.freeze && capturing < 0 && blocksToCapture != nullptr)
        {
            ++*blocksToCapture;

            if (! dsp.isFreezeCapturing())
                capturing = 0;
        }
    }

    return out;
}

// Third octaves from 31 Hz to 16 kHz in dB, by FFT of x[from, to) under a Hann window.
std::vector<double> thirdOctaves (const std::vector<float>& x, size_t from, size_t to)
{
    const auto n = to - from;
    const auto order = orderFor (n);
    const auto size = (size_t) 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> data (2 * size, 0.0f);

    for (size_t i = 0; i < n; ++i)
        data[i] = x[from + i] * (float) (0.5 - 0.5 * std::cos (2.0 * pi * (double) i / (double) (n - 1)));

    fft.performRealOnlyForwardTransform (data.data(), true);
    std::vector<double> bands;

    for (int b = -15; b <= 12; ++b)
    {
        const auto centre = 1000.0 * std::exp2 ((double) b / 3.0);
        auto sum = 0.0;

        for (size_t k = 0; k <= size / 2; ++k)
        {
            const auto hz = (double) k * rate / (double) size;

            if (hz >= centre * std::exp2 (-1.0 / 6.0) && hz < centre * std::exp2 (1.0 / 6.0))
                sum += (double) data[2 * k] * data[2 * k] + (double) data[2 * k + 1] * data[2 * k + 1];
        }

        bands.push_back (10.0 * std::log10 (std::max (sum, 1.0e-30)));
    }

    return bands;
}

// The spectrum revision 2's Freeze holds, in the same third octaves: the mean power of its eight
// 16384-point Hann frames a quarter apart, ending at `end` (at 48 kHz).
std::vector<double> capturedThirdOctaves (const std::vector<float>& x, size_t end)
{
    constexpr size_t frameSize = 16384, frameHop = frameSize / 4;
    constexpr int frames = 8;
    juce::dsp::FFT fft (14);
    std::vector<double> power (frameSize / 2 + 1, 0.0);
    std::vector<float> data (2 * frameSize);

    for (int f = 0; f < frames; ++f)
    {
        const auto from = end - frameSize - (size_t) (frames - 1 - f) * frameHop;
        std::fill (data.begin(), data.end(), 0.0f);

        for (size_t i = 0; i < frameSize; ++i)
            data[i] = x[from + i] * (float) (0.5 - 0.5 * std::cos (2.0 * pi * (double) i / (double) frameSize));

        fft.performRealOnlyForwardTransform (data.data(), true);

        for (size_t k = 0; k <= frameSize / 2; ++k)
            power[k] += (double) data[2 * k] * data[2 * k] + (double) data[2 * k + 1] * data[2 * k + 1];
    }

    std::vector<double> bands;

    for (int b = -15; b <= 12; ++b)
    {
        const auto centre = 1000.0 * std::exp2 ((double) b / 3.0);
        auto sum = 0.0;

        for (size_t k = 0; k <= frameSize / 2; ++k)
        {
            const auto hz = (double) k * rate / (double) frameSize;

            if (hz >= centre * std::exp2 (-1.0 / 6.0) && hz < centre * std::exp2 (1.0 / 6.0))
                sum += power[k];
        }

        bands.push_back (10.0 * std::log10 (std::max (sum, 1.0e-30)));
    }

    return bands;
}

// The energy of x above `from` Hz against below `to` Hz, in dB.
double highOverLowDb (const std::vector<double>& x, double from, double to)
{
    const auto order = orderFor (4096);
    const auto size = (size_t) 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> data (2 * size, 0.0f);

    for (size_t i = 0; i < x.size() && i < size; ++i)
        data[i] = (float) x[i];

    fft.performRealOnlyForwardTransform (data.data(), true);
    auto high = 0.0, low = 0.0;

    for (size_t k = 1; k <= size / 2; ++k)
    {
        const auto hz = (double) k * rate / (double) size;
        const auto power = (double) data[2 * k] * data[2 * k] + (double) data[2 * k + 1] * data[2 * k + 1];

        if (hz >= from && hz < 20000.0)
            high += power;
        else if (hz < to)
            low += power;
    }

    return 10.0 * std::log10 (high / low);
}
} // namespace

// S1: Air --------------------------------------------------------------------------------------

TEST_CASE ("Verb S1: a generator saved without Air reads 0 and builds as before; a new one gets 100", "[verb][p6r2]")
{
    auto tree = verb::makeModule (ModuleType::reverb, 1);
    CHECK ((float) tree["air"] == verb::newModuleAir);

    tree.removeProperty ("air", nullptr);
    tree.setProperty ("early", 1.0f, nullptr);

    auto chain = verb::makeChain();
    chain.appendChild (tree, nullptr);

    const auto spec = verb::readChain (chain);
    REQUIRE (spec.modules.size() == 1);
    CHECK (spec.modules[0].values[verb::reverbAirIndex] == 0.0f);

    auto explicitZero = spec;
    explicitZero.modules[0].values[verb::reverbAirIndex] = 0.0f;
    CHECK (sameAudio (verb::buildIr (spec, rate).audio, verb::buildIr (explicitZero, rate).audio));

    // A File module saved without it reads 0.
    auto file = verb::makeModule (ModuleType::file, 2);
    auto fileChain = verb::makeChain();
    fileChain.appendChild (file, nullptr);
    CHECK (verb::readChain (fileChain).modules[0].air == 0.0f);
}

TEST_CASE ("Verb S1: the Air pass at 0 leaves the IR to the bit", "[verb][p6r2]")
{
    auto a = gaussian (second, 3), b = gaussian (second, 4);
    const auto oldA = a, oldB = b;
    verb::applyAir ({ &a, &b }, 0.0, rate);
    CHECK (a == oldA);
    CHECK (b == oldB);
}

TEST_CASE ("Verb S1: at Air 100 % Concert Hall's highs die away as the model's do", "[verb][p6r2]")
{
    // The model (verb-model.py, three seeds): T30 at Air 100 against Air 0 is 0.943 at 1 kHz, 0.78 at
    // 4 kHz, 0.61 at 8 kHz and 0.35 at 16 kHz; seed to seed within 0.001, 0.011, 0.027 and 0.007.
    const auto dry = channelOf (build (concertHall (0.0f)).audio, 0);
    const auto aired = channelOf (build (concertHall (100.0f)).audio, 0);
    REQUIRE (dry.size() == aired.size());

    const std::pair<double, double> expected[] { { 1000.0, 0.943 }, { 4000.0, 0.78 }, { 8000.0, 0.61 }, { 16000.0, 0.35 } };

    for (const auto& [hz, ratio] : expected)
    {
        const auto measured = t30 (octaveBrick (aired, hz)) / t30 (octaveBrick (dry, hz));
        CAPTURE (hz, measured, ratio);
        CHECK (std::abs (measured / ratio - 1.0) < (hz == 1000.0 ? 0.06 : 0.10));
    }
}

TEST_CASE ("Verb S1: a library IR with Air keeps the library's loudness; without, it plays the packed audio", "[verb][p6r2]")
{
    const juce::String key = "Halls/Concert Hall";
    const auto audio = verb::Library::builtIn().load (key);
    REQUIRE (audio != nullptr);

    const auto make = [&] (float air)
    {
        verb::ModuleSpec module;
        module.type = ModuleType::file;
        module.file = audio;
        module.factory = key;
        module.mono = false;
        module.trueStereo = true;
        module.gainMode = 0; // 0 dB, no SRC gain
        module.air = air;
        return build (module).audio;
    };

    const auto off = make (0.0f), on = make (100.0f);

    // Off: LL as packed, to the bit.
    REQUIRE (off.getNumSamples() == audio->audio.getNumSamples());
    CHECK (std::equal (off.getReadPointer (0), off.getReadPointer (0) + off.getNumSamples(), audio->audio.getReadPointer (0)));

    const auto offEnergy = verb::outputEnergy (off, rate, verb::libraryLoudnessSeconds);
    const auto onEnergy = verb::outputEnergy (on, rate, verb::libraryLoudnessSeconds);
    const auto differenceDb = 10.0 * std::log10 (onEnergy / offEnergy);
    CAPTURE (differenceDb);
    CHECK (std::abs (differenceDb) < 0.1);
    CHECK_FALSE (sameAudio (off, on));
}

TEST_CASE ("Verb S1: choosing a library IR writes its recipe's Air", "[verb][p6r2]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    const auto recipes = verb::parseRecipes (juce::File (FANCY_SOURCE_DIR "/plugins/verb/library/recipes.json").loadFileAsString());
    REQUIRE (recipes.size() == 32);

    for (const auto& recipe : recipes)
    {
        INFO (recipe.name);
        const auto noAir = recipe.category == "Plates" || recipe.name == "Metal Ping" || recipe.name == "Reverse Swell";
        CHECK (recipe.air == (noAir ? 0 : 100));

        const auto* entry = verb::Library::builtIn().find (recipe.category + "/" + recipe.name);
        REQUIRE (entry != nullptr);
        CHECK (entry->air == recipe.air);
    }

    VerbProcessor processor;
    const auto uid = processor.addModule (ModuleType::file, 0);

    REQUIRE (processor.loadLibrary (uid, "Halls/Concert Hall"));
    CHECK ((float) processor.getChain().getChildWithProperty (verb::ids::uid, uid)[verb::ids::air] == 100.0f);

    REQUIRE (processor.loadLibrary (uid, "Plates/Vocal Plate"));
    CHECK ((float) processor.getChain().getChildWithProperty (verb::ids::uid, uid)[verb::ids::air] == 0.0f);

    // A new instance is at revision 2, and a generator it adds has Air at 100.
    CHECK (processor.getDspRevision() == 2);
    const auto reverb = processor.addModule (ModuleType::reverb, 1);
    CHECK ((float) processor.getChain().getChildWithProperty (verb::ids::uid, reverb)["air"] == 100.0f);
}

// S4: softer early reflections ---------------------------------------------------------------------

TEST_CASE ("Verb S4: revisions 0 and 1 place impulses; revision 2's set has their energy", "[verb][p6r2]")
{
    const auto type = GENERATE (verb::EarlyType::room, verb::EarlyType::hall);
    const auto paths = GENERATE (2, 4);
    INFO ("type " << (int) type << ", paths " << paths);

    const auto length = (size_t) second;
    const auto zero = verb::earlyReflections (type, 8.0, paths, length, rate, 107, 0);
    const auto one = verb::earlyReflections (type, 8.0, paths, length, rate, 107, 1);
    const auto two = verb::earlyReflections (type, 8.0, paths, length, rate, 107, 2);
    CHECK (zero == one);

    auto impulses = 0;
    auto zeroEnergy = 0.0, twoEnergy = 0.0;

    for (int p = 0; p < paths; ++p)
    {
        for (size_t i = 0; i < length; ++i)
        {
            impulses += zero[(size_t) p][i] != 0.0 ? 1 : 0;
            zeroEnergy += zero[(size_t) p][i] * zero[(size_t) p][i];
            twoEnergy += two[(size_t) p][i] * two[(size_t) p][i];
        }
    }

    CHECK (impulses > 10 * paths); // 24 (Hall) or 62 (Room) per path, a few landing together
    CHECK (std::abs (10.0 * std::log10 (twoEnergy / zeroEnergy)) < 0.5);
}

TEST_CASE ("Verb S4: each bounce takes at least 3 dB more off the highs", "[verb][p6r2]")
{
    // The model of this shelf (corner 2 kHz, -3.05 dB at 8 kHz): 8-20 kHz against below 250 Hz,
    // -3.17 dB per bounce on a flat spectrum.
    juce::Random randomA (5), randomB (5);
    const auto one = verb::softReflection (1.0, 1, rate, randomA);
    const auto two = verb::softReflection (1.0, 2, rate, randomB);

    const auto drop = highOverLowDb (one, 8000.0, 250.0) - highOverLowDb (two, 8000.0, 250.0);
    CAPTURE (drop);
    CHECK (drop >= 3.0);
    CHECK (drop < 3.5);
}

TEST_CASE ("Verb S4: a generator with Early Room builds as before in revisions 0 and 1, and softer in 2", "[verb][p6r2]")
{
    const auto module = reverbSpec ({ { "length", 1.0f }, { "decay", 0.6f }, { "size", 8.0f }, { "early", 1.0f } }, 107);
    const auto zero = build (module, 0), one = build (module, 1), two = build (module, 2);
    CHECK (sameAudio (zero.audio, one.audio));
    CHECK_FALSE (sameAudio (zero.audio, two.audio));
}

// S3: Shimmer's crossfade ----------------------------------------------------------------------

TEST_CASE ("Verb S3: the correlated crossfade keeps a diffuse tail's power flat", "[verb][p6r2]")
{
    // The model on 8 s of noise: ripple 0.22 dB (today's two raised cosines 3.10 dB).
    const auto x = gaussian (8 * second, 4, 0.1);
    const auto skip = (size_t) (0.1 * rate);
    const auto period = (size_t) 960; // half the 40 ms grain at ratio 2

    const auto [plainLevel, plainRipple] = foldedRipple (shift (x, fancy::dsp::PitchShifter::Mode::plain), x, skip, period);
    const auto [level, ripple] = foldedRipple (shift (x, fancy::dsp::PitchShifter::Mode::correlated), x, skip, period);
    CAPTURE (plainLevel, plainRipple, level, ripple);
    CHECK (ripple < 0.5);
    CHECK (plainRipple > 2.5);
}

TEST_CASE ("Verb S3: the correlated crossfade neither combs nor wavers on tones", "[verb][p6r2]")
{
    // The model: ripple at most 0.14 dB, level within 0.01 dB, 110 Hz to 3 kHz.
    const auto hz = GENERATE (110.0, 220.0, 440.0, 1000.0, 3000.0);
    INFO (hz << " Hz");

    std::vector<double> x ((size_t) (4 * second));

    for (size_t i = 0; i < x.size(); ++i)
        x[i] = 0.3 * std::sin (2.0 * pi * hz * (double) i / rate);

    const auto [level, ripple] = foldedRipple (shift (x, fancy::dsp::PitchShifter::Mode::correlated), x, (size_t) (0.1 * rate), 960);
    CAPTURE (level, ripple);
    CHECK (ripple < 0.3);
    CHECK (std::abs (level) < 0.1);
}

TEST_CASE ("Verb S3: Shimmer in revisions 0 and 1 renders the same, to the bit", "[verb][p6r2]")
{
    const auto input = chord (3 * second);

    const auto shimmerRender = [&] (int revision)
    {
        const auto ir = decayingNoise (2.0, 1.5, 1);
        auto convolver = std::make_unique<verb::Convolver> (ir.data(), ir.data(), (int) ir.size(), Mode::zeroLatency, 8192);
        convolver->setLoopInfo (1.0, 1.5);

        VerbDsp dsp;
        dsp.prepare (rate, 0);
        dsp.offer (std::move (convolver));

        VerbDsp::Targets targets;
        targets.shimmer = 0.6;
        targets.shimmerRatio = 2.0;
        targets.dspRevision = revision;
        dsp.snapToTargets (targets);

        auto outLeft = input, outRight = input;

        for (int start = 0; start < (int) input.size(); start += 512)
        {
            float* channels[] { outLeft.data() + start, outRight.data() + start };
            dsp.process (channels, 2, std::min (512, (int) input.size() - start), true);
        }

        return outLeft;
    };

    const auto zero = shimmerRender (0), one = shimmerRender (1), two = shimmerRender (2);
    CHECK (zero == one);
    CHECK (zero != two);

    for (const auto value : two)
        REQUIRE (std::isfinite (value));
}

// S2: Freeze in long frames -----------------------------------------------------------------------

TEST_CASE ("Verb S2: a tone frozen in long frames is far smoother", "[verb][p6r2]")
{
    // The round-2 model over 20 seeds, on this length: 20-300 Hz fluctuation 0.9 to 4.6 % (median
    // 2.4) in 16384-point frames, 18.0 to 26.5 % in 4096-point ones.
    const auto measure = [] (bool longFrames)
    {
        verb::SpectralFreeze freeze;
        freeze.prepare (rate);
        freeze.setPairedCapture (true);

        for (int i = 0; i < 2 * second; ++i)
        {
            const auto value = 0.3 * std::sin (2.0 * pi * 440.0 * (double) i / rate);
            freeze.push (value, value);
        }

        if (longFrames)
        {
            freeze.beginCapture();
            REQUIRE (freeze.analyse (8));
            freeze.finishCapture();
        }
        else
        {
            freeze.capture();
        }

        std::vector<double> out ((size_t) 1 << 17);

        for (int i = 0; i < 4096; ++i)
        {
            double l = 0.0, r = 0.0;
            freeze.next (l, r);
        }

        for (auto& value : out)
        {
            double r = 0.0;
            freeze.next (value, r);
        }

        return fluctuation (out);
    };

    const auto shortFrames = measure (false), longFrames = measure (true);
    CAPTURE (shortFrames, longFrames);
    CHECK (longFrames < 6.0);
    CHECK (shortFrames > 15.0);
}

TEST_CASE ("Verb S2: Freeze captures the same spectrum at any block size, without allocating", "[verb][p6r2]")
{
    const auto input = chord (6 * second);
    const auto at = 8 * 8192; // a block start at every size

    auto reference = render (input, 2, 8192, at);
    const auto frozenFrom = (size_t) (at + second / 2), frozenTo = frozenFrom + (size_t) (4 * second);
    const auto expected = thirdOctaves (reference.left, frozenFrom, frozenTo);
    const auto strongest = *std::max_element (expected.begin(), expected.end());

    for (const auto blockSize : { 64, 128, 1024 })
    {
        INFO ("block " << blockSize);
        auto blocks = 0, allocations = 0;
        const auto out = render (input, 2, blockSize, at, &blocks, &allocations);
        const auto bands = thirdOctaves (out.left, frozenFrom, frozenTo);
        auto worst = 0.0;

        for (size_t b = 0; b < bands.size(); ++b)
            if (expected[b] > strongest - 20.0)
                worst = std::max (worst, std::abs (bands[b] - expected[b]));

        // One frame per 256 samples of each chunk, at least one: eight blocks of 64 or 128, two of 1024.
        CAPTURE (worst, blocks, allocations);
        CHECK (worst < 0.5);
        CHECK (blocks == (blockSize >= 1024 ? 2 : 8));
        CHECK (allocations == 0);
    }
}

TEST_CASE ("Verb S2: revision 2's Freeze holds the captured spectrum", "[verb][p6r2]")
{
    // Verb W3's test of revision 0, with its limits, against what revision 2 captures: its eight
    // long frames, 0.94 s. Against the last 0.25 s, as revision 0's test measures, each low third
    // octave holds one partial whose level wanders through a noise IR, so the two windows differ
    // by 5 to 12.7 dB over ten IRs in the model; against the frames, 0.7 to 1.6 dB.
    const auto input = chord (12 * second);
    const auto at = (int) (1.5 * rate) / 1024 * 1024;
    const auto out = render (input, 2, 512, at);

    const auto frozenFrom = (size_t) (at + second / 2), frozenTo = frozenFrom + (size_t) (10 * second);
    const auto frozen = thirdOctaves (out.left, frozenFrom, frozenTo);
    const auto captured = capturedThirdOctaves (out.left, (size_t) at);

    // Each set as a share of its own total.
    const auto normalised = [] (std::vector<double> bands)
    {
        auto total = 0.0;

        for (const auto band : bands)
            total += std::pow (10.0, band / 10.0);

        for (auto& band : bands)
            band -= 10.0 * std::log10 (total);

        return bands;
    };

    const auto a = normalised (frozen), b = normalised (captured);
    const auto strongest = *std::max_element (b.begin(), b.end());
    auto worst = 0.0;

    for (size_t i = 0; i < a.size(); ++i)
        if (b[i] > strongest - 20.0)
            worst = std::max (worst, std::abs (a[i] - b[i]));

    CAPTURE (worst);
    CHECK (worst < 4.0);

    for (const auto value : out.left)
        REQUIRE (std::isfinite (value));
}
