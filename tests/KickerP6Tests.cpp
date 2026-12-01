// Phase 6 for Soul Kicker (docs/research/phase6/kicker.md, section 6): P6-KICKER-2 (a NaN or
// infinite sample on the main input or Duck's key reads as silence) and P6-KICKER-4's Duck half
// (no log10 where the wanted duck is clamped), bit-exact for finite input.
// LegacyKickerDuckerV174 is KickerDucker as released in v1.7.4.

#include "KickerDsp.h"
#include "KickerDucker.h"
#include "KickerProcessor.h"
#include "LegacyKickerDuckerV174.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double rate = 48000.0;
constexpr double pi = std::numbers::pi;

void set (KickerProcessor& processor, const char* id, float value)
{
    auto& parameter = *processor.getApvts().getParameter (id);
    parameter.setValueNotifyingHost (parameter.convertTo0to1 (value));
}

// Main input (stereo, the same in both channels) and a sidechain (stereo, the same in both),
// through the processor in 256-sample blocks. Returns the left output.
std::vector<float> render (KickerProcessor& processor, const std::vector<float>& input, const std::vector<float>& key)
{
    constexpr int block = 256;

    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (juce::AudioChannelSet::stereo());
    layout.inputBuses.add (juce::AudioChannelSet::stereo());
    layout.outputBuses.add (juce::AudioChannelSet::stereo());
    REQUIRE (processor.setBusesLayout (layout));

    processor.setRateAndBufferSizeDetails (rate, block);
    processor.prepareToPlay (rate, block);

    const auto channels = juce::jmax (processor.getTotalNumInputChannels(), processor.getTotalNumOutputChannels());
    juce::AudioBuffer<float> buffer (channels, block);
    juce::MidiBuffer midi;
    std::vector<float> output;

    for (int start = 0; start < (int) input.size(); start += block)
    {
        const auto count = juce::jmin (block, (int) input.size() - start);
        buffer.setSize (channels, count, false, false, true);
        buffer.clear();

        for (int i = 0; i < count; ++i)
        {
            buffer.setSample (0, i, input[(size_t) (start + i)]);
            buffer.setSample (1, i, input[(size_t) (start + i)]);
            buffer.setSample (2, i, key[(size_t) (start + i)]);
            buffer.setSample (3, i, key[(size_t) (start + i)]);
        }

        midi.clear();
        processor.processBlock (buffer, midi);

        for (int i = 0; i < count; ++i)
            output.push_back (buffer.getSample (0, i));
    }

    processor.releaseResources();
    return output;
}

// A kick every half second, a body falling from 150 to 50 Hz.
std::vector<float> kicks (int numSamples, double level)
{
    std::vector<float> signal ((size_t) numSamples);
    auto phase = 0.0;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto t = std::fmod ((double) i / rate, 0.5);
        phase += 2.0 * pi * (50.0 + 100.0 * std::exp (-t / 0.02)) / rate;
        signal[(size_t) i] = (float) (level * std::exp (-t / 0.2) * std::sin (phase));
    }

    return signal;
}
} // namespace

TEST_CASE ("Kicker P6-KICKER-4: Duck's gains are v1.7.4's, to the bit", "[kicker][p6]")
{
    const auto depth = GENERATE (0.0, 6.0, 24.0);
    const auto releaseMs = GENERATE (20.0, 400.0);
    INFO ("depth " << depth << ", release " << releaseMs);

    KickerDucker now;
    LegacyKickerDuckerV174 old;

    now.prepare (rate);
    now.setDepth (depth);
    now.setRelease (releaseMs);

    old.prepare (rate);
    old.setDepth (depth);
    old.setRelease (releaseMs);

    // Bursts at levels from -60 to +6 dBFS, the edges -24 and -12 dBFS exactly included, with
    // silences between, so the peak falls through every region.
    std::mt19937 random (5);
    std::uniform_real_distribution<double> levels (-60.0, 6.0);
    std::vector<float> key;

    for (int burst = 0; burst < 120; ++burst)
    {
        const auto db = burst % 10 == 3 ? -24.0 : (burst % 10 == 7 ? -12.0 : levels (random));
        const auto amplitude = std::pow (10.0, db / 20.0);
        const auto length = 200 + (burst * 37) % 900;

        for (int i = 0; i < length; ++i)
            key.push_back ((float) (amplitude * std::sin (2.0 * pi * 60.0 * i / rate)));

        for (int i = 0; i < (burst * 53) % 1500; ++i)
            key.push_back (0.0f);
    }

    std::vector<float> gainNow (key.size()), gainOld (key.size());

    for (size_t start = 0; start < key.size(); start += 333)
    {
        const auto count = (int) std::min<size_t> (333, key.size() - start);
        now.process (key.data() + start, gainNow.data() + start, count);
        old.process (key.data() + start, gainOld.data() + start, count);
    }

    REQUIRE (gainNow == gainOld);
    CHECK (now.getEnvelopeDb() == old.getEnvelopeDb());
}

TEST_CASE ("Kicker P6-KICKER-2: a NaN or infinity on the key ducks as silence would", "[kicker][p6]")
{
    KickerDucker withBad, withZero;

    for (auto* d : { &withBad, &withZero })
    {
        d->prepare (rate);
        d->setDepth (12.0);
    }

    std::vector<float> key ((size_t) rate, 0.0f);

    for (size_t i = 0; i < key.size(); ++i)
        key[i] = (float) (0.5 * std::sin (2.0 * pi * 50.0 * (double) i / rate) * ((i / 6000) % 2 == 0 ? 1.0 : 0.01));

    auto bad = key, zero = key;
    bad[100] = std::numeric_limits<float>::quiet_NaN();
    bad[7000] = std::numeric_limits<float>::infinity();
    bad[7001] = -std::numeric_limits<float>::infinity();
    zero[100] = zero[7000] = zero[7001] = 0.0f;

    std::vector<float> a (key.size()), b (key.size());
    withBad.process (bad.data(), a.data(), (int) key.size());
    withZero.process (zero.data(), b.data(), (int) key.size());

    REQUIRE (a == b);
    CHECK (std::isfinite (withBad.getEnvelopeDb()));
}

TEST_CASE ("Kicker P6-KICKER-2: a NaN or infinity on the main input renders as a zero would", "[kicker][p6]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    // Boost; Sub mode with Duck from the sidechain and the clip oversampled (its dry path keeps a
    // delayed copy of the input).
    const auto sub = GENERATE (false, true);
    INFO ("sub " << sub);

    const auto numSamples = (int) (1.5 * rate);
    const auto input = kicks (numSamples, 0.7);
    const auto key = kicks (numSamples, 0.5);

    auto bad = input, zero = input;

    for (const auto i : { 1000, 30000, 30001 })
    {
        bad[(size_t) i] = i == 1000 ? std::numeric_limits<float>::quiet_NaN() : (i == 30000 ? std::numeric_limits<float>::infinity() : -std::numeric_limits<float>::infinity());
        zero[(size_t) i] = 0.0f;
    }

    const auto renderWith = [&] (const std::vector<float>& signal)
    {
        KickerProcessor processor;

        if (sub)
        {
            set (processor, "mode", 1.0f);
            set (processor, "duck", 12.0f);
            set (processor, "softClip", 1.0f);
            set (processor, "clipOs", 2.0f);
        }

        return render (processor, signal, key);
    };

    const auto a = renderWith (bad);
    const auto b = renderWith (zero);

    for (const auto sample : a)
        REQUIRE (std::isfinite (sample));

    REQUIRE (a == b);
}
