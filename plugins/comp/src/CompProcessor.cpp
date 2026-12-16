#include "CompProcessor.h"
#include "CompEditor.h"

#include <fancy/plugin/ParamHelpers.h>

namespace
{
constexpr float mixFloorDb = -60.0f;

// Range's top position, shown and typed as "Off": no cap (docs/comp.md, Phase 4 Wave 1).
constexpr float rangeOffDb = 41.0f;

juce::NormalisableRange<float> skewedRange (float high, float interval, float centre)
{
    juce::NormalisableRange<float> range (0.0f, high, interval);
    range.setSkewForCentre (centre);
    return range;
}

std::unique_ptr<juce::AudioParameterFloat> timeParameter (const juce::String& id, const juce::String& name, float high, float centre, float defaultMs)
{
    return fancy::floatParameter (
        id, name, skewedRange (high, 0.1f, centre), defaultMs,
        juce::AudioParameterFloatAttributes {}
            .withLabel ("ms")
            .withStringFromValueFunction ([] (float value, int) { return fancy::formatFixed (value, 1) + " ms"; })
            .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseMs (text); }));
}

std::unique_ptr<juce::AudioParameterFloat> filterParameter (const juce::String& id, const juce::String& name, float defaultHz)
{
    return fancy::floatParameter (
        id, name, fancy::logRange (20.0f, 24000.0f, 1.0f), defaultHz,
        juce::AudioParameterFloatAttributes {}
            .withLabel ("Hz")
            .withStringFromValueFunction ([] (float value, int) { return fancy::formatFilterHz (value); })
            .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseHz (text); }));
}

std::unique_ptr<juce::AudioParameterFloat> hzParameter (const juce::String& id, const juce::String& name, float low, float high, float defaultHz)
{
    return fancy::floatParameter (
        id, name, fancy::logRange (low, high, 1.0f), defaultHz,
        juce::AudioParameterFloatAttributes {}
            .withLabel ("Hz")
            .withStringFromValueFunction ([] (float value, int) { return fancy::formatFilterHz (value); })
            .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseHz (text); }));
}

juce::String signedDb (float db)
{
    return (db > 0.0f ? "+" : "") + fancy::formatFixed (db, 1) + " dB";
}

std::unique_ptr<juce::AudioParameterFloat> gainParameter (const juce::String& id, const juce::String& name, float low, float high, float defaultDb)
{
    return fancy::floatParameter (
        id, name, juce::NormalisableRange<float> (low, high, 0.1f), defaultDb,
        juce::AudioParameterFloatAttributes {}
            .withLabel ("dB")
            .withStringFromValueFunction ([] (float value, int) { return signedDb (value); })
            .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseNumber (text); }));
}

// "2", "1:2" and "1:2.0" are all 1:2, as in MultiComp. "2:1" reads the same, since only lifting is possible.
float upRatioFromText (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text.trim(), ":", "");
    const auto value = parts.size() >= 2 ? juce::jmax (fancy::parseNumber (parts[0]), fancy::parseNumber (parts[1])) : fancy::parseNumber (text);
    return juce::jlimit (1.0f, 10.0f, value);
}

juce::String ratioText (float ratio)
{
    if (ratio >= (float) CompDsp::infiniteRatio)
        return "inf:1";

    return (std::abs (ratio - std::round (ratio)) < 0.05f ? juce::String (juce::roundToInt (ratio)) : fancy::formatFixed (ratio, 1)) + ":1";
}

