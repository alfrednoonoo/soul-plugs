// Phase 6 P6-CORE-1: the per-plugin DSP revision in the state (docs/research/phase6/core.md).
// Its check on all seventeen plugins is in HostTests.cpp.

#include <catch2/catch_test_macros.hpp>

#include <fancy/plugin/FancyProcessor.h>

#include "../tools/bench/src/Revision.h"

#include <cmath>
#include <cstring>
#include <vector>

namespace
{
// A plugin whose newest engine is revision 3. Revision 0 passes the input through; any later
// one halves it, as an engine change would alter a saved project's sound.
class RevisionProcessor final : public fancy::FancyProcessor
{
public:
    RevisionProcessor()
        : FancyProcessor ("Revision Test", "RevisionTest",
                          BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                           .withOutput ("Output", juce::AudioChannelSet::stereo(), true),
                          createLayout(), {}, 3)
    {
    }

    static Layout createLayout()
    {
        Layout layout;
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "bypass", 1 }, "Bypass", false));
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "output", 1 }, "Output",
                                                                 juce::NormalisableRange<float> (-24.0f, 24.0f), 0.0f));
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "amount", 1 }, "Amount",
                                                                 juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f));
        return layout;
    }

    void prepareAudio (double, int) override {}
    void releaseResources() override {}
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }

    void processAudio (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        if (getDspRevision() > 0)
            buffer.applyGain (0.5f);
    }

    void stateApplied() override { revisionInStateApplied = getDspRevision(); }

    int revisionInStateApplied = -1;
};

juce::MemoryBlock save (fancy::FancyProcessor& processor)
{
    juce::MemoryBlock state;
    processor.getStateInformation (state);
    return state;
}

std::unique_ptr<juce::XmlElement> xmlOf (const juce::MemoryBlock& state)
{
    return juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
}

void load (fancy::FancyProcessor& processor, const juce::XmlElement& xml)
{
    juce::MemoryBlock state;
    juce::AudioProcessor::copyXmlToBinary (xml, state);
    processor.setStateInformation (state.getData(), (int) state.getSize());
}

// A state as v1.7.4 saved it: no revision, stateVersion 4.
std::unique_ptr<juce::XmlElement> v174State (fancy::FancyProcessor& processor)
{
    auto xml = xmlOf (save (processor));
    xml->removeAttribute (fancy::FancyProcessor::dspRevisionProperty);
    xml->setAttribute ("stateVersion", 4);
    return xml;
}

std::vector<float> render (fancy::FancyProcessor& processor)
{
    processor.prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer midi;
    std::vector<float> output;

    for (int block = 0; block < 4; ++block)
    {
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < 256; ++i)
                buffer.setSample (channel, i, 0.25f * std::sin (0.01f * (float) (block * 256 + i) + (float) channel));

        processor.processBlock (buffer, midi);

        for (int i = 0; i < 256; ++i)
            output.push_back (buffer.getSample (0, i));
    }

    processor.releaseResources();
    return output;
}
} // namespace

TEST_CASE ("DSP revision: a new instance runs and saves the newest", "[state][revision]")
{
    RevisionProcessor fresh;
    CHECK (fresh.getLatestDspRevision() == 3);
    CHECK (fresh.getDspRevision() == 3);

    const auto xml = xmlOf (save (fresh));
    REQUIRE (xml != nullptr);
    CHECK (xml->getIntAttribute (fancy::FancyProcessor::dspRevisionProperty, -1) == 3);
    CHECK (xml->getIntAttribute ("stateVersion") == fancy::FancyProcessor::stateVersion);

    // The revision isn't a setting: the value tree, which presets and A/B copy, has none.
    CHECK_FALSE (fresh.getApvts().copyState().hasProperty (fancy::FancyProcessor::dspRevisionProperty));
}

