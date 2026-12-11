#include "DsProcessor.h"
#include "DsEditor.h"

#include <fancy/plugin/DeEsserParameters.h>
#include <fancy/plugin/ParamHelpers.h>

namespace
{
constexpr int designIntervalMs = 30;

fancy::FancyProcessor::Layout createLayout()
{
    using Bool = juce::AudioParameterBool;
    using Choice = juce::AudioParameterChoice;
    using ChoiceAttributes = juce::AudioParameterChoiceAttributes;

    fancy::FancyProcessor::Layout layout;

    const auto toggle = [] (const char* id, const char* name, bool defaultValue)
    {
        return std::make_unique<Bool> (juce::ParameterID { id, 1 }, name, defaultValue);
    };

    // Shared with Fancy DS-Mini, which rounds its settings through copies of these.
    layout.add (fancy::deesser::threshold());
    layout.add (fancy::deesser::freq());
    layout.add (fancy::deesser::width());

    layout.add (std::make_unique<Choice> (juce::ParameterID { "shape", 1 }, "Detection", juce::StringArray { "Band", "Shelf", "Hiss" }, 0));
    layout.add (fancy::deesser::range());
    layout.add (fancy::deesser::attack());
    layout.add (fancy::deesser::release());

    layout.add (std::make_unique<Choice> (
        juce::ParameterID { "detector", 1 }, "Detector",
        juce::StringArray { "Main input L+R", "Main Mid", "Main Side", "Main L", "Main R", "Sidechain L+R", "Sidechain L", "Sidechain R" }, 0));

    layout.add (std::make_unique<Choice> (juce::ParameterID { "mode", 1 }, "Mode", juce::StringArray { "Split", "Wide" }, 0));
    layout.add (toggle ("relative", "Relative threshold", true));
    layout.add (toggle ("link", "Link channels", true));

    // These change the latency, so they're deliberate settings, not something automation flips.
    // Phase 6 round 2 (DS-7): "10 ms" and "15 ms" appended, so saved indices keep their meaning.
    layout.add (std::make_unique<Choice> (juce::ParameterID { "lookahead", 1 }, "Lookahead",
                                          juce::StringArray { "Off", "1 ms", "2 ms", "5 ms", "10 ms", "15 ms" }, 0, ChoiceAttributes {}.withAutomatable (false)));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "splitPhase", 1 }, "Split filter",
                                          juce::StringArray { "Minimum phase", "Linear phase" }, 0, ChoiceAttributes {}.withAutomatable (false)));

    layout.add (fancy::deesser::output());
    layout.add (toggle ("bypass", "Bypass", false));

    // Phase 4 Wave 1 (docs/ds.md), appended. 12 dB/oct and Off are DS as it was.
    layout.add (std::make_unique<Choice> (juce::ParameterID { "slope", 1 }, "Filter slope",
                                          juce::StringArray { "12 dB/oct", "24 dB/oct", "48 dB/oct" }, 0));
    layout.add (fancy::floatParameter (
        "ceiling", "Ceiling", juce::NormalisableRange<float> ((float) fancy::dsp::OutputCeiling::offDb, 0.0f, 0.1f), (float) fancy::dsp::OutputCeiling::offDb,
        juce::AudioParameterFloatAttributes {}
            .withAutomatable (false)
            .withLabel ("dBTP")
            .withStringFromValueFunction ([] (float value, int)
                                          { return value <= (float) fancy::dsp::OutputCeiling::offDb ? juce::String ("Off") : fancy::formatFixed (value, 1) + " dBTP"; })
            .withValueFromStringFunction ([] (const juce::String& text)
                                          { return text.trim().equalsIgnoreCase ("off") ? (float) fancy::dsp::OutputCeiling::offDb : juce::jlimit (-12.0f, 0.0f, fancy::parseNumber (text)); })));

    // Phase 4 Wave 2 (docs/ds.md): dual-band detection, appended. Off is DS as it was.
    layout.add (toggle ("dual", "Dual band", false));
    layout.add (fancy::floatParameter (
        "lowFreq", "Low freq", fancy::logRange ((float) fancy::dsp::DeEsser::lowMinHz, (float) fancy::dsp::DeEsser::lowMaxHz, 1.0f), 3500.0f,
        juce::AudioParameterFloatAttributes {}
            .withLabel ("Hz")
            .withStringFromValueFunction ([] (float value, int) { return fancy::formatFixed (value / 1000.0f, 2) + " kHz"; })
            .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseHz (text); })));
    layout.add (fancy::floatParameter (
        "lowWidth", "Low width", juce::NormalisableRange<float> (0.3f, 3.0f, 0.01f), 1.0f,
        juce::AudioParameterFloatAttributes {}
            .withLabel ("oct")
            .withStringFromValueFunction ([] (float value, int) { return fancy::formatFixed (value, 1) + " oct"; })
            .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseNumber (text); })));
    layout.add (fancy::deesser::dbParameter ("lowThreshold", "Low threshold", -60.0f, 0.0f, -20.0f));
    layout.add (fancy::deesser::dbParameter ("lowRange", "Low range", -24.0f, 0.0f, -9.0f, 0));

    // Phase 4 Wave 2, item 32 (docs/ds.md), appended: Both is DS as it was. A change fades out
    // and in, so it's a deliberate setting, as Lookahead is. (Item 33's Hiss is the third
    // choice of Detection, above: saved states store the choice's index, so they load as before.)
    layout.add (std::make_unique<Choice> (juce::ParameterID { "reduceChan", 1 }, "Reduce", juce::StringArray { "Both", "Mid", "Side" }, 0,
                                          ChoiceAttributes {}.withAutomatable (false)));

    return layout;
}

