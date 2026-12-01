// Phase 6 for Soul Harmony (docs/research/phase6/harmony.md, section 6): P6-HARMONY-5 (MIDI in a
// block with no samples, or past its end, is applied, not dropped), the grain-read half of
// P6-HARMONY-2 (bit-exact: the existing render tests cover it), and revision 1's P6-HARMONY-4 (a
// reconfiguration's fade leaves a bypassed signal alone). P6-HARMONY-2's H1 (the hop found without
// a division per sample) is checked against LegacyHarmonyV174Dsp, the engine as released in v1.7.4.

#include "HarmonyDsp.h"
#include "HarmonyProcessor.h"
#include "LegacyHarmonyV174Dsp.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double rate = 48000.0;
constexpr double pi = std::numbers::pi;

std::vector<float> sung (int numSamples)
{
    std::vector<float> x ((size_t) numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto t = (double) i / rate;
        x[(size_t) i] = (float) (0.3 * std::sin (2.0 * pi * 220.0 * t) + 0.15 * std::sin (2.0 * pi * 440.0 * t) + 0.08 * std::sin (2.0 * pi * 660.0 * t));
    }

    return x;
}

HarmonyDsp::Targets midiVoice()
{
    HarmonyDsp::Targets t;
    t.mode = HarmonyDsp::midiMode;
    t.midiChannel = 1;
    t.on = { true, false, false };
    return t;
}

LegacyHarmonyV174Dsp::Targets toLegacy (const HarmonyDsp::Targets& n)
{
    LegacyHarmonyV174Dsp::Targets o;
    o.mode = n.mode; o.key = n.key; o.scale = n.scale; o.on = n.on; o.steps = n.steps; o.semis = n.semis;
    o.octaves = n.octaves; o.levels = n.levels; o.pans = n.pans; o.formant = n.formant; o.humanize = n.humanize;
    o.glideMs = n.glideMs; o.vibrato = n.vibrato; o.sensitivity = n.sensitivity; o.breaths = n.breaths;
    o.lowCutOn = n.lowCutOn; o.highCutOn = n.highCutOn; o.lowCutHz = n.lowCutHz; o.highCutHz = n.highCutHz;
    o.keepFormants = n.keepFormants; o.snapLead = n.snapLead; o.range = n.range; o.stereoInput = n.stereoInput;
    o.midiChannel = n.midiChannel; o.highQuality = n.highQuality; o.lagMs = n.lagMs; o.vibRateHz = n.vibRateHz;
    o.wetGain = n.wetGain; o.dryGain = n.dryGain; o.outputGain = n.outputGain; o.listen = n.listen; o.bypass = n.bypass;
    return o;
}

// A voice that glides between notes, with a gap of silence, so frames turn voiced and unvoiced.
std::vector<float> phrase (int numSamples, double sampleRate)
{
    std::vector<float> x ((size_t) numSamples);
    auto phase = 0.0;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto t = (double) i / sampleRate;
        const auto hz = 196.0 * std::pow (2.0, std::floor (t * 3.0) * 2.0 / 12.0) * (1.0 + 0.004 * std::sin (2.0 * pi * 5.0 * t));
        phase += 2.0 * pi * hz / sampleRate;
        const auto gap = std::fmod (t, 1.1) > 0.95;
        x[(size_t) i] = gap ? 0.0f : (float) (0.3 * std::sin (phase) + 0.12 * std::sin (2.0 * phase) + 0.06 * std::sin (3.0 * phase));
    }

    return x;
}