fancy::FancyProcessor::Layout createLayout()
{
    using Bool = juce::AudioParameterBool;
    using Choice = juce::AudioParameterChoice;

    const auto toggle = [] (const char* id, const char* name, bool defaultValue)
    {
        return std::make_unique<Bool> (juce::ParameterID { id, 1 }, name, defaultValue);
    };

    fancy::FancyProcessor::Layout layout;

    layout.add (fancy::levelParameter ("threshold", "Threshold", -60.0f, 0.0f, 0.0f, -100.0f));

    layout.add (fancy::floatParameter (
        "ratio", "Ratio", fancy::logRange (1.0f, (float) CompDsp::infiniteRatio, 0.01f), 4.0f,
        juce::AudioParameterFloatAttributes {}
            .withStringFromValueFunction ([] (float value, int) { return ratioText (value); })
            .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseRatio (text, (float) CompDsp::infiniteRatio); })));

    layout.add (fancy::floatParameter (
        "knee", "Knee", skewedRange (24.0f, 0.01f, 6.0f), 0.5f,
        juce::AudioParameterFloatAttributes {}
            .withLabel ("dB")
            .withStringFromValueFunction ([] (float value, int) { return fancy::formatFixed (value, 2) + " dB"; })
            .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseNumber (text); })));

    layout.add (toggle ("weird", "Weird", false));
    layout.add (timeParameter ("attack", "Attack", 500.0f, 30.0f, 3.0f));
    layout.add (toggle ("classic", "Classic", false));
    layout.add (timeParameter ("release", "Release", 5000.0f, 300.0f, 200.0f));
    layout.add (toggle ("auto", "Auto", false));
    layout.add (timeParameter ("precomp", "Pre-comp", 250.0f, 30.0f, 0.0f));
    layout.add (timeParameter ("rms", "RMS size", 250.0f, 30.0f, 5.0f));
    layout.add (filterParameter ("lowpass", "Lowpass", 24000.0f));
    layout.add (filterParameter ("highpass", "Highpass", 20.0f));
    layout.add (fancy::levelParameter ("wet", "Wet", mixFloorDb, 12.0f, 0.0f, mixFloorDb));
    layout.add (fancy::levelParameter ("dry", "Dry", mixFloorDb, 12.0f, mixFloorDb, mixFloorDb));

    layout.add (std::make_unique<Choice> (
        juce::ParameterID { "detector", 1 }, "Detector input",
        juce::StringArray { "Main input L+R", "Main L", "Main R", "Sidechain L+R", "Sidechain L", "Sidechain R", "Mid", "Side",
                            "Host sync" }, 0)); // Phase 4 Wave 2, appended

    layout.add (toggle ("link", "Link channels", true));
    layout.add (toggle ("makeup", "Auto make-up", false));
    layout.add (toggle ("limit", "Limit output", false));

    layout.add (std::make_unique<Choice> (juce::ParameterID { "oversampling", 1 }, "Oversampling", juce::StringArray { "Off", "2x", "4x", "8x" }, 0));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "osPhase", 1 }, "Oversampling filter", juce::StringArray { "Linear", "Minimum" }, 0));
    layout.add (toggle ("feedback", "Feedback detection", false));
    layout.add (fancy::percentParameter ("linkAmount", "Link amount", 100.0f));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "releaseCurve", 1 }, "Release curve", juce::StringArray { "Exponential", "Linear" }, 0));
    layout.add (toggle ("attack90", "Attack = 90 % rise", false));

    layout.add (fancy::levelParameter ("output", "Output", -24.0f, 12.0f, 0.0f, -100.0f));
    layout.add (toggle ("bypass", "Bypass", false));

    // Phase 3 Q2.5, appended so no ID or index moves (docs/comp.md section 7). The defaults
    // leave the sound as it was.
    layout.add (std::make_unique<Choice> (juce::ParameterID { "charType", 1 }, "Character", juce::StringArray { "Off", "Warm", "Bright" }, 0));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "charPos", 1 }, "Character position", juce::StringArray { "Pre", "Post" }, 1));
    layout.add (gainParameter ("charDrive", "Drive", 0.0f, 24.0f, 6.0f));

    layout.add (toggle ("up", "Upward", false));
    layout.add (fancy::levelParameter ("upThr", "Up threshold", -80.0f, 0.0f, -40.0f, -100.0f));
    layout.add (fancy::floatParameter (
        "upRatio", "Up ratio", fancy::logRange (1.0f, 10.0f, 0.01f), 2.0f,
        juce::AudioParameterFloatAttributes {}
            .withStringFromValueFunction ([] (float value, int) { return "1:" + fancy::formatFixed (value, 1); })
            .withValueFromStringFunction ([] (const juce::String& text) { return upRatioFromText (text); })));
    layout.add (gainParameter ("upLift", "Max lift", 0.0f, 30.0f, 12.0f));
    layout.add (fancy::levelParameter ("upFloor", "Floor", -100.0f, -40.0f, -70.0f, -200.0f));

    layout.add (toggle ("autoThr", "Auto threshold", false));

    // Phase 4 Wave 2 (user, 23 November 2026): every band's Freq covers 20 Hz to 20 kHz, so any
    // band can take any Type. States store hertz, so saved projects keep their frequencies.
    layout.add (hzParameter ("scLowFreq", "SC low freq", 20.0f, 20000.0f, 100.0f));
    layout.add (gainParameter ("scLowGain", "SC low gain", -18.0f, 18.0f, 0.0f));
    layout.add (hzParameter ("scMidFreq", "SC mid freq", 20.0f, 20000.0f, 1000.0f));
    layout.add (gainParameter ("scMidGain", "SC mid gain", -18.0f, 18.0f, 0.0f));
    layout.add (fancy::floatParameter (
        "scMidQ", "SC mid Q", fancy::logRange (0.3f, 8.0f, 0.01f), 1.0f,
        juce::AudioParameterFloatAttributes {}
            .withStringFromValueFunction ([] (float value, int) { return fancy::formatFixed (value, 2); })
            .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseNumber (text); })));
    layout.add (hzParameter ("scHighFreq", "SC high freq", 20.0f, 20000.0f, 8000.0f));
    layout.add (gainParameter ("scHighGain", "SC high gain", -18.0f, 18.0f, 0.0f));

    // Phase 4 Wave 1, appended (docs/comp.md). Hold 0 and Range Off leave the sound as it was.
    // Phase 6, P6-COMP-S3: new instances hold 10 ms; a state without Hold (before v1.7.0) reads
    // 0 (valueForMissingParameter), and every later state stores its own.
    layout.add (timeParameter ("hold", "Hold", 500.0f, 50.0f, CompProcessor::defaultHoldMs));
    layout.add (fancy::floatParameter (
        "range", "Range", juce::NormalisableRange<float> (1.0f, rangeOffDb, 0.1f), rangeOffDb,
        juce::AudioParameterFloatAttributes {}
            .withLabel ("dB")
            .withStringFromValueFunction ([] (float value, int) { return value >= rangeOffDb - 0.05f ? juce::String ("Off") : fancy::formatFixed (value, 1) + " dB"; })
            .withValueFromStringFunction ([] (const juce::String& text)
                                          { return text.trim().equalsIgnoreCase ("off") ? rangeOffDb : juce::jlimit (1.0f, rangeOffDb, std::abs (fancy::parseNumber (text))); })));

    // Phase 4 Wave 2, appended (docs/comp.md): Host sync's grid and the virtual kick's length.
    layout.add (std::make_unique<Choice> (juce::ParameterID { "syncRate", 1 }, "Sync rate", CompProcessor::syncRateNames(), CompProcessor::defaultSyncRate));
    layout.add (fancy::floatParameter ("syncShape", "Sync shape", juce::NormalisableRange<float> (5.0f, 100.0f, 1.0f), 25.0f,
                                       juce::AudioParameterFloatAttributes {}
                                           .withLabel ("%")
                                           .withStringFromValueFunction ([] (float value, int) { return juce::String (juce::roundToInt (value)) + " %"; })
                                           .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseNumber (text); })));

    // Phase 4 Wave 2, appended (docs/comp.md): Optical mode.
    layout.add (toggle ("optical", "Optical", false));

    // Phase 4 Wave 2, items 13 and 14, appended (docs/comp.md): a Type for bands 1 to 3 (their
    // old shapes by default) and a Q for the two shelves (used only as a Bell), bands 4 to 6
    // (Off by default), the cut slopes and the link mode. The defaults leave the sound as it was.
    const auto qParameter = [] (const juce::String& id, const juce::String& name)
    {
        return fancy::floatParameter (
            id, name, fancy::logRange (0.3f, 8.0f, 0.01f), 1.0f,
            juce::AudioParameterFloatAttributes {}
                .withStringFromValueFunction ([] (float value, int) { return fancy::formatFixed (value, 2); })
                .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseNumber (text); }));
    };

    const auto typeParameter = [] (const juce::String& id, const juce::String& name, int defaultType)
    {
        return std::make_unique<Choice> (juce::ParameterID { id, 1 }, name, CompProcessor::bandTypeNames(), defaultType);
    };

    layout.add (typeParameter ("scLowType", "SC band 1 type", CompDsp::bandLowShelf));
    layout.add (typeParameter ("scMidType", "SC band 2 type", CompDsp::bandBell));
    layout.add (typeParameter ("scHighType", "SC band 3 type", CompDsp::bandHighShelf));
    layout.add (qParameter ("scLowQ", "SC band 1 Q"));
    layout.add (qParameter ("scHighQ", "SC band 3 Q"));

    const float newBandHz[] { 200.0f, 2000.0f, 5000.0f };

    for (int band = 4; band <= 6; ++band)
    {
        const auto id = "sc" + juce::String (band);
        const auto name = "SC band " + juce::String (band) + " ";

        layout.add (typeParameter (id + "Type", name + "type", CompDsp::bandOff));
        layout.add (hzParameter (id + "Freq", name + "freq", 20.0f, 20000.0f, newBandHz[band - 4]));
        layout.add (gainParameter (id + "Gain", name + "gain", -18.0f, 18.0f, 0.0f));
        layout.add (qParameter (id + "Q", name + "Q"));
    }

    const juce::StringArray slopes { "12 dB", "24 dB", "48 dB" };
    layout.add (std::make_unique<Choice> (juce::ParameterID { "hpSlope", 1 }, "Highpass slope", slopes, 0));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "lpSlope", 1 }, "Lowpass slope", slopes, 0));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "linkMode", 1 }, "Link mode", juce::StringArray { "Stereo", "Mid/Side", "M>S", "S>M" }, 0));

    // Phase 6, P6-COMP-S5 (docs/phase6-design/comp.md), appended: Character's drive follows the
    // gain reduction. 0 % is the sound as it was.
    layout.add (fancy::percentParameter ("charFollow", "Follow GR", 0.0f));

    return layout;
}

