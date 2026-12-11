#include "HarmonyProcessor.h"
#include "HarmonyEditor.h"

#include <fancy/plugin/ParamHelpers.h>

#include <utility>

namespace
{
const char* const voicePrefixes[HarmonyDsp::numVoices] { "sop", "alto", "ten" };

juce::String sharp() { return juce::String::fromUTF8 ("\xe2\x99\xaf"); }
juce::String minus() { return juce::String::fromUTF8 ("\xe2\x88\x92"); }

std::unique_ptr<juce::AudioParameterFloat> filterParameter (const char* id, const char* name, float low, float high, float defaultHz, bool offAtTop)
{
    return fancy::floatParameter (
        id, name, fancy::logRange (low, high, 1.0f), defaultHz,
        juce::AudioParameterFloatAttributes {}
            .withLabel ("Hz")
            .withStringFromValueFunction ([offAtTop, low, high] (float value, int)
                                          { return (offAtTop ? value >= high : value <= low) ? juce::String ("Off") : fancy::formatFilterHz (value); })
            .withValueFromStringFunction ([offAtTop, low, high] (const juce::String& text)
                                          { return text.trim().startsWithIgnoreCase ("off") ? (offAtTop ? high : low) : fancy::parseHz (text); }));
}

std::unique_ptr<juce::AudioParameterFloat> integerParameter (const juce::String& id, const juce::String& name, int low, int high, int defaultValue,
                                                             std::function<juce::String (int)> format)
{
    return fancy::floatParameter (id, name, juce::NormalisableRange<float> ((float) low, (float) high, 1.0f), (float) defaultValue,
                                  juce::AudioParameterFloatAttributes {}
                                      .withStringFromValueFunction ([format] (float value, int) { return format (juce::roundToInt (value)); })
                                      .withValueFromStringFunction ([] (const juce::String& text)
                                                                    { return fancy::parseNumber (text.replace (minus(), "-")); }));
}

juce::String signedText (int value, const juce::String& unit)
{
    return (value > 0 ? "+" : value < 0 ? minus() : juce::String()) + juce::String (std::abs (value)) + unit;
}

fancy::FancyProcessor::Layout createLayout()
{
    using Bool = juce::AudioParameterBool;
    using Choice = juce::AudioParameterChoice;
    using Attributes = juce::AudioParameterFloatAttributes;

    fancy::FancyProcessor::Layout layout;

    const auto toggle = [] (const juce::String& id, const juce::String& name, bool defaultValue)
    {
        return std::make_unique<Bool> (juce::ParameterID { id, 1 }, name, defaultValue);
    };

    layout.add (std::make_unique<Choice> (juce::ParameterID { "mode", 1 }, "Harmony from", juce::StringArray { "Scale", "MIDI", "Fixed" }, 0));

    juce::StringArray keys;

    for (int k = 0; k < 12; ++k)
        keys.add (HarmonyProcessor::pitchClassName (k));

    layout.add (std::make_unique<Choice> (juce::ParameterID { "key", 1 }, "Key", keys, 0));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "scale", 1 }, "Scale",
                                          juce::StringArray { "Major", "Natural minor", "Harmonic minor", "Melodic minor", "Dorian", "Mixolydian",
                                                              "Major pentatonic", "Minor pentatonic" },
                                          0));

    // Each voice's block, in the note's order: on, Interval (Scale), Interval (Fixed), Octave,
    // Level, Pan, voice by voice.
    const int defaultSteps[] { 2, -2, -5 }, defaultSemis[] { 4, -3, -8 };
    const float defaultLevels[] { -6.0f, -6.0f, -8.0f }, defaultPans[] { 40.0f, -40.0f, 0.0f };

    for (int v = 0; v < HarmonyDsp::numVoices; ++v)
        layout.add (toggle (HarmonyProcessor::voiceId (v, "On"), juce::String (HarmonyProcessor::voiceNames[v]) + " on", true));

    for (int v = 0; v < HarmonyDsp::numVoices; ++v)
        layout.add (integerParameter (HarmonyProcessor::voiceId (v, "Steps"), juce::String (HarmonyProcessor::voiceNames[v]) + " interval (Scale)",
                                      -14, 14, defaultSteps[v], [] (int value) { return signedText (value, std::abs (value) == 1 ? " step" : " steps"); }));

    for (int v = 0; v < HarmonyDsp::numVoices; ++v)
        layout.add (integerParameter (HarmonyProcessor::voiceId (v, "Semis"), juce::String (HarmonyProcessor::voiceNames[v]) + " interval (Fixed)",
                                      -24, 24, defaultSemis[v], [] (int value) { return signedText (value, " st"); }));

    for (int v = 0; v < HarmonyDsp::numVoices; ++v)
        layout.add (integerParameter (HarmonyProcessor::voiceId (v, "Oct"), juce::String (HarmonyProcessor::voiceNames[v]) + " octave (MIDI)",
                                      -2, 2, 0, [] (int value) { return value == 0 ? juce::String ("0") : signedText (value, ""); }));

    for (int v = 0; v < HarmonyDsp::numVoices; ++v)
        layout.add (fancy::levelParameter (HarmonyProcessor::voiceId (v, "Level"), juce::String (HarmonyProcessor::voiceNames[v]) + " level",
                                           -60.0f, 6.0f, defaultLevels[v], -60.0f));

    for (int v = 0; v < HarmonyDsp::numVoices; ++v)
        layout.add (fancy::floatParameter (HarmonyProcessor::voiceId (v, "Pan"), juce::String (HarmonyProcessor::voiceNames[v]) + " pan",
                                           juce::NormalisableRange<float> (-100.0f, 100.0f, 1.0f), defaultPans[v],
                                           Attributes {}
                                               .withStringFromValueFunction ([] (float value, int)
                                                                             {
                                                                                 const auto whole = juce::roundToInt (value);
                                                                                 return whole == 0 ? juce::String ("C") : juce::String (std::abs (whole)) + (whole < 0 ? " L" : " R");
                                                                             })
                                               .withValueFromStringFunction ([] (const juce::String& text)
                                                                             {
                                                                                 const auto trimmed = text.trim();

                                                                                 if (trimmed.equalsIgnoreCase ("c"))
                                                                                     return 0.0f;

                                                                                 const auto value = std::abs (fancy::parseNumber (trimmed.replace (minus(), "-")));
                                                                                 return trimmed.endsWithIgnoreCase ("l") || trimmed.startsWith ("-") || trimmed.startsWith (minus()) ? -value : value;
                                                                             })));

    layout.add (fancy::floatParameter ("formant", "Formant", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
                                       Attributes {}
                                           .withLabel ("st")
                                           .withStringFromValueFunction ([] (float value, int) { return fancy::formatFixed (value, 1) + " st"; })
                                           .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseNumber (text.replace (minus(), "-")); })));

    layout.add (fancy::percentParameter ("humanize", "Humanize", 30.0f));

    juce::NormalisableRange<float> glideRange (0.0f, 500.0f, 1.0f);
    glideRange.setSkewForCentre (60.0f);
    layout.add (fancy::floatParameter ("glide", "Glide", glideRange, 40.0f,
                                       Attributes {}
                                           .withLabel ("ms")
                                           .withStringFromValueFunction ([] (float value, int) { return juce::String (juce::roundToInt (value)) + " ms"; })
                                           .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseMs (text); })));

    layout.add (fancy::percentParameter ("vibrato", "Vibrato", 0.0f));
    layout.add (fancy::percentParameter ("sensitivity", "Sensitivity", 50.0f));
    layout.add (fancy::percentParameter ("breaths", "Breaths", 60.0f));
    layout.add (filterParameter ("lowCut", "Low cut", HarmonyProcessor::lowCutOffHz, HarmonyProcessor::lowCutMaxHz, 120.0f, false));
    layout.add (filterParameter ("highCut", "High cut", HarmonyProcessor::highCutMinHz, HarmonyProcessor::highCutOffHz, 12000.0f, true));
    layout.add (toggle ("keepFormants", "Keep formants", true));
    layout.add (toggle ("snapLead", "Snap lead to scale", false));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "range", 1 }, "Lead voice range",
                                          juce::StringArray { "Low (from 60 Hz)", "Mid (from 80 Hz)", "High (from 150 Hz)" }, 1));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "input", 1 }, "Input", juce::StringArray { "Mono sum", "Stereo" }, 0));

    juce::StringArray channels { "Any" };

    for (int c = 1; c <= 16; ++c)
        channels.add (juce::String (c));

    layout.add (std::make_unique<Choice> (juce::ParameterID { "midiChannel", 1 }, "MIDI channel", channels, 0));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "quality", 1 }, "Quality", juce::StringArray { "Normal", "High" }, 0));

    layout.add (fancy::floatParameter ("lag", "Lag", juce::NormalisableRange<float> (0.0f, 50.0f, 0.1f), 15.0f,
                                       Attributes {}
                                           .withLabel ("ms")
                                           .withStringFromValueFunction ([] (float value, int) { return (value < 10.0f ? fancy::formatFixed (value, 1) : juce::String (juce::roundToInt (value))) + " ms"; })
                                           .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseMs (text); })));

    layout.add (fancy::floatParameter ("vibRate", "Vib. rate", juce::NormalisableRange<float> (3.0f, 8.0f, 0.1f), 5.5f,
                                       Attributes {}
                                           .withLabel ("Hz")
                                           .withStringFromValueFunction ([] (float value, int) { return fancy::formatFixed (value, 1) + " Hz"; })
                                           .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseHz (text); })));

    layout.add (fancy::levelParameter ("wet", "Wet", HarmonyProcessor::mixFloorDb, 12.0f, -3.0f, HarmonyProcessor::mixFloorDb));
    layout.add (fancy::levelParameter ("dry", "Dry", HarmonyProcessor::mixFloorDb, 12.0f, 0.0f, HarmonyProcessor::mixFloorDb));
    layout.add (fancy::levelParameter ("output", "Output", -24.0f, 12.0f, 0.0f, -100.0f));
    layout.add (toggle ("bypass", "Bypass", false));

    // Phase 6 round 2 (docs/phase6-design/harmony.md), appended: each voice's formant on top of
    // Formant (P6-HARMONY-8) and Follow vibrato (P6-HARMONY-S3). 0 st and 100 % are the voices as
    // they were, to the bit.
    for (const auto& [id, name] : { std::pair { "sopFormant", "Soprano formant" }, std::pair { "altoFormant", "Alto formant" },
                                    std::pair { "tenFormant", "Tenor formant" } })
        layout.add (fancy::floatParameter (id, name, juce::NormalisableRange<float> (-6.0f, 6.0f, 0.1f), 0.0f,
                                           Attributes {}
                                               .withLabel ("st")
                                               .withStringFromValueFunction ([] (float value, int) { return fancy::formatFixed (value, 1) + " st"; })
                                               .withValueFromStringFunction ([] (const juce::String& text) { return juce::jlimit (-6.0f, 6.0f, fancy::parseNumber (text.replace (minus(), "-"))); })));

    layout.add (fancy::percentParameter ("followVibrato", "Follow vibrato", 100.0f));

    return layout;
}

