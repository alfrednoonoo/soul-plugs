#pragma once

#include "HarmonyProcessor.h"

#include <fancy/ui/Meter.h>
#include <fancy/ui/ShellEditor.h>

#include <array>
#include <optional>
#include <vector>

// Fancy Harmony's window: reference/phase5/78__harmony_mockup.png (docs/harmony.md).
class HarmonyEditor final : public fancy::ui::ShellEditor
{
public:
    explicit HarmonyEditor (HarmonyProcessor& processor);
    ~HarmonyEditor() override;

    juce::Colour getAccentColour() override;
    std::vector<PopupOpener> getPopupOpeners() override;

    // For rendered screenshots: the mockup's values (key A natural minor), optionally with the
    // EDIT drawer open. showModePreview shows MIDI mode (A3 C4 E4 held, as mockup 78's panel 2)
    // or Fixed mode instead of Scale.
    void showPreview (bool drawerOpen);
    void showModePreview (int mode);

    // The three voices' shades of the accent: Soprano, Alto, Tenor.
    static juce::Colour voiceColour (int voice);

private:
    class Panels final : public juce::Component
    {
    public:
        void paint (juce::Graphics&) override;
    };

    // A piano roll of the last 4 s: the sung pitch in grey, each voice in its shade.
    class Roll final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit Roll (HarmonyProcessor& processor);

        void update();
        void showPoints (std::vector<HarmonyDsp::DisplayPoint> points);

        void paint (juce::Graphics&) override;

    private:
        static constexpr int capacity = 2000;   // 4 s of 2 ms hops

        HarmonyProcessor& harmony;
        std::vector<HarmonyDsp::DisplayPoint> points, incoming;
        int writeIndex = 0;
        bool frozen = false;
        double centre = 60.0;
    };

    struct VoiceCard
    {
        VoiceCard (HarmonyEditor& editor, int voice);

        fancy::ui::ParamCheckbox onBox;
        fancy::ui::Knob stepsKnob, semisKnob, octaveKnob, levelKnob, panKnob;
    };

    void onTick (float seconds) override;
    void updateLocks();
    void showPreview (bool drawerOpen, int mode);

    HarmonyProcessor& harmonyProcessor() noexcept;

    Panels panels;
    juce::Label modeLabel, keyLabel, midiCaption;
    fancy::ui::ParamSegments modeSegments;
    fancy::ui::ParamDropdown keyDropdown, scaleDropdown;

    Roll roll;

    std::vector<std::unique_ptr<VoiceCard>> cards;

    fancy::ui::Knob formantKnob, humanizeKnob, glideKnob, vibratoKnob;
    fancy::ui::Knob sensitivityKnob, breathsKnob;
    fancy::ui::Knob lowCutKnob, highCutKnob;

    fancy::ui::ParamCheckbox keepFormantsCheckbox, snapCheckbox;
    fancy::ui::ListenCheckbox listenCheckbox;
    fancy::ui::EditLink editLink;

    fancy::ui::OutMeter outMeter;
    juce::Label wetLabel, dryLabel;
    fancy::ui::Fader wetFader, dryFader;

    fancy::ui::EditDrawer drawer;
    juce::Label rangeLabel, inputLabel, channelLabel, qualityLabel, drawerNote;
    fancy::ui::ParamDropdown rangeDropdown, inputDropdown, channelDropdown, qualityDropdown;
    fancy::ui::Knob lagKnob, vibRateKnob, outputKnob;

    // Phase 6 round 2 (reference/phase6/87__harmony_p6_formants_mockup.png): VOICE FORMANTS and
    // Follow vibrato, under the drawer's note.
    juce::Label voiceFormantsLabel;
    fancy::ui::Knob sopranoFormantKnob, altoFormantKnob, tenorFormantKnob, followVibratoKnob;

    int lastMode = -1;
    std::optional<std::array<int, HarmonyDsp::numVoices>> previewHeld;   // screenshots' held notes

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HarmonyEditor)
};