// Random blocks; the Range, Mode and Quality change part-way (each a reconfiguration, so the
// latency, and with it the output's time, jumps); MIDI notes in MIDI mode.
template <typename Dsp, typename Targets, typename Convert>
std::vector<float> renderCase (int variant, double sampleRate, Convert&& convert)
{
    const auto numSamples = (int) (2.4 * sampleRate);
    const auto input = phrase (numSamples, sampleRate);

    HarmonyDsp::Targets t;
    t.mode = variant == 1 ? HarmonyDsp::midiMode : HarmonyDsp::scaleMode;
    t.highQuality = variant == 2;
    t.vibrato = 0.3;
    t.snapLead = variant == 2;

    Dsp dsp;
    dsp.setTargets (convert (t));
    dsp.prepare (sampleRate);

    auto left = input, right = input;
    std::mt19937 random ((unsigned) variant + 3);
    std::uniform_int_distribution<int> sizes (1, 700);

    for (int start = 0; start < numSamples;)
    {
        const auto count = std::min (sizes (random), numSamples - start);

        if (start >= numSamples / 3 && start < numSamples / 3 + count)
            t.range = variant == 0 ? HarmonyDsp::lowRange : HarmonyDsp::highRange;

        if (start >= 2 * numSamples / 3 && start < 2 * numSamples / 3 + count)
            t.highQuality = ! t.highQuality;

        dsp.setTargets (convert (t));

        juce::MidiBuffer midi;

        if (variant == 1)
        {
            const auto every = (int) (0.4 * sampleRate);

            for (int i = 0; i < count; ++i)
            {
                const auto at = start + i;

                if (at % every == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 60 + (at / every) % 7, (juce::uint8) 100), i);

                if (at % every == every / 2)
                    midi.addEvent (juce::MidiMessage::noteOff (1, 60 + (at / every) % 7), i);
            }
        }

        float* channels[] { left.data() + start, right.data() + start };
        dsp.process (channels, 2, count, midi);
        start += count;
    }

    left.insert (left.end(), right.begin(), right.end());
    return left;
}

// The expression H1 replaces.
long long roundHalfEvenOf (double value)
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
} // namespace

TEST_CASE ("Harmony P6-HARMONY-2 (H1): the hop counter gives roundHalfEven (sample / hop)", "[harmony][p6]")
{
    std::mt19937 random (7);

    for (const auto hop : { 1, 2, 3, 240, 241, 256, 441, 480, 960, 1920 })
    {
        HarmonyDsp::NearestHop counter;
        long long sample = 0;

        for (int i = 0; i < 200000; ++i)
        {
            // Mostly a step of one; sometimes the same sample again, or a jump either way.
            const auto pick = random() % 100;

            if (pick < 3)
                sample = (long long) (random() % 5000000);
            else if (pick >= 6)
                sample += 1;

            INFO ("hop " << hop << ", sample " << sample);
            REQUIRE (counter.at (sample, hop) == roundHalfEvenOf ((double) sample / (double) hop));
        }

        // Far along: a day at 384 kHz.
        for (const auto far : { 33177600000LL, 33177600000LL + hop / 2, 33177600000LL + hop / 2 + 1 })
            REQUIRE (counter.at (far, hop) == roundHalfEvenOf ((double) far / (double) hop));
    }
}

TEST_CASE ("Harmony P6: renders as v1.7.4, to the bit (H1's hop counter, H2's grain reads)", "[harmony][p6]")
{
    const auto variant = GENERATE (0, 1, 2);
    const auto sampleRate = GENERATE (44100.0, 48000.0, 96000.0);
    INFO ("variant " << variant << ", rate " << sampleRate);

    const auto now = renderCase<HarmonyDsp, HarmonyDsp::Targets> (variant, sampleRate, [] (const HarmonyDsp::Targets& t) { return t; });
    const auto old = renderCase<LegacyHarmonyV174Dsp, LegacyHarmonyV174Dsp::Targets> (variant, sampleRate, toLegacy);

    REQUIRE (now == old);

    auto peak = 0.0f;

    for (const auto x : now)
        peak = std::max (peak, std::abs (x));

    CHECK (peak > 0.05f);
}