std::vector<fancy::FactoryPreset> createPresets()
{
    constexpr auto midi = (float) HarmonyDsp::midiMode, fixed = (float) HarmonyDsp::fixedMode;

    std::vector<fancy::FactoryPreset> presets {
        { "Default", {} },
        { "Thirds above", { { "sopSteps", 2.0f }, { "altoSteps", 4.0f }, { "tenOn", 0.0f } } },
        { "Close below", { { "sopSteps", -2.0f }, { "altoSteps", -4.0f }, { "tenSteps", -7.0f } } },
        { "Octaves", { { "mode", fixed }, { "sopSemis", 12.0f }, { "altoSemis", -12.0f }, { "tenOn", 0.0f } } },
        { "Power fifths", { { "mode", fixed }, { "sopSemis", 7.0f }, { "altoSemis", -5.0f }, { "tenSemis", -12.0f } } },
        { "Choir pad", { { "humanize", 70.0f }, { "lag", 30.0f }, { "vibrato", 25.0f }, { "wet", -6.0f } } },
        { "MIDI chords", { { "mode", midi } } },
        { "Deep double", { { "mode", fixed }, { "sopSemis", 0.0f }, { "altoOn", 0.0f }, { "tenOn", 0.0f }, { "formant", -3.0f }, { "sopPan", -60.0f } } },
        { "Bright double", { { "mode", fixed }, { "sopSemis", 0.0f }, { "altoOn", 0.0f }, { "tenOn", 0.0f }, { "formant", 3.0f }, { "sopPan", 60.0f } } },
        { "Pitch corrected lead", { { "snapLead", 1.0f }, { "sopOn", 0.0f }, { "altoOn", 0.0f }, { "tenOn", 0.0f }, { "wet", HarmonyProcessor::mixFloorDb } } },
    };

    fancy::setCategories (presets, {
        { "Thirds above", "Vocals" },
        { "Close below", "Vocals" },
        { "Octaves", "Creative" },
        { "Power fifths", "Creative" },
        { "Choir pad", "Creative" },
        { "MIDI chords", "Vocals" },
        { "Deep double", "Vocals" },
        { "Bright double", "Vocals" },
        { "Pitch corrected lead", "Vocals" },
    });

    return presets;
}
} // namespace

