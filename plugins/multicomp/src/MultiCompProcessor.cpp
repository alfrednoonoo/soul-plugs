#include "MultiCompProcessor.h"
#include "MultiCompEditor.h"

#include <fancy/plugin/ParamHelpers.h>

#include <cmath>

using multicomp::maxBands;

namespace
{
constexpr float mixFloorDb = -60.0f;
constexpr int designIntervalMs = 30;

// The parameters Link bands moves together.
const char* const linkedSuffixes[] { "thr", "ratio", "att", "rel", "gain", "uthr" };

// Every parameter of a band except its top frequency, which belongs to the crossover.
const char* const bandSuffixes[] { "on", "solo", "thr", "ratio", "knee", "att", "rel", "rms", "gain", "mk", "ar", "fb", "sc",
                                   "up", "uthr", "uratio", "lift", "floor", "chan", "mute",
                                   "look", "dhp", "dlp", "tilt",    // Phase 4 Wave 2
                                   "crest", "adapt", "opto" };      // Phase 6 round 2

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
            .withStringFromValueFunction ([] (float value, int) { return (value < 100.0f ? fancy::formatFixed (value, 1) : juce::String (juce::roundToInt (value))) + " ms"; })
            .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseMs (text); }));
}

juce::String ratioText (float ratio)
{
    return ratio >= (float) MultiCompDsp::infiniteRatio ? juce::String ("inf:1") : fancy::formatFixed (ratio, 1) + ":1";
}

juce::String signedDb (float db)
{
    return (db > 0.0f ? "+" : "") + fancy::formatFixed (db, 1) + " dB";
}

// "2", "1:2" and "1:2.0" are all 1:2. "2:1" is read the same way, since only lifting is possible.
float upRatioFromText (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text.trim(), ":", "");
    const auto value = parts.size() >= 2 ? juce::jmax (fancy::parseNumber (parts[0]), fancy::parseNumber (parts[1])) : fancy::parseNumber (text);
    return juce::jlimit (1.0f, 10.0f, value);
}