std::vector<fancy::FactoryPreset> createPresets()
{
    std::vector<fancy::FactoryPreset> presets {
        { "Default", {} },
        { "Gentle Glue", { { "threshold", -18.0f }, { "ratio", 2.0f }, { "knee", 6.0f }, { "attack", 30.0f }, { "release", 300.0f }, { "makeup", 1.0f } } },
        { "Vocal Control", { { "threshold", -20.0f }, { "ratio", 4.0f }, { "knee", 3.0f }, { "attack", 5.0f }, { "release", 120.0f }, { "makeup", 1.0f } } },
        { "Drum Punch", { { "threshold", -16.0f }, { "ratio", 4.0f }, { "attack", 25.0f }, { "release", 100.0f }, { "rms", 0.0f }, { "highpass", 80.0f } } },
        { "Parallel Crush", { { "threshold", -36.0f }, { "ratio", 10.0f }, { "attack", 1.0f }, { "release", 80.0f }, { "wet", -6.0f }, { "dry", 0.0f }, { "makeup", 1.0f } } },
        { "Brickwall", { { "threshold", -6.0f }, { "ratio", (float) CompDsp::infiniteRatio }, { "attack", 0.5f }, { "release", 80.0f }, { "precomp", 2.0f }, { "rms", 0.0f }, { "limit", 1.0f } } },

        // Phase 3 Q2.5.
        { "Warm Bus", { { "threshold", -18.0f }, { "ratio", 2.0f }, { "knee", 6.0f }, { "attack", 30.0f }, { "release", 300.0f }, { "makeup", 1.0f },
                        { "charType", 1.0f }, { "charPos", 1.0f }, { "charDrive", 6.0f } } },
        { "Upward Vocal", { { "threshold", -20.0f }, { "ratio", 3.0f }, { "knee", 3.0f }, { "attack", 5.0f }, { "release", 120.0f }, { "makeup", 1.0f },
                            { "up", 1.0f }, { "upThr", -40.0f }, { "upRatio", 3.0f }, { "upLift", 12.0f }, { "upFloor", -70.0f } } },
        { "Level Rider", { { "threshold", -18.0f }, { "ratio", 2.0f }, { "knee", 6.0f }, { "attack", 20.0f }, { "release", 250.0f }, { "auto", 1.0f },
                           { "autoThr", 1.0f }, { "up", 1.0f }, { "upThr", -30.0f }, { "upRatio", 2.0f }, { "upLift", 9.0f } } },

        // Phase 6 round 2 (P6-COMP-S6).
        { "Clean Bus", { { "threshold", -18.0f }, { "ratio", 2.0f }, { "attack", 10.0f }, { "release", 200.0f }, { "auto", 1.0f }, { "highpass", 90.0f }, { "makeup", 1.0f } } },
        { "Feedback Glue", { { "threshold", -20.0f }, { "ratio", 3.0f }, { "knee", 12.0f }, { "attack", 10.0f }, { "release", 300.0f }, { "feedback", 1.0f }, { "makeup", 1.0f } } },
        { "Opto Vocal", { { "threshold", -22.0f }, { "ratio", 3.0f }, { "attack", 10.0f }, { "release", 300.0f }, { "optical", 1.0f }, { "makeup", 1.0f } } },
        { "Grit Vocal", { { "threshold", -24.0f }, { "ratio", 8.0f }, { "attack", 0.5f }, { "release", 60.0f },
                          { "charType", 2.0f }, { "charPos", 1.0f }, { "charDrive", 6.0f }, { "charFollow", 100.0f }, { "makeup", 1.0f } } },
    };

    // Phase 3 Q2.1: the preset browser's categories.
    fancy::setCategories (presets, {
        { "Gentle Glue", "Bus" },
        { "Vocal Control", "Vocals" },
        { "Drum Punch", "Drums" },
        { "Parallel Crush", "Drums" },
        { "Brickwall", "Limiting" },
        { "Warm Bus", "Bus" },
        { "Upward Vocal", "Vocals" },
        { "Level Rider", "Bus" },
        { "Clean Bus", "Bus" },
        { "Feedback Glue", "Bus" },
        { "Opto Vocal", "Vocals" },
        { "Grit Vocal", "Vocals" },
    });

    return presets;
}
} // namespace