juce::String HarmonyProcessor::voiceId (int voice, const char* suffix)
{
    return juce::String (voicePrefixes[juce::jlimit (0, HarmonyDsp::numVoices - 1, voice)]) + suffix;
}

juce::String HarmonyProcessor::pitchClassName (int pitchClass)
{
    const char* const names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[((pitchClass % 12) + 12) % 12]).replace ("#", sharp());
}

juce::String HarmonyProcessor::noteName (int midiNote)
{
    const auto pitchClass = ((midiNote % 12) + 12) % 12;
    return pitchClassName (pitchClass) + juce::String ((midiNote - pitchClass) / 12 - 1);
}

juce::String HarmonyProcessor::stepsText (int steps, int scale)
{
    if (steps == 0)
        return "unison";

    const auto sign = steps > 0 ? juce::String ("+") : minus();
    const auto size = std::abs (steps);

    if (HarmonyDsp::scaleSteps (scale).size() != 7)
        return sign + juce::String (size) + (size == 1 ? " note" : " notes");

    if (size == 7)
        return sign + "8ve";

    const auto number = size + 1;
    const auto suffix = (number % 10 == 2 && number != 12) ? "nd" : (number % 10 == 3 && number != 13) ? "rd" : "th";
    return sign + juce::String (number) + suffix;
}