fancy::FancyProcessor::Layout createLayout (const fancy::SwitchableFrequencyParameter::Flag& logScale)
{
    using Bool = juce::AudioParameterBool;
    using Choice = juce::AudioParameterChoice;
    using BoolAttributes = juce::AudioParameterBoolAttributes;
    using FloatAttributes = juce::AudioParameterFloatAttributes;

    fancy::FancyProcessor::Layout layout;

    const auto toggle = [] (const juce::String& id, const juce::String& name, bool defaultValue)
    {
        return std::make_unique<Bool> (juce::ParameterID { id, 1 }, name, defaultValue);
    };

    const auto option = [] (const char* id, const char* name, bool defaultValue)
    {
        return std::make_unique<Bool> (juce::ParameterID { id, 1 }, name, defaultValue, BoolAttributes {}.withAutomatable (false));
    };

    constexpr float defaultTops[] { 120.0f, 1200.0f, 6000.0f, 8000.0f, 10000.0f, 12000.0f, 15000.0f, 20000.0f };

    // Phase 6 round 2 (P6-MULTICOMP-S5): default times that follow the band. Saved projects and
    // presets keep their stored times; valueForMissingParameter keeps 10 and 120 for any without.
    constexpr float defaultAttacks[] { 20.0f, 10.0f, 5.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f };
    constexpr float defaultReleases[] { 200.0f, 120.0f, 100.0f, 60.0f, 60.0f, 60.0f, 60.0f, 60.0f };

    for (int band = 0; band < maxBands; ++band)
    {
        const auto prefix = "Band " + juce::String (band + 1) + " ";
        const auto id = [band] (const char* suffix) { return MultiCompProcessor::id (band, suffix); };

        layout.add (toggle (id ("on"), prefix + "Active", true));
        layout.add (toggle (id ("solo"), prefix + "Solo", false));

        layout.add (std::make_unique<fancy::SwitchableFrequencyParameter> (id ("top"), prefix + "Top frequency", logScale,
                                                                           (float) multicomp::lowestHz, (float) multicomp::highestHz, defaultTops[band]));

        layout.add (fancy::levelParameter (id ("thr"), prefix + "Threshold", -60.0f, 0.0f, 0.0f, -100.0f));

        layout.add (fancy::floatParameter (
            id ("ratio"), prefix + "Ratio", fancy::logRange (0.5f, (float) MultiCompDsp::infiniteRatio, 0.01f), 2.0f,
            FloatAttributes {}
                .withStringFromValueFunction ([] (float value, int) { return ratioText (value); })
                .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseExpansionRatio (text, (float) MultiCompDsp::infiniteRatio); })));

        layout.add (fancy::floatParameter (
            id ("knee"), prefix + "Knee", skewedRange (24.0f, 0.1f, 6.0f), 6.0f,
            FloatAttributes {}
                .withLabel ("dB")
                .withStringFromValueFunction ([] (float value, int) { return fancy::formatFixed (value, 1) + " dB"; })
                .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseNumber (text); })));

        layout.add (timeParameter (id ("att"), prefix + "Attack", 500.0f, 30.0f, defaultAttacks[band]));
        layout.add (timeParameter (id ("rel"), prefix + "Release", 5000.0f, 300.0f, defaultReleases[band]));
        layout.add (timeParameter (id ("rms"), prefix + "RMS size", 250.0f, 30.0f, 5.0f));

        layout.add (fancy::floatParameter (
            id ("gain"), prefix + "Gain", juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
            FloatAttributes {}
                .withLabel ("dB")
                .withStringFromValueFunction ([] (float value, int) { return signedDb (value); })
                .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseNumber (text); })));

        layout.add (toggle (id ("mk"), prefix + "Auto make-up", false));
        layout.add (toggle (id ("ar"), prefix + "Auto release", true));
        layout.add (toggle (id ("fb"), prefix + "Feedback detect", false));
        layout.add (toggle (id ("sc"), prefix + "Sidechain", false));
    }

    layout.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { "bands", 1 }, "Bands", 1, maxBands, 4,
                                                           juce::AudioParameterIntAttributes {}.withAutomatable (false)));

    layout.add (std::make_unique<Choice> (
        juce::ParameterID { "detector", 1 }, "Detector",
        juce::StringArray { "Main input L+R", "Main L", "Main R", "Sidechain L+R", "Sidechain L", "Sidechain R" }, 0));

    const auto dot = juce::String::charToString (0x00b7);

    layout.add (std::make_unique<Choice> (
        juce::ParameterID { "crossover", 1 }, "Crossover",
        juce::StringArray { "LR 24 dB " + dot + " Min phase", "LR 48 dB " + dot + " Min phase", "Linear phase",
                            // Phase 4 Wave 2 (docs/multicomp.md), appended.
                            "Dynamic phase" },
        // Phase 6 round 2 (P6-MULTICOMP-S3): new instances start on Dynamic phase. Saved projects
        // keep their stored choice; valueForMissingParameter keeps LR 24 for any without one.
        3));

    layout.add (toggle ("link", "Link bands", false));
    layout.add (toggle ("limit", "Limit output", false));
    layout.add (toggle ("attack90", "Attack = 90 % rise", false));

    layout.add (fancy::levelParameter ("wet", "Wet", mixFloorDb, 12.0f, 0.0f, mixFloorDb));
    layout.add (fancy::levelParameter ("dry", "Dry", mixFloorDb, 12.0f, mixFloorDb, mixFloorDb));
    layout.add (fancy::levelParameter ("output", "Output", -24.0f, 12.0f, 0.0f, -100.0f));

    // A meta parameter: switching it moves every band's frequency to a new 0-1 position, which an
    // Audio Unit host must be told (auval, docs/mac.md step 3). Mac only, so Windows is as released.
   #if JUCE_MAC
    constexpr bool logFreqIsMeta = true;
   #else
    constexpr bool logFreqIsMeta = false;
   #endif
    layout.add (std::make_unique<Bool> (juce::ParameterID { "logFreq", 1 }, "Log-scale automated freq.", true,
                                        BoolAttributes {}.withAutomatable (false).withMeta (logFreqIsMeta)));
    layout.add (option ("showSpectrum", "Show spectrum", true));
    layout.add (option ("showGrid", "Show grid", true));

    layout.add (toggle ("bypass", "Bypass", false));

    // Phase 2.1 U, appended after everything above so no ID or index moves. Upward is off and
    // Depth and Time are at 100 %, which leaves every band as it was.
    for (int band = 0; band < maxBands; ++band)
    {
        const auto prefix = "Band " + juce::String (band + 1) + " ";
        const auto id = [band] (const char* suffix) { return MultiCompProcessor::id (band, suffix); };

        layout.add (toggle (id ("up"), prefix + "Upward", false));
        layout.add (fancy::levelParameter (id ("uthr"), prefix + "Up threshold", -80.0f, 0.0f, -40.0f, -100.0f));
        layout.add (fancy::floatParameter (
            id ("uratio"), prefix + "Up ratio", fancy::logRange (1.0f, 10.0f, 0.01f), 2.0f,
            FloatAttributes {}
                .withStringFromValueFunction ([] (float value, int) { return "1:" + fancy::formatFixed (value, 1); })
                .withValueFromStringFunction ([] (const juce::String& text) { return upRatioFromText (text); })));
        layout.add (fancy::floatParameter (
            id ("lift"), prefix + "Max lift", juce::NormalisableRange<float> (0.0f, 30.0f, 0.1f), 12.0f,
            FloatAttributes {}
                .withLabel ("dB")
                .withStringFromValueFunction ([] (float value, int) { return signedDb (value); })
                .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseNumber (text); })));
        layout.add (fancy::levelParameter (id ("floor"), prefix + "Floor", -100.0f, -40.0f, -70.0f, -200.0f));
    }

    layout.add (fancy::floatParameter (
        "depth", "Depth", juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
        FloatAttributes {}
            .withLabel ("%")
            .withStringFromValueFunction ([] (float value, int) { return juce::String (juce::roundToInt (value)) + " %"; })
            .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseNumber (text); })));

    juce::NormalisableRange<float> timeRange (10.0f, 1000.0f, 1.0f);
    timeRange.setSkewForCentre (100.0f);

    layout.add (fancy::floatParameter (
        "time", "Time", timeRange, 100.0f,
        FloatAttributes {}
            .withLabel ("%")
            .withStringFromValueFunction ([] (float value, int) { return juce::String (juce::roundToInt (value)) + " %"; })
            .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseNumber (text); })));

    // Phase 3 Q2.6, appended so nothing moves (docs/multicomp.md).
    for (int band = 0; band < maxBands; ++band)
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { MultiCompProcessor::id (band, "chan"), 1 },
                                                                  "Band " + juce::String (band + 1) + " Channel",
                                                                  juce::StringArray { "Stereo", "Left", "Right", "Mid", "Side" }, 0));

    layout.add (fancy::floatParameter (
        "lookahead", "Lookahead", juce::NormalisableRange<float> (0.0f, (float) MultiCompDsp::maxLookaheadMs, 0.1f), 0.0f,
        FloatAttributes {}
            .withLabel ("ms")
            .withStringFromValueFunction ([] (float value, int) { return fancy::formatFixed (value, 1) + " ms"; })
            .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseMs (text); })));

    // Phase 4 Wave 1 (docs/multicomp.md), appended: a band's mute, off by default.
    for (int band = 0; band < multicomp::maxBands; ++band)
        layout.add (std::make_unique<Bool> (juce::ParameterID { MultiCompProcessor::id (band, "mute"), 1 },
                                            "Band " + juce::String (band + 1) + " Mute", false));

    // Phase 4 Wave 2, items 23 to 25 (docs/multicomp.md), appended. A state saved before them
    // takes each band's Look from its Lookahead and each slope from its Crossover
    // (MultiCompProcessor::migrateParameters), so it renders as it was saved.
    for (int band = 0; band < maxBands; ++band)
    {
        const auto prefix = "Band " + juce::String (band + 1) + " ";
        const auto id = [band] (const char* suffix) { return MultiCompProcessor::id (band, suffix); };

        layout.add (fancy::floatParameter (
            id ("look"), prefix + "Lookahead", juce::NormalisableRange<float> (0.0f, (float) MultiCompDsp::maxLookaheadMs, 0.1f), 0.0f,
            FloatAttributes {}
                .withLabel ("ms")
                .withStringFromValueFunction ([] (float value, int) { return fancy::formatFixed (value, 1) + " ms"; })
                .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseMs (text); })));

        // At the end of its travel each filter is Off and isn't run: HP at 20 Hz, LP at 20 kHz.
        const auto hpOff = (float) MultiCompDsp::detectorOffHpHz, lpOff = (float) MultiCompDsp::detectorOffLpHz;

        layout.add (fancy::floatParameter (
            id ("dhp"), prefix + "Detector HP", fancy::logRange (hpOff, lpOff, 0.1f), hpOff,
            FloatAttributes {}
                .withLabel ("Hz")
                .withStringFromValueFunction ([hpOff] (float value, int) { return value <= hpOff ? juce::String ("Off") : fancy::formatHz (value); })
                .withValueFromStringFunction ([hpOff] (const juce::String& text) { return text.trim().startsWithIgnoreCase ("off") ? hpOff : fancy::parseHz (text); })));

        layout.add (fancy::floatParameter (
            id ("dlp"), prefix + "Detector LP", fancy::logRange (hpOff, lpOff, 0.1f), lpOff,
            FloatAttributes {}
                .withLabel ("Hz")
                .withStringFromValueFunction ([lpOff] (float value, int) { return value >= lpOff ? juce::String ("Off") : fancy::formatHz (value); })
                .withValueFromStringFunction ([lpOff] (const juce::String& text) { return text.trim().startsWithIgnoreCase ("off") ? lpOff : fancy::parseHz (text); })));

        layout.add (fancy::floatParameter (
            id ("tilt"), prefix + "Detector tilt", juce::NormalisableRange<float> (-(float) MultiCompDsp::maxTilt, (float) MultiCompDsp::maxTilt, 0.1f), 0.0f,
            FloatAttributes {}
                .withLabel ("dB/oct")
                .withStringFromValueFunction ([] (float value, int) { return (value > 0.0f ? "+" : "") + fancy::formatFixed (value, 1) + " dB/oct"; })
                .withValueFromStringFunction ([] (const juce::String& text) { return fancy::parseNumber (text); })));
    }

    for (int crossover = 0; crossover < multicomp::maxCrossovers; ++crossover)
        layout.add (std::make_unique<Choice> (juce::ParameterID { MultiCompProcessor::slopeId (crossover), 1 },
                                              "Crossover " + juce::String (crossover + 1) + " slope",
                                              juce::StringArray { "LR 24 dB/oct", "LR 48 dB/oct" }, 0));

    // Phase 6 round 2 (docs/phase6-design/multicomp.md, S6 to S8), appended per band: Crest (Off at
    // the top), Adaptive and the Detector. Off, 0 and Normal are the band as it was.
    for (int band = 0; band < maxBands; ++band)
    {
        const auto prefix = "Band " + juce::String (band + 1) + " ";
        const auto id = [band] (const char* suffix) { return MultiCompProcessor::id (band, suffix); };
        const auto off = (float) MultiCompDsp::crestOffDb;

        layout.add (fancy::floatParameter (
            id ("crest"), prefix + "Crest", juce::NormalisableRange<float> (0.0f, off, 0.1f), off,
            FloatAttributes {}
                .withLabel ("dB")
                .withStringFromValueFunction ([off] (float value, int) { return value >= off ? juce::String ("Off") : fancy::formatFixed (value, 1) + " dB"; })
                .withValueFromStringFunction ([off] (const juce::String& text) { return text.trim().startsWithIgnoreCase ("off") ? off : juce::jlimit (0.0f, off, fancy::parseNumber (text)); })));

        layout.add (fancy::percentParameter (id ("adapt"), prefix + "Adaptive", 0.0f));
        layout.add (std::make_unique<Choice> (juce::ParameterID { id ("opto"), 1 }, prefix + "Detector", juce::StringArray { "Normal", "Optical" }, 0));
    }

    return layout;
}