TEST_CASE ("DSP revision: a v1.7.4 state loads with revision 0 and keeps its sound", "[state][revision][compat]")
{
    RevisionProcessor saved;
    saved.getApvts().getParameter ("amount")->setValueNotifyingHost (0.8f);
    const auto old = v174State (saved);

    RevisionProcessor loaded;
    load (loaded, *old);
    CHECK (loaded.getDspRevision() == 0);
    CHECK (loaded.revisionInStateApplied == 0);
    CHECK (std::abs (loaded.getApvts().getParameter ("amount")->getValue() - saved.getApvts().getParameter ("amount")->getValue()) < 1.0e-6f);

    // Revision 0 is the old engine, sample for sample; a new instance is not.
    RevisionProcessor fresh;
    const auto oldSound = render (loaded);
    const auto newSound = render (fresh);
    CHECK (oldSound != newSound);

    for (size_t i = 0; i < oldSound.size(); ++i)
        CHECK (oldSound[i] == 0.25f * std::sin (0.01f * (float) i));

    // Saved again, the project stays at revision 0, so it never moves to the new engine.
    const auto resaved = xmlOf (save (loaded));
    CHECK (resaved->getIntAttribute (fancy::FancyProcessor::dspRevisionProperty, -1) == 0);

    RevisionProcessor reloaded;
    load (reloaded, *resaved);
    CHECK (reloaded.getDspRevision() == 0);
    CHECK (render (reloaded) == oldSound);
}

TEST_CASE ("DSP revision: saved revisions round-trip; odd values land inside the range", "[state][revision]")
{
    RevisionProcessor source;
    auto xml = xmlOf (save (source));

    const struct { const char* text; int expected; } cases[] {
        { "0", 0 }, { "1", 1 }, { "2", 2 }, { "3", 3 },
        { "7", 3 },      // saved by a newer build: the newest engine this one has
        { "-2", 0 }, { "abc", 0 }, { "", 0 }, { "2.7", 2 }, { "1e300", 3 },
    };

    for (const auto& c : cases)
    {
        INFO (c.text);
        xml->setAttribute (fancy::FancyProcessor::dspRevisionProperty, c.text);

        RevisionProcessor loaded;
        load (loaded, *xml);
        CHECK (loaded.getDspRevision() == c.expected);
        CHECK (xmlOf (save (loaded))->getIntAttribute (fancy::FancyProcessor::dspRevisionProperty, -1) == c.expected);
    }
}

TEST_CASE ("DSP revision: only the host's state changes it", "[state][revision]")
{
    RevisionProcessor processor;
    auto xml = xmlOf (save (processor));
    xml->setAttribute (fancy::FancyProcessor::dspRevisionProperty, 1);
    load (processor, *xml);
    REQUIRE (processor.getDspRevision() == 1);

    // A preset or undo step goes through applyState: a revision in it is ignored and dropped.
    auto preset = processor.getApvts().copyState();
    preset.setProperty (fancy::FancyProcessor::dspRevisionProperty, 3, nullptr);
    preset.setProperty ("stateVersion", fancy::FancyProcessor::stateVersion, nullptr);
    REQUIRE (processor.applyState (preset));
    CHECK (processor.getDspRevision() == 1);
    CHECK_FALSE (processor.getApvts().state.hasProperty (fancy::FancyProcessor::dspRevisionProperty));

    // A/B and undo.
    auto& workflow = processor.getWorkflow();
    workflow.rebase();
    workflow.switchSlot();
    workflow.switchSlot();
    workflow.undo();
    CHECK (processor.getDspRevision() == 1);

    // A damaged state, another plugin's state or a truncated one changes nothing.
    const auto good = save (processor);
    processor.setStateInformation (good.getData(), (int) good.getSize() / 2);
    CHECK (processor.getDspRevision() == 1);

    juce::XmlElement other ("SomethingElse");
    other.setAttribute (fancy::FancyProcessor::dspRevisionProperty, 3);
    load (processor, other);
    CHECK (processor.getDspRevision() == 1);

    const char junk[] = "not a state";
    processor.setStateInformation (junk, (int) sizeof (junk));
    CHECK (processor.getDspRevision() == 1);

    // The project saved after all of that still says 1.
    CHECK (xmlOf (save (processor))->getIntAttribute (fancy::FancyProcessor::dspRevisionProperty, -1) == 1);
}