HarmonyProcessor::HarmonyProcessor()
    : FancyProcessor ("Soul Harmony", "FancyHarmony",
                      BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true),
                      createLayout(), createPresets(), HarmonyDsp::latestDspRevision)
{
    for (int v = 0; v < HarmonyDsp::numVoices; ++v)
    {
        auto& apvts = getApvts();
        auto& p = voiceParameters[(size_t) v];
        p.on = apvts.getRawParameterValue (voiceId (v, "On"));
        p.steps = apvts.getRawParameterValue (voiceId (v, "Steps"));
        p.semis = apvts.getRawParameterValue (voiceId (v, "Semis"));
        p.octave = apvts.getRawParameterValue (voiceId (v, "Oct"));
        p.level = apvts.getRawParameterValue (voiceId (v, "Level"));
        p.pan = apvts.getRawParameterValue (voiceId (v, "Pan"));
        jassert (p.on != nullptr && p.steps != nullptr && p.semis != nullptr && p.octave != nullptr && p.level != nullptr && p.pan != nullptr);
    }

    for (int g = 0; g < numGlobals; ++g)
    {
        globals[(size_t) g] = getApvts().getRawParameterValue (globalIds[g]);
        jassert (globals[(size_t) g] != nullptr);
    }
}

float HarmonyProcessor::read (const char* parameterId) const
{
    return const_cast<HarmonyProcessor*> (this)->getApvts().getRawParameterValue (parameterId)->load (std::memory_order_relaxed);
}

bool HarmonyProcessor::isOn (const char* parameterId) const
{
    return read (parameterId) >= 0.5f;
}