std::vector<fancy::FactoryPreset> createPresets()
{
    using Values = std::vector<std::pair<juce::String, float>>;

    const auto everyBand = [] (std::initializer_list<std::pair<const char*, float>> values)
    {
        Values result;

        for (int band = 0; band < 4; ++band)
            for (const auto& [suffix, value] : values)
                result.emplace_back (MultiCompProcessor::id (band, suffix), value);

        return result;
    };

    const auto with = [] (Values values, std::initializer_list<std::pair<const char*, float>> extra)
    {
        for (const auto& [id, value] : extra)
            values.emplace_back (id, value);

        return values;
    };

    std::vector<fancy::FactoryPreset> presets {
        { "Default", {} },
        { "Gentle Glue", everyBand ({ { "thr", -24.0f }, { "ratio", 1.5f }, { "knee", 12.0f }, { "att", 30.0f }, { "rel", 200.0f }, { "mk", 1.0f } }) },
        { "Drum Bus", with (everyBand ({ { "thr", -20.0f }, { "ratio", 3.0f }, { "att", 15.0f }, { "rel", 120.0f } }),
                            { { "b1thr", -24.0f }, { "b1att", 30.0f }, { "b4thr", -28.0f }, { "b4ratio", 2.0f } }) },
        { "Vocal Smoother", with (everyBand ({ { "thr", -26.0f }, { "ratio", 2.5f }, { "att", 8.0f }, { "rel", 90.0f } }),
                                  { { "b1ratio", 1.0f }, { "b1top", 200.0f }, { "b2top", 2000.0f }, { "b3top", 7000.0f }, { "b4thr", -34.0f }, { "b4ratio", 4.0f } }) },
        { "Master Linear", with (everyBand ({ { "thr", -14.0f }, { "ratio", 1.5f }, { "knee", 12.0f }, { "att", 40.0f }, { "rel", 300.0f }, { "mk", 1.0f } }),
                                 { { "crossover", 2.0f } }) },
        { "Multiband Limiter", with (everyBand ({ { "thr", -6.0f }, { "ratio", (float) MultiCompDsp::infiniteRatio }, { "knee", 0.0f }, { "att", 0.0f }, { "rel", 80.0f }, { "rms", 0.0f } }),
                                     { { "limit", 1.0f } }) },
        // Phase 2.1 U: heavy upward and downward multiband compression.
        { "Big squash", with (everyBand ({ { "thr", -18.0f }, { "ratio", 4.0f }, { "att", 3.0f }, { "rel", 200.0f }, { "ar", 0.0f },
                                           { "up", 1.0f }, { "uthr", -40.0f }, { "uratio", 4.0f }, { "lift", 18.0f }, { "floor", -70.0f } }),
                              { { "bands", 3.0f }, { "b1top", 88.0f }, { "b2top", 2500.0f }, { "depth", 100.0f } }) },

        // Phase 3 Q2.6.
        // Phase 4 Wave 2: each band's Look, which is what sets the lookahead now.
        { "Lookahead Glue", with (everyBand ({ { "thr", -20.0f }, { "ratio", 2.0f }, { "knee", 9.0f }, { "att", 5.0f }, { "rel", 150.0f }, { "mk", 1.0f },
                                               { "look", 2.0f } }),
                                  { { "lookahead", 2.0f } }) },
        { "Mid/Side Master", with (everyBand ({ { "thr", -18.0f }, { "ratio", 1.5f }, { "knee", 12.0f }, { "att", 30.0f }, { "rel", 250.0f } }),
                                   { { "b1chan", 3.0f }, { "b1thr", -20.0f }, { "b1ratio", 2.0f },
                                     { "b4chan", 4.0f }, { "b4thr", -26.0f }, { "b4ratio", 2.0f } }) },
    };

    // Phase 3 Q2.1: the preset browser's categories.
    fancy::setCategories (presets, {
        { "Gentle Glue", "Bus" },
        { "Drum Bus", "Drums" },
        { "Vocal Smoother", "Vocals" },
        { "Master Linear", "Mastering" },
        { "Multiband Limiter", "Mastering" },
        { "Big squash", "Character" },
        { "Lookahead Glue", "Bus" },
        { "Mid/Side Master", "Mastering" },
    });

    return presets;
}
} // namespace