// Phase 6, P6-BENCH-1 (docs/phase6.md, section 5): FancyBench's A/B mode gets the old engine by
// taking the revision out of a plugin's state, as it sits inside a VST3 component state (our
// state, then JUCE's private-data trailer), and loading it back.
TEST_CASE ("DSP revision: FancyBench's rewrite of a component state loads as revision 0", "[state][revision][bench]")
{
    RevisionProcessor fresh;
    fresh.getApvts().getParameter ("amount")->setValueNotifyingHost (0.8f);
    const auto state = save (fresh);

    // The trailer the VST3 wrapper appends (juce_audio_plugin_client_VST3.cpp, getStateInformation).
    juce::MemoryOutputStream trailer;
    trailer.writeInt64 (0);
    juce::ValueTree privateData ("JUCEPrivateData");
    privateData.setProperty ("Bypass", false, nullptr);
    privateData.writeToStream (trailer);
    trailer.writeInt64 ((juce::int64) trailer.getDataSize() - (juce::int64) sizeof (juce::int64));
    trailer << "JUCEPrivateData";

    juce::MemoryBlock component (state);
    component.append (trailer.getData(), trailer.getDataSize());
    CHECK (bench::dspRevisionOf (component) == 3);

    juce::MemoryBlock rewritten;
    REQUIRE (bench::withoutDspRevision (component, rewritten).wasOk());
    CHECK (bench::dspRevisionOf (rewritten) == 0);

    // The trailer is still at the end, unchanged.
    REQUIRE (rewritten.getSize() > trailer.getDataSize());
    const auto ourSize = rewritten.getSize() - trailer.getDataSize();
    CHECK (std::memcmp (static_cast<const char*> (rewritten.getData()) + ourSize, trailer.getData(), trailer.getDataSize()) == 0);

    // Our part loads as a v1.7.4 project would: revision 0, settings intact.
    RevisionProcessor loaded;
    loaded.setStateInformation (rewritten.getData(), (int) ourSize);
    CHECK (loaded.getDspRevision() == 0);
    CHECK (std::abs (loaded.getApvts().getParameter ("amount")->getValue() - 0.8f) < 1.0e-6f);

    // Something that isn't a Soul plugin's state is refused, and nothing is written.
    juce::MemoryBlock foreign ("not a state", 11), untouched;
    CHECK (bench::withoutDspRevision (foreign, untouched).failed());
    CHECK (bench::dspRevisionOf (foreign) == -1);
}

// The same rewrite to a revision between 0 and the newest (the A/B's "old" option, Phase 6 step 4):
// the attribute is written, the trailer kept, and the state loads as that revision.
TEST_CASE ("DSP revision: FancyBench's rewrite to an older revision loads as that revision", "[state][revision][bench]")
{
    RevisionProcessor fresh;
    fresh.getApvts().getParameter ("amount")->setValueNotifyingHost (0.3f);
    const auto state = save (fresh);

    juce::MemoryBlock component (state);
    const char trailer[] = "trailer bytes";
    component.append (trailer, sizeof (trailer));

    for (const auto revision : { 1, 2 })
    {
        juce::MemoryBlock rewritten;
        REQUIRE (bench::withDspRevision (component, revision, rewritten).wasOk());
        CHECK (bench::dspRevisionOf (rewritten) == revision);

        const auto ourSize = rewritten.getSize() - sizeof (trailer);
        CHECK (std::memcmp (static_cast<const char*> (rewritten.getData()) + ourSize, trailer, sizeof (trailer)) == 0);

        RevisionProcessor loaded;
        loaded.setStateInformation (rewritten.getData(), (int) ourSize);
        CHECK (loaded.getDspRevision() == revision);
        CHECK (std::abs (loaded.getApvts().getParameter ("amount")->getValue() - 0.3f) < 1.0e-6f);
    }

    juce::MemoryBlock zero;
    REQUIRE (bench::withDspRevision (component, 0, zero).wasOk());
    CHECK (bench::dspRevisionOf (zero) == 0);
}
