#pragma once

// Phase 6, P6-BENCH-1 (docs/phase6.md, section 5): the old engine of a Soul plugin, by its saved
// state. A Soul plugin writes its DSP revision as the `dspRevision` attribute of its own state
// (fancy::FancyProcessor, P6-CORE-1); a state without it loads as revision 0, the v1.7.4 engine,
// as a project saved before Phase 6 does. Header only, so the Catch2 tests can check it.

#include <juce_audio_processors/juce_audio_processors.h>

namespace bench
{

// JUCE's binary XML, as AudioProcessor::copyXmlToBinary writes it: "VC2!", a 32-bit little-endian
// length, the XML text, a null.
struct BinaryXmlSpan
{
    size_t start = 0, size = 0; // size includes the 8-byte header and the null
};

// The first JUCE binary XML in `data` whose root has a stateVersion attribute (our plugins'
// state). False if there is none.
inline bool findSoulState (const juce::MemoryBlock& data, BinaryXmlSpan& span, std::unique_ptr<juce::XmlElement>& xml)
{
    const auto* bytes = static_cast<const char*> (data.getData());
    const auto total = data.getSize();

    for (size_t i = 0; i + 9 <= total; ++i)
    {
        if (bytes[i] != 'V' || bytes[i + 1] != 'C' || bytes[i + 2] != '2' || bytes[i + 3] != '!')
            continue;

        const auto length = (size_t) juce::ByteOrder::littleEndianInt (bytes + i + 4);

        if (length == 0 || i + 8 + length + 1 > total)
            continue;

        auto parsed = juce::AudioProcessor::getXmlFromBinary (bytes + i, (int) (8 + length + 1));

        if (parsed == nullptr || ! parsed->hasAttribute ("stateVersion"))
            continue;

        span = { i, 8 + length + 1 };
        xml = std::move (parsed);
        return true;
    }

    return false;
}

// A plugin's component state (our state, then whatever the VST3 wrapper appends) with the
// dspRevision attribute taken out of our state (revision 0) or set to `revision`, the rest unchanged.
inline juce::Result withDspRevision (const juce::MemoryBlock& component, juce::MemoryBlock& rewritten, int revision)
{
    BinaryXmlSpan span;
    std::unique_ptr<juce::XmlElement> xml;

    if (! findSoulState (component, span, xml))
        return juce::Result::fail ("no Soul plugin state in the component state");

    if (revision <= 0)
        xml->removeAttribute ("dspRevision");
    else
        xml->setAttribute ("dspRevision", revision);

    juce::MemoryBlock state;
    juce::AudioProcessor::copyXmlToBinary (*xml, state);

    const auto* bytes = static_cast<const char*> (component.getData());
    rewritten.reset();
    rewritten.append (bytes, span.start);
    rewritten.append (state.getData(), state.getSize());
    rewritten.append (bytes + span.start + span.size, component.getSize() - span.start - span.size);
    return juce::Result::ok();
}

// The DSP revision a component state holds: its attribute, 0 if it has none, -1 if it isn't a
// Soul plugin's.
inline int dspRevisionOf (const juce::MemoryBlock& component)
{
    BinaryXmlSpan span;
    std::unique_ptr<juce::XmlElement> xml;

    if (! findSoulState (component, span, xml))
        return -1;

    return xml->getIntAttribute ("dspRevision", 0);
}

// A hosted VST3's component state, from JUCE's host state (a VST3PluginState XML holding the
// IComponent and IEditController states in base64), and back.
inline bool componentStateOf (juce::AudioPluginInstance& instance, std::unique_ptr<juce::XmlElement>& head, juce::MemoryBlock& component)
{
    juce::MemoryBlock hostState;
    instance.getStateInformation (hostState);
    head = juce::AudioProcessor::getXmlFromBinary (hostState.getData(), (int) hostState.getSize());

    if (head == nullptr || ! head->hasTagName ("VST3PluginState"))
        return false;

    auto* element = head->getChildByName ("IComponent");
    return element != nullptr && component.fromBase64Encoding (element->getAllSubText());
}

inline int hostedDspRevision (juce::AudioPluginInstance& instance)
{
    std::unique_ptr<juce::XmlElement> head;
    juce::MemoryBlock component;
    return componentStateOf (instance, head, component) ? dspRevisionOf (component) : -1;
}

// Makes a hosted Soul plugin run an old engine: its state, with the revision taken out (0, as a
// host loads a v1.7.4 project) or set to `revision` (as a host loads a project saved at it), loaded
// back. Fails unless the state then says that revision.
inline juce::Result loadAsRevision (juce::AudioPluginInstance& instance, int revision)
{
    std::unique_ptr<juce::XmlElement> head;
    juce::MemoryBlock component;

    if (! componentStateOf (instance, head, component))
        return juce::Result::fail ("the plugin's state isn't a VST3 state FancyBench can read");

    juce::MemoryBlock rewritten;
    const auto result = withDspRevision (component, rewritten, revision);

    if (result.failed())
        return result;

    auto* element = head->getChildByName ("IComponent");
    element->deleteAllTextElements();
    element->addTextElement (rewritten.toBase64Encoding());

    juce::MemoryBlock hostState;
    juce::AudioProcessor::copyXmlToBinary (*head, hostState);
    instance.setStateInformation (hostState.getData(), (int) hostState.getSize());

    const auto now = hostedDspRevision (instance);

    if (now != std::max (0, revision))
        return juce::Result::fail ("after loading the state at revision " + juce::String (std::max (0, revision)) + ", the plugin says revision " + juce::String (now));

    return juce::Result::ok();
}

} // namespace bench