MultiCompProcessor::MultiCompProcessor()
    : MultiCompProcessor (std::make_shared<std::atomic<bool>> (true))
{
}

MultiCompProcessor::MultiCompProcessor (SharedFlag logScaleFlag)
    : FancyProcessor ("Soul MultiComp", "FancyMultiComp",
                      BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false),
                      createLayout (logScaleFlag), createPresets(), MultiCompDsp::latestDspRevision),
      logScale (std::move (logScaleFlag)),
      designThread (*this)
{
    auto& apvts = getApvts();

    for (int band = 0; band < maxBands; ++band)
    {
        const auto value = [&] (const char* suffix) { return apvts.getRawParameterValue (id (band, suffix)); };

        bandValues[(size_t) band] = { value ("on"), value ("solo"), value ("top"), value ("thr"), value ("ratio"), value ("knee"), value ("att"),
                                      value ("rel"), value ("rms"), value ("gain"), value ("mk"), value ("ar"), value ("fb"), value ("sc") };

        upwardValues[(size_t) band] = { value ("up"), value ("uthr"), value ("uratio"), value ("lift"), value ("floor") };
        channelValues[(size_t) band] = value ("chan");
        muteValues[(size_t) band] = value ("mute");
        detectorValues[(size_t) band] = { value ("look"), value ("dhp"), value ("dlp"), value ("tilt") };
        characterValues[(size_t) band] = { value ("crest"), value ("adapt"), value ("opto") };   // Phase 6 round 2

        for (const auto* suffix : linkedSuffixes)
            apvts.getParameter (id (band, suffix))->addListener (this);
    }

    for (int crossover = 0; crossover < multicomp::maxCrossovers; ++crossover)
        slopeValues[(size_t) crossover] = apvts.getRawParameterValue (slopeId (crossover));

    // Phase 4 Wave 2: a person turning Lookahead ("Set all bands") moves every band's Look, and
    // picking LR 24 or LR 48 in the Crossover menu sets every crossover's slope.
    for (const auto* parameterId : { "lookahead", "crossover" })
        apvts.getParameter (parameterId)->addListener (this);

    apvts.addParameterListener ("logFreq", this);
}

