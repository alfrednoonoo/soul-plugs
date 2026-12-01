// Phase 6 for Soul Harmony (docs/research/phase6/harmony.md, section 6): P6-HARMONY-5 (MIDI in a
// block with no samples, or past its end, is applied, not dropped), the grain-read half of
// P6-HARMONY-2 (bit-exact: the existing render tests cover it), and revision 1's P6-HARMONY-4 (a
// reconfiguration's fade leaves a bypassed signal alone).

#include "HarmonyDsp.h"
#include "HarmonyProcessor.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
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
} // namespace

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