TEST_CASE ("Harmony P6-HARMONY-5: a note-on in a block with no samples sounds as at the next block's start", "[harmony][p6]")
{
    const auto input = sung ((int) (0.8 * rate));
    const auto noteOn = juce::MidiMessage::noteOn (1, 69, (juce::uint8) 100);

    const auto run = [&] (bool emptyBlockFirst)
    {
        HarmonyDsp dsp;
        dsp.setTargets (midiVoice());
        dsp.prepare (rate);

        auto left = input, right = input;

        if (emptyBlockFirst)
        {
            juce::MidiBuffer midi;
            midi.addEvent (noteOn, 0);
            float* none[] { left.data(), right.data() };
            dsp.process (none, 2, 0, midi);
        }

        for (int start = 0; start < (int) input.size(); start += 512)
        {
            juce::MidiBuffer midi;

            if (! emptyBlockFirst && start == 0)
                midi.addEvent (noteOn, 0);

            float* channels[] { left.data() + start, right.data() + start };
            dsp.process (channels, 2, std::min (512, (int) input.size() - start), midi);
        }

        return left;
    };

    const auto withEmpty = run (true);
    const auto atStart = run (false);

    REQUIRE (withEmpty == atStart);
}

TEST_CASE ("Harmony P6-HARMONY-5: a note-off timed past the block's end still ends the note", "[harmony][p6]")
{
    const auto input = sung ((int) (1.0 * rate));

    const auto run = [&] (bool late)
    {
        HarmonyDsp dsp;
        dsp.setTargets (midiVoice());
        dsp.prepare (rate);

        auto left = input, right = input;

        for (int start = 0, block = 0; start < (int) input.size(); start += 512, ++block)
        {
            juce::MidiBuffer midi;

            if (block == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 69, (juce::uint8) 100), 0);

            // The note-off at sample 600 of a 512-sample block (late), or at the next block's
            // first sample: the same moment, as the fix applies it.
            if (block == 40 && late)
                midi.addEvent (juce::MidiMessage::noteOff (1, 69), 600);

            if (block == 41 && ! late)
                midi.addEvent (juce::MidiMessage::noteOff (1, 69), 0);

            float* channels[] { left.data() + start, right.data() + start };
            dsp.process (channels, 2, std::min (512, (int) input.size() - start), midi);
        }

        return left;
    };

    REQUIRE (run (true) == run (false));
}

TEST_CASE ("Harmony P6-HARMONY-4: at revision 1, a Range change fades only the processed signal", "[harmony][p6]")
{
    const auto bypassed = GENERATE (false, true);
    INFO ("bypassed " << bypassed);

    const auto input = sung ((int) (1.0 * rate));
    const auto change = (int) (0.5 * rate);

    const auto run = [&] (int revision)
    {
        HarmonyDsp::Targets t;
        t.bypass = bypassed;
        t.dspRevision = revision;

        HarmonyDsp dsp;
        dsp.setTargets (t);
        dsp.prepare (rate);

        auto left = input, right = input;

        for (int start = 0; start < (int) input.size(); start += 256)
        {
            if (start >= change)
                t.range = HarmonyDsp::highRange;

            dsp.setTargets (t);
            juce::MidiBuffer midi;
            float* channels[] { left.data() + start, right.data() + start };
            dsp.process (channels, 2, std::min (256, (int) input.size() - start), midi);
        }

        return left;
    };

    const auto old = run (0);
    const auto now = run (HarmonyDsp::latestDspRevision);

    if (! bypassed)
    {
        // Not bypassed, the fade is where it was: the same to the bit.
        REQUIRE (now == old);
        return;
    }

    // Bypassed: the quietest 5 ms after the change is no quieter at revision 1.
    const auto quietest = [&] (const std::vector<float>& y)
    {
        auto lowest = 1.0e9;
        const auto window = (int) (0.005 * rate);

        for (int from = change; from + window < change + (int) (0.1 * rate); from += window / 2)
        {
            auto peak = 0.0;

            for (int i = from; i < from + window; ++i)
                peak = std::max (peak, std::abs ((double) y[(size_t) i]));

            lowest = std::min (lowest, peak);
        }

        return lowest;
    };

    const auto quietOld = quietest (old), quietNow = quietest (now);
    CAPTURE (quietOld, quietNow);
    CHECK (quietNow >= quietOld);
}

TEST_CASE ("Harmony P6-HARMONY-6: the tail covers the voices' longest lag", "[harmony][p6]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    HarmonyProcessor processor;
    CHECK (std::abs (processor.getTailLengthSeconds() - 0.07) < 1.0e-9);
}