MultiCompProcessor::~MultiCompProcessor()
{
    auto& apvts = getApvts();

    apvts.removeParameterListener ("logFreq", this);

    for (const auto* parameterId : { "lookahead", "crossover" })
        apvts.getParameter (parameterId)->removeListener (this);

    for (int band = 0; band < maxBands; ++band)
        for (const auto* suffix : linkedSuffixes)
            apvts.getParameter (id (band, suffix))->removeListener (this);

    designThread.stopThread (2000);
}

void MultiCompProcessor::parameterChanged (const juce::String&, float newValue)
{
    logScale->store (newValue >= 0.5f, std::memory_order_relaxed);

    // Each band keeps its Hz, and the host learns where that now sits in 0-1.
    for (int band = 0; band < maxBands; ++band)
        if (auto* frequency = dynamic_cast<juce::AudioParameterFloat*> (getApvts().getParameter (id (band, "top"))))
            frequency->setValueNotifyingHost (frequency->convertTo0to1 (frequency->get()));
}

void MultiCompProcessor::parameterGestureChanged (int parameterIndex, bool gestureIsStarting)
{
    if (! juce::MessageManager::existsAndIsCurrentThread())
        return;

    if (gestureIsStarting)
    {
        gestureParameter = parameterIndex;
        gestureValue = getParameters()[parameterIndex]->getValue();
    }
    else if (gestureParameter == parameterIndex)
    {
        gestureParameter = -1;
    }
}

void MultiCompProcessor::parameterValueChanged (int parameterIndex, float newValue)
{
    // Automation, presets and state load set each band to its own value, so only a person
    // moving a control counts.
    if (propagating || parameterIndex != gestureParameter || ! juce::MessageManager::existsAndIsCurrentThread())
        return;

    // Phase 4 Wave 2: Set all bands and the Crossover menu.
    if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (getParameters()[parameterIndex]))
    {
        const auto changedId = ranged->getParameterID();

        if (changedId == "lookahead" || changedId == "crossover")
        {
            gestureValue = newValue;
            const auto value = ranged->convertFrom0to1 (newValue);
            const juce::ScopedValueSetter<bool> guard (propagating, true);

            if (changedId == "lookahead")
            {
                for (int band = 0; band < maxBands; ++band)
                    writeLinked (id (band, "look"), value);
            }
            else if (juce::roundToInt (value) <= 1) // LR 24 or LR 48; Linear and Dynamic keep the slopes
            {
                for (int crossover = 0; crossover < multicomp::maxCrossovers; ++crossover)
                    writeLinked (slopeId (crossover), (float) juce::roundToInt (value));
            }

            return;
        }
    }

    const auto delta = newValue - gestureValue;
    gestureValue = newValue;

    if (! isOn ("link") || delta == 0.0f || juce::ModifierKeys::currentModifiers.isAltDown())
        return;

    const auto* changed = dynamic_cast<juce::RangedAudioParameter*> (getParameters()[parameterIndex]);

    if (changed == nullptr)
        return;

    const auto changedId = changed->getParameterID();
    const auto suffix = changedId.substring (2);
    const auto numBands = getNumBands();

    const juce::ScopedValueSetter<bool> guard (propagating, true);

    for (int band = 0; band < numBands; ++band)
    {
        const auto otherId = id (band, suffix.toRawUTF8());

        if (otherId == changedId)
            continue;

        auto& other = *getApvts().getParameter (otherId);

        other.beginChangeGesture();
        other.setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, other.getValue() + delta));
        other.endChangeGesture();
    }
}

float MultiCompProcessor::read (const char* parameterId) const
{
    return const_cast<MultiCompProcessor*> (this)->getApvts().getRawParameterValue (parameterId)->load (std::memory_order_relaxed);
}

bool MultiCompProcessor::isOn (const char* parameterId) const
{
    return read (parameterId) >= 0.5f;
}

int MultiCompProcessor::getNumBands() const
{
    return juce::jlimit (1, maxBands, juce::roundToInt (read ("bands")));
}