std::vector<fancy::FactoryPreset> createPresets()
{
    constexpr float shelf = 1.0f, wide = 1.0f, lookahead2 = 2.0f;

    std::vector<fancy::FactoryPreset> presets {
        { "Default", {} },
        { "Gentle vocal", { { "threshold", -24.0f }, { "range", -6.0f } } },
        { "Strong vocal", { { "threshold", -32.0f }, { "range", -15.0f }, { "release", 40.0f } } },
        { "Bright female vocal", { { "freq", 7500.0f }, { "width", 1.2f } } },
        { "Deep male vocal", { { "freq", 5000.0f }, { "width", 1.0f } } },
        { "Podcast voice", { { "threshold", -26.0f }, { "range", -9.0f }, { "lookahead", lookahead2 } } },
        { "Harsh cymbals", { { "shape", shelf }, { "freq", 8000.0f }, { "range", -6.0f }, { "release", 120.0f } } },
        { "Bus taming", { { "mode", wide }, { "shape", shelf }, { "freq", 6000.0f }, { "threshold", -30.0f }, { "range", -4.0f } } },
        { "Vocal, s and sh", { { "dual", 1.0f } } },
    };

    fancy::setCategories (presets, {
        { "Gentle vocal", "Vocals" },
        { "Strong vocal", "Vocals" },
        { "Bright female vocal", "Vocals" },
        { "Deep male vocal", "Vocals" },
        { "Podcast voice", "Vocals" },
        { "Vocal, s and sh", "Vocals" },
        { "Harsh cymbals", "Mix" },
        { "Bus taming", "Mix" },
    });

    return presets;
}
} // namespace

DsProcessor::DsProcessor()
    : FancyProcessor ("Soul DS", "FancyDS",
                      BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false),
                      createLayout(), createPresets(), DsDsp::latestDspRevision),
      designThread (*this)
{
}

DsProcessor::~DsProcessor()
{
    designThread.stopThread (2000);
}

float DsProcessor::read (const char* parameterId) const
{
    return const_cast<DsProcessor*> (this)->getApvts().getRawParameterValue (parameterId)->load (std::memory_order_relaxed);
}

bool DsProcessor::isOn (const char* parameterId) const
{
    return read (parameterId) >= 0.5f;
}

DsDsp::Targets DsProcessor::readTargets() const
{
    DsDsp::Targets targets;

    targets.thresholdDb = (double) read ("threshold");
    targets.freqHz = (double) read ("freq");
    targets.widthOctaves = (double) read ("width");
    targets.shelf = isOn ("shape");   // Shelf and Hiss both use the shelf
    targets.hiss = juce::roundToInt (read ("shape")) == 2;
    targets.rangeDb = (double) read ("range");
    targets.attackMs = (double) read ("attack");
    targets.releaseMs = (double) read ("release");
    targets.detector = juce::roundToInt (read ("detector"));
    targets.wide = isOn ("mode");
    targets.relative = isOn ("relative");
    targets.listen = isListening();
    targets.link = isOn ("link");
    targets.lookahead = juce::roundToInt (read ("lookahead"));
    targets.linearPhase = isOn ("splitPhase");
    targets.outputGain = fancy::dbToGain ((double) read ("output"));
    targets.bypass = isOn ("bypass");

    // Phase 4 Wave 1: 12, 24 or 48 dB/oct.
    targets.slopeStages = 1 << juce::jlimit (0, 2, juce::roundToInt (read ("slope")));

    // Phase 4 Wave 2: the Low band.
    targets.dual = isOn ("dual");
    targets.lowFreqHz = (double) read ("lowFreq");
    targets.lowWidthOctaves = (double) read ("lowWidth");
    targets.lowThresholdDb = (double) read ("lowThreshold");
    targets.lowRangeDb = (double) read ("lowRange");

    // Phase 4 Wave 2, item 32.
    targets.reduce = juce::jlimit (0, 2, juce::roundToInt (read ("reduceChan")));

    // Phase 6 (P6-CORE-1): the engine this instance runs; a project keeps the one it was saved with.
    targets.dspRevision = getDspRevision();
    return targets;
}