HarmonyDsp::Targets HarmonyProcessor::readTargets() const
{
    HarmonyDsp::Targets targets;

    // P6-HARMONY-2 (H4): every parameter through a pointer found once, the same values.
    const auto lowCut = global (gLowCut);
    const auto highCut = global (gHighCut);

    targets.mode = juce::roundToInt (global (gMode));
    targets.key = juce::roundToInt (global (gKey));
    targets.scale = juce::roundToInt (global (gScale));

    for (int v = 0; v < HarmonyDsp::numVoices; ++v)
    {
        const auto vi = (size_t) v;
        const auto& p = voiceParameters[vi];
        targets.on[vi] = p.on->load (std::memory_order_relaxed) >= 0.5f;
        targets.steps[vi] = juce::roundToInt (p.steps->load (std::memory_order_relaxed));
        targets.semis[vi] = juce::roundToInt (p.semis->load (std::memory_order_relaxed));
        targets.octaves[vi] = juce::roundToInt (p.octave->load (std::memory_order_relaxed));
        targets.levels[vi] = fancy::levelToGain (p.level->load (std::memory_order_relaxed), -60.0f);
        targets.pans[vi] = (double) p.pan->load (std::memory_order_relaxed) * 0.01;
    }

    targets.formant = (double) global (gFormant);
    targets.humanize = (double) global (gHumanize) * 0.01;
    targets.glideMs = (double) global (gGlide);
    targets.vibrato = (double) global (gVibrato) * 0.01;
    targets.sensitivity = (double) global (gSensitivity);
    targets.breaths = (double) global (gBreaths) * 0.01;
    targets.lowCutOn = lowCut > lowCutOffHz + 0.5f;
    targets.lowCutHz = (double) lowCut;
    targets.highCutOn = highCut < highCutOffHz - 0.5f;
    targets.highCutHz = (double) highCut;
    targets.keepFormants = global (gKeepFormants) >= 0.5f;
    targets.snapLead = global (gSnapLead) >= 0.5f;
    targets.range = juce::roundToInt (global (gRange));
    targets.stereoInput = juce::roundToInt (global (gInput)) == 1;
    targets.midiChannel = juce::roundToInt (global (gMidiChannel));
    targets.highQuality = juce::roundToInt (global (gQuality)) == 1;
    targets.lagMs = (double) global (gLag);
    targets.vibRateHz = (double) global (gVibRate);
    targets.wetGain = fancy::levelToGain (global (gWet), mixFloorDb);
    targets.dryGain = fancy::levelToGain (global (gDry), mixFloorDb);
    targets.outputGain = fancy::dbToGain ((double) global (gOutput));
    targets.listen = isListening();
    targets.bypass = global (gBypass) >= 0.5f;

    // Phase 6 (P6-CORE-1): the engine this instance runs; a project keeps the one it was saved with.
    targets.dspRevision = getDspRevision();

    // Phase 6 round 2.
    targets.voiceFormants = { (double) global (gSopFormant), (double) global (gAltoFormant), (double) global (gTenFormant) };
    targets.followVibrato = (double) global (gFollowVibrato) * 0.01;
    return targets;
}

void HarmonyProcessor::updateLatency()
{
    if (getLatencySamples() != dsp.getLatency())
        setLatencySamples (dsp.getLatency());
}

void HarmonyProcessor::prepareAudio (double sampleRate, int)
{
    dsp.setTargets (readTargets());
    dsp.prepare (sampleRate);
    updateLatency();
}

void HarmonyProcessor::reset()
{
    dsp.setTargets (readTargets());
    dsp.reset();
    updateLatency();
}

bool HarmonyProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();

    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    return out == layouts.getMainInputChannelSet();
}

void HarmonyProcessor::processAudio (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;

    auto mainBuffer = getBusBuffer (buffer, true, 0);
    const auto numChannels = juce::jmin (mainBuffer.getNumChannels(), 2);
    const auto numSamples = buffer.getNumSamples();

    if (numChannels == 0)
        return;

    const auto channels = mainBuffer.getArrayOfWritePointers();

    inputMeter.push (channels, numChannels, numSamples);

    dsp.setTargets (readTargets());
    dsp.process (channels, numChannels, numSamples, midi);
    updateLatency();

    outputMeter.push (channels, numChannels, numSamples);
}

juce::AudioProcessorEditor* HarmonyProcessor::createEditor()
{
    return new HarmonyEditor (*this);
}