CompProcessor::CompProcessor()
    : FancyProcessor ("Soul Comp", "FancyComp",
                      BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false),
                      createLayout(), createPresets(), CompDsp::latestDspRevision)
{
}

float CompProcessor::read (const char* id)
{
    return getApvts().getRawParameterValue (id)->load (std::memory_order_relaxed);
}

bool CompProcessor::isOn (const char* id)
{
    return read (id) >= 0.5f;
}

CompDsp::Targets CompProcessor::readTargets()
{
    CompDsp::Targets targets;
    targets.thresholdDb = (double) read ("threshold");
    targets.ratio = (double) read ("ratio");
    targets.kneeDb = (double) read ("knee");
    targets.attackMs = (double) read ("attack");
    targets.releaseMs = (double) read ("release");
    targets.preCompMs = (double) read ("precomp");
    targets.rmsMs = (double) read ("rms");
    targets.lowpassHz = (double) read ("lowpass");
    targets.highpassHz = (double) read ("highpass");
    targets.wetGain = fancy::levelToGain (read ("wet"), mixFloorDb);
    targets.dryGain = fancy::levelToGain (read ("dry"), mixFloorDb);
    targets.outputGain = fancy::dbToGain ((double) read ("output"));
    targets.linkAmount = (double) read ("linkAmount") * 0.01;
    targets.detector = juce::roundToInt (read ("detector"));
    targets.oversampling = juce::roundToInt (read ("oversampling"));
    targets.weirdKnee = isOn ("weird");
    targets.classic = isOn ("classic");
    targets.autoRelease = isOn ("auto");
    targets.linearRelease = isOn ("releaseCurve");
    targets.attack90 = isOn ("attack90");
    targets.optical = isOn ("optical"); // Phase 4 Wave 2
    targets.minimumPhase = isOn ("osPhase");
    targets.linkChannels = isOn ("link");
    targets.feedback = isOn ("feedback");
    targets.autoMakeup = isOn ("makeup");
    // Two listens share the switch (Phase 4 Wave 1): 0 Preview filter, 1 Listen to removed.
    const auto listening = isListening();
    targets.previewFilter = listening && getListenTarget() == 0;
    targets.listenRemoved = listening && getListenTarget() == 1;
    targets.limitOutput = isOn ("limit");
    targets.bypass = isOn ("bypass");

    targets.character = juce::roundToInt (read ("charType"));
    targets.characterPost = isOn ("charPos");
    targets.driveDb = (double) read ("charDrive");
    targets.characterFollow = (double) read ("charFollow") * 0.01; // Phase 6, P6-COMP-S5
    targets.upward = isOn ("up");
    targets.upThresholdDb = (double) read ("upThr");
    targets.upRatio = (double) read ("upRatio");
    targets.maxLiftDb = (double) read ("upLift");
    targets.floorDb = (double) read ("upFloor");
    targets.autoThreshold = isOn ("autoThr");

    // Phase 4 Wave 2: six bands. A shelf's Q is Butterworth's, as before; a Bell uses its Q.
    for (size_t b = 0; b < (size_t) CompDsp::numDetectorBands; ++b)
    {
        const auto& ids = bandIds ((int) b);
        const auto type = juce::roundToInt (read (ids.type));

        targets.eqTypes[b] = type;
        targets.eq[b].frequencyHz = (double) read (ids.frequency);
        targets.eq[b].gainDb = (double) read (ids.gain);
        targets.eq[b].q = type == CompDsp::bandBell ? (double) read (ids.q) : 0.70710678118654752;
    }

    targets.highPassSlope = juce::roundToInt (read ("hpSlope"));
    targets.lowPassSlope = juce::roundToInt (read ("lpSlope"));
    targets.linkMode = juce::roundToInt (read ("linkMode"));

    targets.holdMs = (double) read ("hold");
    const auto range = read ("range");
    targets.rangeDb = range >= rangeOffDb - 0.05f ? 0.0 : (double) range;

    // Phase 4 Wave 2.
    targets.syncStepBeats = syncStepBeats (juce::roundToInt (read ("syncRate")));
    targets.syncShape = juce::jlimit (0.05, 1.0, (double) read ("syncShape") * 0.01);

    // Phase 6 (P6-CORE-1): the engine this instance runs; a project keeps the one it was saved with.
    targets.dspRevision = getDspRevision();
    return targets;
}