MultiCompDsp::BandSpec MultiCompProcessor::readBand (int band) const
{
    const auto& values = bandValues[(size_t) band];

    const auto load = [] (const std::atomic<float>* value) { return value->load (std::memory_order_relaxed); };
    const auto on = [&] (const std::atomic<float>* value) { return load (value) >= 0.5f; };

    MultiCompDsp::BandSpec spec;

    spec.topHz = (double) load (values.top);
    spec.thresholdDb = (double) load (values.threshold);
    spec.ratio = (double) load (values.ratio);
    spec.kneeDb = (double) load (values.knee);
    spec.attackMs = (double) load (values.attack);
    spec.releaseMs = (double) load (values.release);
    spec.rmsMs = (double) load (values.rms);
    spec.gainDb = (double) load (values.gain);
    spec.active = on (values.on);
    spec.solo = on (values.solo);
    spec.mute = muteValues[(size_t) band] != nullptr && muteValues[(size_t) band]->load (std::memory_order_relaxed) >= 0.5f;
    spec.autoMakeup = on (values.makeup);
    spec.autoRelease = on (values.autoRelease);
    spec.feedback = on (values.feedback);
    spec.sidechain = on (values.sidechain);

    const auto& upward = upwardValues[(size_t) band];
    spec.upward = on (upward.on);
    spec.upThresholdDb = (double) load (upward.threshold);
    spec.upRatio = (double) load (upward.ratio);
    spec.maxLiftDb = (double) load (upward.maxLift);
    spec.floorDb = (double) load (upward.floor);

    spec.channel = juce::jlimit (0, 4, juce::roundToInt (load (channelValues[(size_t) band])));

    // Phase 4 Wave 2.
    const auto& detector = detectorValues[(size_t) band];
    spec.lookaheadMs = (double) load (detector.look);
    spec.detectorHpHz = (double) load (detector.hp);
    spec.detectorLpHz = (double) load (detector.lp);
    spec.detectorTilt = (double) load (detector.tilt);

    // Phase 6 round 2.
    const auto& character = characterValues[(size_t) band];
    spec.crestDb = (double) load (character.crest);
    spec.adaptive = (double) load (character.adaptive) * 0.01;
    spec.optical = load (character.optical) >= 0.5f;

    return spec;
}

MultiCompDsp::Targets MultiCompProcessor::readTargets() const
{
    MultiCompDsp::Targets targets;

    for (int band = 0; band < maxBands; ++band)
        targets.bands[(size_t) band] = readBand (band);

    targets.numBands = getNumBands();
    targets.detector = juce::roundToInt (read ("detector"));
    targets.crossover = (multicomp::CrossoverType) juce::jlimit (0, 3, juce::roundToInt (read ("crossover")));
    targets.wetGain = fancy::levelToGain (read ("wet"), mixFloorDb);
    targets.dryGain = fancy::levelToGain (read ("dry"), mixFloorDb);
    targets.outputGain = fancy::dbToGain ((double) read ("output"));
    targets.limitOutput = isOn ("limit");
    targets.attack90 = isOn ("attack90");
    targets.bypass = isOn ("bypass");
    targets.depth = (double) read ("depth") / 100.0;
    targets.time = (double) read ("time") / 100.0;
    targets.lookaheadMs = (double) read ("lookahead"); // unused: every band has its own (Phase 4 Wave 2)

    targets.perCrossoverSlopes = true;

    for (int crossover = 0; crossover < multicomp::maxCrossovers; ++crossover)
        targets.steepSlopes[(size_t) crossover] = slopeValues[(size_t) crossover]->load (std::memory_order_relaxed) >= 0.5f;

    // Phase 6 (P6-CORE-1): the engine this instance runs; a project keeps the one it was saved with.
    targets.dspRevision = getDspRevision();
    return targets;
}

double MultiCompProcessor::bandBottomHz (int band) const
{
    if (band <= 0)
        return multicomp::lowestHz;

    std::array<double, multicomp::maxCrossovers> hz {};
    const auto count = getNumBands() - 1;

    for (int i = 0; i < count; ++i)
        hz[(size_t) i] = readBand (i).topHz;

    multicomp::sanitiseCrossovers (hz.data(), count);

    return hz[(size_t) band - 1];
}

double MultiCompProcessor::bandTopHz (int band) const
{
    return band >= getNumBands() - 1 ? multicomp::highestHz : bandBottomHz (band + 1);
}

void MultiCompProcessor::DesignThread::run()
{
    while (! threadShouldExit())
    {
        // An offline render designs on its own thread, which keeps it repeatable.
        if (! processor.isNonRealtime())
            processor.dsp.updateLinearDesign (processor.readTargets());

        wait (designIntervalMs);
    }
}

void MultiCompProcessor::prepareAudio (double sampleRate, int)
{
    designThread.stopThread (2000);

    dsp.prepare (sampleRate);
    dsp.setSynchronousDesign (isNonRealtime());
    dsp.snapToTargets (readTargets());
    setLatencySamples (dsp.getLatencySamples());

    // Always running, as a host can switch between offline and real time without preparing
    // again. It skips its work while offline, where each block designs in-line.
    designThread.startThread (juce::Thread::Priority::low);
}

bool MultiCompProcessor::waitForBackgroundWork (int timeoutMs)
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

void MultiCompProcessor::releaseResources()
{
    designThread.stopThread (2000);
}

void MultiCompProcessor::reset()
{
    dsp.reset();
}

bool MultiCompProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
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