void DsProcessor::DesignThread::run()
{
    while (! threadShouldExit())
    {
        if (! processor.isNonRealtime())
            processor.dsp.updateLinearDesign (processor.readTargets());

        wait (designIntervalMs);
    }
}

void DsProcessor::prepareAudio (double sampleRate, int)
{
    ceiling.prepare (sampleRate);

    designThread.stopThread (2000);

    dsp.setTargets (readTargets());
    dsp.setSynchronousDesign (isNonRealtime());
    dsp.prepare (sampleRate);
    setLatencySamples (dsp.getLatencySamples());

    // Always running, as a host can switch between offline and real time without preparing
    // again. It skips its work while offline, where each block designs in-line.
    designThread.startThread (juce::Thread::Priority::low);
}

void DsProcessor::releaseResources()
{
    designThread.stopThread (2000);
}

bool DsProcessor::waitForBackgroundWork (int timeoutMs)
{
    const auto limit = juce::Time::getMillisecondCounterHiRes() + timeoutMs;

    while (dsp.isDesignPending (readTargets()))
    {
        if (juce::Time::getMillisecondCounterHiRes() > limit)
            return false;

        designThread.notify();
        juce::Thread::sleep (1);
    }

    return true;
}

void DsProcessor::reset()
{
    dsp.reset();
}

bool DsProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();

    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    if (out != layouts.getMainInputChannelSet())
        return false;

    const auto sidechain = layouts.getChannelSet (true, 1);

    return sidechain.isDisabled() || sidechain == juce::AudioChannelSet::mono() || sidechain == juce::AudioChannelSet::stereo();
}

void DsProcessor::processAudio (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const juce::ScopedNoDenormals noDenormals;

    auto mainBuffer = getBusBuffer (buffer, true, 0);
    auto sidechainBuffer = getBusBuffer (buffer, true, 1);

    const auto numChannels = juce::jmin (mainBuffer.getNumChannels(), 2);
    const auto numSamples = mainBuffer.getNumSamples();

    if (numChannels == 0)
        return;

    const auto main = mainBuffer.getArrayOfWritePointers();
    const auto numSidechain = juce::jmin (sidechainBuffer.getNumChannels(), 2);
    const float* sidechain[2] { numSidechain > 0 ? sidechainBuffer.getReadPointer (0) : nullptr,
                                numSidechain > 1 ? sidechainBuffer.getReadPointer (1) : nullptr };

    inputMeter.push (main, numChannels, numSamples);
    sidechainWatch.update (main, numChannels, sidechain, numSidechain, numSamples, getSampleRate(), read ("detector") >= (float) DsDsp::sideLR - 0.5f);

    dsp.setSynchronousDesign (isNonRealtime());
    dsp.setTargets (readTargets());
    dsp.process (main, numChannels, sidechain, numSidechain, numSamples);

    // Phase 4 Wave 1: the output ceiling, out of the path entirely while it's Off.
    const auto ceilingDb = (double) read ("ceiling");
    // Phase 6 (P6-CORE-6): revision 1's ceiling holds the true peak as Soul Limit does.
    const auto precise = getDspRevision() >= 1;
    ceiling.process (main, numChannels, numSamples, ceilingDb, isOn ("bypass"), precise);

    outputMeter.push (main, numChannels, numSamples);

    const auto latency = dsp.getLatencySamples() + ceiling.getLatencySamples (ceilingDb, precise);

    if (getLatencySamples() != latency)
        setLatencySamples (latency);
}

void DsProcessor::setParameter (const juce::String& parameterId, float value)
{
    auto& parameter = *getApvts().getParameter (parameterId);

    parameter.beginChangeGesture();
    parameter.setValueNotifyingHost (parameter.convertTo0to1 (value));
    parameter.endChangeGesture();
}

juce::AudioProcessorEditor* DsProcessor::createEditor()
{
    return new DsEditor (*this);
}