void CompProcessor::prepareAudio (double sampleRate, int)
{
    dsp.prepare (sampleRate);
    dsp.snapToTargets (readTargets());
    setLatencySamples (dsp.getLatencySamples());
}

void CompProcessor::reset()
{
    dsp.reset();
}

bool CompProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();

    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    if (out != layouts.getMainInputChannelSet())
        return false;

    const auto sidechain = layouts.getChannelSet (true, 1);

    return sidechain.isDisabled()
        || sidechain == juce::AudioChannelSet::mono()
        || sidechain == juce::AudioChannelSet::stereo();
}

void CompProcessor::processAudio (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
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

    inputMeter.push (main, numChannels, numSamples);

    const auto targets = readTargets();
    const auto sidechainChosen = targets.detector >= CompDsp::sideLR && targets.detector <= CompDsp::sideR;
    sidechainWatch.update (main, numChannels, sidechainBuffer.getArrayOfReadPointers(), numSidechain, numSamples, getSampleRate(), sidechainChosen);

    dsp.setTargets (targets);
    dsp.setTransport (readTransport());
    dsp.process (main, numChannels, sidechainBuffer.getArrayOfReadPointers(), numSidechain, numSamples);

    outputMeter.push (main, numChannels, numSamples);

    if (getLatencySamples() != dsp.getLatencySamples())
        setLatencySamples (dsp.getLatencySamples());
}

