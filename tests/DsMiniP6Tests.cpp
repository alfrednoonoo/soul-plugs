// Phase 6 for Soul DS-Mini (docs/research/phase6/ds-mini.md, section 6): P6-DSMINI-1, the engine's
// revision followed through the processor, and P6-DS-4's guard in Auto Amount. The engine's own
// bit-exact tests are in tests/DsP6Tests.cpp; "each profile sounds exactly like Fancy DS" in
// tests/DsMiniTests.cpp runs both plugins at their newest revision.
#include "DeEsserSignals.h"
#include "DsMiniProcessor.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace deesser_test;

namespace
{
Stereo render (fancy::FancyProcessor& processor, const Stereo& input, int blockSize = 256)
{
    processor.setNonRealtime (true);
    processor.prepareToPlay (rate, blockSize);

    juce::AudioBuffer<float> buffer (2, blockSize);
    juce::MidiBuffer midi;
    auto output = input;

    for (int start = 0; start < input.size(); start += blockSize)
    {
        const auto count = std::min (blockSize, input.size() - start);
        buffer.setSize (2, count, false, false, true);
        buffer.copyFrom (0, 0, input.left.data() + start, count);
        buffer.copyFrom (1, 0, input.right.data() + start, count);

        processor.processBlock (buffer, midi);
        midi.clear();

        std::copy (buffer.getReadPointer (0), buffer.getReadPointer (0) + count, output.left.data() + start);
        std::copy (buffer.getReadPointer (1), buffer.getReadPointer (1) + count, output.right.data() + start);
    }

    processor.releaseResources();
    return output;
}

// The processor as a project saved before Phase 6 loads it: no revision in its state, so revision 0.
void loadAsV174 (fancy::FancyProcessor& processor)
{
    juce::MemoryBlock state;
    processor.getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    REQUIRE (xml != nullptr);
    xml->removeAttribute (fancy::FancyProcessor::dspRevisionProperty);
    xml->setAttribute ("stateVersion", 4);

    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary (*xml, old);
    processor.setStateInformation (old.getData(), (int) old.getSize());
}

// The processor as a project saved at `revision` loads it (Phase 6 round 2: the tests of
// revisions 1 and 2 behaviour pin it, since a new instance runs revision 3).
void loadAtRevision (fancy::FancyProcessor& processor, int revision)
{
    juce::MemoryBlock state;
    processor.getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    REQUIRE (xml != nullptr);
    xml->setAttribute (fancy::FancyProcessor::dspRevisionProperty, revision);

    juce::MemoryBlock saved;
    juce::AudioProcessor::copyXmlToBinary (*xml, saved);
    processor.setStateInformation (saved.getData(), (int) saved.getSize());
    REQUIRE (processor.getDspRevision() == revision);
}

void setUp (DsMiniProcessor& mini, bool autoAmount)
{
    mini.setParameter ("profile", 0.0f);
    mini.setParameter ("amount", 6.0f);
    mini.setParameter ("autoAmount", autoAmount ? 1.0f : 0.0f);
}

// A voice whose bursts grow 9 dB louder half-way, so Auto Amount moves the working Amount.
Stereo changingVoice()
{
    const Voice soft (-18.0, -9.0, 6.0), harsh (-18.0, 0.0, 6.0);
    auto s = soft.audio;
    const auto half = s.size() / 2;

    for (int i = half; i < s.size(); ++i)
        s.left[(size_t) i] = s.right[(size_t) i] = harsh.audio.left[(size_t) i];

    return s;
}
} // namespace

TEST_CASE ("DS-Mini P6: a new instance runs DS's newest engine, a v1.7.4 project the old one", "[dsmini][p6]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    DsMiniProcessor fresh, old;
    CHECK (fresh.getDspRevision() == fancy::dsp::DeEsser::latestDspRevision);

    loadAsV174 (old);
    CHECK (old.getDspRevision() == 0);
}

TEST_CASE ("DS-Mini P6: with the Amount still, revision 2 sounds exactly like revision 0", "[dsmini][p6]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const Voice voice (-18.0, -6.0, 2.0);

    DsMiniProcessor fresh, old;
    setUp (fresh, false);
    setUp (old, false);
    loadAtRevision (fresh, 2);
    loadAsV174 (old);

    const auto a = render (fresh, voice.audio), b = render (old, voice.audio);
    CHECK (a.left == b.left);
    CHECK (a.right == b.right);
}

TEST_CASE ("DS-Mini P6-DS-11: Auto Amount's ride is smoothed at revision 1 and cuts as deep", "[dsmini][p6]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto input = changingVoice();

    DsMiniProcessor fresh, old;
    setUp (fresh, true);
    setUp (old, true);
    loadAtRevision (fresh, 2);   // revision 3 maps Amount anew (DSMINI-S1)
    loadAsV174 (old);

    const auto a = render (fresh, input), b = render (old, input);
    CHECK (a.left != b.left);

    // Over the louder half's bursts the two cut alike: the smoothing only rounds the steps.
    const Voice harsh (-18.0, 0.0, 6.0);
    std::vector<Segment> late;

    for (const auto& burst : harsh.bursts)
        if (burst.start > input.size() / 2 + (int) rate)
            late.push_back (burst);

    REQUIRE (! late.empty());
    const auto newCut = changeDb (input, a, late), oldCut = changeDb (input, b, late);
    INFO ("bursts: revision 1 " << newCut << " dB, revision 0 " << oldCut << " dB");
    CHECK (std::abs (newCut - oldCut) < 0.3);
    CHECK (newCut < -3.0);
}

TEST_CASE ("DS-Mini P6-DS-4: a NaN in the input counts as silence, Auto Amount too", "[dsmini][p6]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const Voice voice (-18.0, -6.0, 2.0);

    auto clean = voice.audio;
    auto poisoned = clean;

    for (const auto i : { 2000, 40000 })
    {
        clean.left[(size_t) i] = clean.right[(size_t) i] = 0.0f;
        poisoned.left[(size_t) i] = std::numeric_limits<float>::quiet_NaN();
        poisoned.right[(size_t) i] = std::numeric_limits<float>::infinity();
    }

    DsMiniProcessor a, b;
    setUp (a, true);
    setUp (b, true);

    const auto expected = render (a, clean), got = render (b, poisoned);
    CHECK (got.left == expected.left);
    CHECK (got.right == expected.right);

    for (const auto x : got.left)
        REQUIRE (std::isfinite (x));
}