void MultiCompProcessor::processAudio (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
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

    if (analyzerActive.load (std::memory_order_relaxed))
        analyzerFifo.push (main, numChannels, numSamples);

    // Phase 4 Wave 1: Learn listens to the input.
    if (learnState.load (std::memory_order_relaxed) == learning)
        learnFrom (main, numChannels, numSamples);

    const auto targets = readTargets();
    auto sidechainChosen = targets.detector >= MultiCompDsp::sideLR && targets.detector <= MultiCompDsp::sideR;

    for (int band = 0; band < targets.numBands && band < multicomp::maxBands; ++band)
        sidechainChosen = sidechainChosen || targets.bands[(size_t) band].sidechain;

    sidechainWatch.update (main, numChannels, sidechainBuffer.getArrayOfReadPointers(), numSidechain, numSamples, getSampleRate(), sidechainChosen);

    dsp.setSynchronousDesign (isNonRealtime());
    dsp.setTargets (targets);
    dsp.process (main, numChannels, sidechainBuffer.getArrayOfReadPointers(), numSidechain, numSamples);

    outputMeter.push (main, numChannels, numSamples);

    if (getLatencySamples() != dsp.getLatencySamples())
        setLatencySamples (dsp.getLatencySamples());
}

void MultiCompProcessor::setParameter (const juce::String& parameterId, float value)
{
    auto& parameter = *getApvts().getParameter (parameterId);

    parameter.beginChangeGesture();
    parameter.setValueNotifyingHost (parameter.convertTo0to1 (value));
    parameter.endChangeGesture();
}

// Not a gesture, because rearranging bands isn't a move Link bands should repeat.
// The band operations set parameters without a gesture, so each is marked as a user edit,
// one undo step (Phase 2.1 W.2).
void MultiCompProcessor::writeValue (const juce::String& parameterId, float value)
{
    const UserEdit edit (*this);
    auto& parameter = *getApvts().getParameter (parameterId);
    parameter.setValueNotifyingHost (parameter.convertTo0to1 (value));
}

void MultiCompProcessor::copyBand (int from, int to)
{
    const UserEdit edit (*this);
    for (const auto* suffix : bandSuffixes)
    {
        const auto& source = *getApvts().getParameter (id (from, suffix));
        getApvts().getParameter (id (to, suffix))->setValueNotifyingHost (source.getValue());
    }
}

void MultiCompProcessor::resetBand (int band)
{
    const UserEdit edit (*this);
    for (const auto* suffix : bandSuffixes)
    {
        auto& parameter = *getApvts().getParameter (id (band, suffix));
        parameter.setValueNotifyingHost (parameter.getDefaultValue());
    }

    // Phase 4 Wave 2: Set all bands is a new band's lookahead.
    writeValue (id (band, "look"), read ("lookahead"));
}

void MultiCompProcessor::writeLinked (const juce::String& parameterId, float value)
{
    auto& parameter = *getApvts().getParameter (parameterId);

    parameter.beginChangeGesture();
    parameter.setValueNotifyingHost (parameter.convertTo0to1 (value));
    parameter.endChangeGesture();
}

// Phase 4 Wave 2 (docs/multicomp.md): a state from before items 23 and 25 has one Lookahead and
// one Crossover type. Every band takes that Lookahead as its Look, and every crossover the
// type's slope, so it renders as it was saved.
void MultiCompProcessor::migrateParameters (juce::ValueTree& parameters) const
{
    const auto valueOf = [&parameters] (const juce::String& parameterId, float fallback)
    {
        const auto child = parameters.getChildWithProperty ("id", parameterId);
        return child.isValid() ? (float) (double) child.getProperty ("value") : fallback;
    };

    const auto add = [&parameters] (const juce::String& parameterId, float value)
    {
        juce::ValueTree child ("PARAM");
        child.setProperty ("id", parameterId, nullptr);
        child.setProperty ("value", value, nullptr);
        parameters.appendChild (child, nullptr);
    };

    if (! parameters.getChildWithProperty ("id", id (0, "look")).isValid())
    {
        const auto lookahead = juce::jlimit (0.0f, (float) MultiCompDsp::maxLookaheadMs, valueOf ("lookahead", 0.0f));

        for (int band = 0; band < maxBands; ++band)
            add (id (band, "look"), lookahead);
    }

    if (! parameters.getChildWithProperty ("id", slopeId (0)).isValid())
    {
        const auto steep = juce::roundToInt (valueOf ("crossover", 0.0f)) == (int) multicomp::CrossoverType::lr48;

        for (int crossover = 0; crossover < multicomp::maxCrossovers; ++crossover)
            add (slopeId (crossover), steep ? 1.0f : 0.0f);
    }
}

int MultiCompProcessor::splitBand (int band, double hz)
{
    const UserEdit edit (*this);
    const auto numBands = getNumBands();

    if (numBands >= maxBands)
        return -1;

    const auto bottom = bandBottomHz (band), top = bandTopHz (band);
    const auto lowest = bottom * multicomp::minCrossoverRatio, highest = top / multicomp::minCrossoverRatio;

    if (lowest > highest)
        return -1;

    const auto crossover = juce::jlimit (lowest, highest, hz);

    std::array<float, maxBands> tops {};

    for (int b = 0; b < numBands; ++b)
        tops[(size_t) b] = (float) readBand (b).topHz;

    for (int b = numBands - 1; b > band; --b)
    {
        copyBand (b, b + 1);
        writeValue (id (b + 1, "top"), tops[(size_t) b]);
    }

    // Both halves keep the band's settings, so splitting doesn't change the sound.
    copyBand (band, band + 1);
    writeValue (id (band + 1, "top"), tops[(size_t) band]);
    writeValue (id (band, "top"), (float) crossover);
    writeValue ("bands", (float) (numBands + 1));

    return band + 1;
}