// Phase 4 Wave 2: the detector bands' Type choices and parameter IDs.
const juce::StringArray& CompProcessor::bandTypeNames()
{
    static const juce::StringArray names { "Off", "Low shelf", "Bell", "High shelf" };
    return names;
}

const CompProcessor::BandIds& CompProcessor::bandIds (int band) noexcept
{
    static const BandIds ids[CompDsp::numDetectorBands] {
        { "scLowType", "scLowFreq", "scLowGain", "scLowQ" },
        { "scMidType", "scMidFreq", "scMidGain", "scMidQ" },
        { "scHighType", "scHighFreq", "scHighGain", "scHighQ" },
        { "sc4Type", "sc4Freq", "sc4Gain", "sc4Q" },
        { "sc5Type", "sc5Freq", "sc5Gain", "sc5Q" },
        { "sc6Type", "sc6Freq", "sc6Gain", "sc6Q" },
    };

    return ids[juce::jlimit (0, CompDsp::numDetectorBands - 1, band)];
}

// The host's position, for the history's beat and bar lines. Stopped or unknown, none.
// Phase 4 Wave 2: each of 1/1 to 1/16, then dotted, then triplet.
const juce::StringArray& CompProcessor::syncRateNames()
{
    static const juce::StringArray names = []
    {
        juce::StringArray list;

        for (const auto* note : { "1/1", "1/2", "1/4", "1/8", "1/16" })
            for (const auto* feel : { "", " dotted", " triplet" })
                list.add (juce::String (note) + feel);

        return list;
    }();

    return names;
}

double CompProcessor::syncStepBeats (int index) noexcept
{
    const auto note = juce::jlimit (0, 14, index) / 3, feel = juce::jlimit (0, 14, index) % 3;
    const auto beats = 4.0 / (double) (1 << note);
    return beats * (feel == 1 ? 1.5 : feel == 2 ? 2.0 / 3.0 : 1.0);
}

CompDsp::Transport CompProcessor::readTransport()
{
    CompDsp::Transport transport;

    if (auto* playHead = getPlayHead())
    {
        if (const auto position = playHead->getPosition())
        {
            transport.playing = position->getIsPlaying();

            if (const auto ppq = position->getPpqPosition())
                transport.ppq = *ppq;
            else
                transport.playing = false;

            if (const auto bpm = position->getBpm())
                transport.bpm = *bpm;

            if (const auto barStart = position->getPpqPositionOfLastBarStart())
                transport.barStartPpq = *barStart;

            if (const auto signature = position->getTimeSignature())
            {
                transport.numerator = signature->numerator;
                transport.denominator = signature->denominator;
            }
        }
    }

    return transport;
}

juce::AudioProcessorEditor* CompProcessor::createEditor()
{
    return new CompEditor (*this);
}