void MultiCompProcessor::removeBand (int band)
{
    const UserEdit edit (*this);
    const auto numBands = getNumBands();

    if (numBands <= 1)
        return;

    std::array<float, maxBands> tops {};

    for (int b = 0; b < numBands; ++b)
        tops[(size_t) b] = (float) readBand (b).topHz;

    for (int b = band; b < numBands - 1; ++b)
    {
        copyBand (b + 1, b);
        writeValue (id (b, "top"), tops[(size_t) b + 1]);
    }

    resetBand (numBands - 1);
    writeValue ("bands", (float) (numBands - 1));
}

void MultiCompProcessor::setCrossover (int crossover, double hz)
{
    const auto lowest = bandBottomHz (crossover) * multicomp::minCrossoverRatio;
    const auto highest = (crossover + 2 >= getNumBands() ? multicomp::highestHz : bandTopHz (crossover + 1) / multicomp::minCrossoverRatio);

    setParameter (id (crossover, "top"), (float) juce::jlimit (juce::jmin (lowest, highest), highest, hz));
}

juce::AudioProcessorEditor* MultiCompProcessor::createEditor()
{
    return new MultiCompEditor (*this);
}

// Learn crossovers (docs/multicomp.md, Phase 4 Wave 1) --------------------------------------

namespace
{
constexpr int learnBands = 30;
constexpr double learnLowestHz = 25.0;
constexpr double learnSeconds = 5.0;
constexpr double thirdOctaveQ = 4.318;

double learnCentreHz (int index) noexcept
{
    return learnLowestHz * std::pow (2.0, (double) index / 3.0);
}
} // namespace

void MultiCompProcessor::startLearning()
{
    learnEnergy.fill (0.0);
    learnHeard = 0;
    learnPrepared = false;
    learnState.store (learning, std::memory_order_release);
}

// Third-octave bands sum to equal energy for pink noise, so the split is pink-weighted.
void MultiCompProcessor::learnFrom (const float* const* main, int numChannels, int numSamples) noexcept
{
    const auto rate = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;

    if (! learnPrepared)
    {
        for (int b = 0; b < learnBands; ++b)
        {
            learnCoefficients[(size_t) b].set (std::min (learnCentreHz (b), 0.45 * rate), thirdOctaveQ, rate);
            learnFilters[(size_t) b] = {};
        }

        learnPrepared = true;
    }

    for (int i = 0; i < numSamples; ++i)
    {
        auto x = 0.0;

        for (int c = 0; c < numChannels; ++c)
            x += (double) main[c][i];

        x /= (double) numChannels;

        // Only samples with signal count, so pauses don't shorten the listen.
        if (std::abs (x) > 1.0e-5)
            ++learnHeard;

        for (int b = 0; b < learnBands; ++b)
        {
            const auto out = learnFilters[(size_t) b].tick (learnCoefficients[(size_t) b], x);
            const auto y = learnCoefficients[(size_t) b].k * out.band;
            learnEnergy[(size_t) b] += y * y;
        }
    }

    if ((double) learnHeard >= learnSeconds * rate)
        learnState.store (learned, std::memory_order_release);
}

float MultiCompProcessor::getLearnProgress() const noexcept
{
    const auto state = learnState.load (std::memory_order_acquire);

    if (state == idle)
        return -1.0f;

    if (state == learned)
        return 1.0f;

    const auto rate = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    return (float) juce::jlimit (0.0, 1.0, (double) learnHeard / (learnSeconds * rate));
}

std::vector<double> MultiCompProcessor::crossoversFor (const std::array<double, 30>& energy, int numBands)
{
    std::vector<double> tops;

    if (numBands < 2)
        return tops;

    auto total = 0.0;

    for (const auto e : energy)
        total += e;

    if (total <= 0.0)
        return tops;

    // Each crossover where the cumulative energy reaches k / numBands, interpolated in log
    // frequency across the band it falls in (third-octave edges either side of the centre).
    auto cumulative = 0.0;
    auto band = 0;

    for (int k = 1; k < numBands; ++k)
    {
        const auto wanted = total * (double) k / (double) numBands;

        while (band < (int) energy.size() - 1 && cumulative + energy[(size_t) band] < wanted)
            cumulative += energy[(size_t) band++];

        const auto share = energy[(size_t) band] > 0.0 ? (wanted - cumulative) / energy[(size_t) band] : 0.5;
        const auto lowEdge = learnCentreHz (band) / std::pow (2.0, 1.0 / 6.0);
        tops.push_back (lowEdge * std::pow (2.0, juce::jlimit (0.0, 1.0, share) / 3.0));
    }

    multicomp::sanitiseCrossovers (tops.data(), (int) tops.size());
    return tops;
}

bool MultiCompProcessor::applyLearning()
{
    if (learnState.load (std::memory_order_acquire) != learned)
        return false;

    learnState.store (idle, std::memory_order_release);

    const auto tops = crossoversFor (learnEnergy, getNumBands());

    if (tops.empty())
        return false;

    // One undo step for all of them.
    const UserEdit edit (*this);

    for (int b = 0; b < (int) tops.size(); ++b)
    {
        auto& parameter = *getApvts().getParameter (id (b, "top"));
        parameter.setValueNotifyingHost (parameter.convertTo0to1 ((float) tops[(size_t) b]));
    }

    return true;
}
