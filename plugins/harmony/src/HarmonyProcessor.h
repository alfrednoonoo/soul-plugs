#pragma once

#include "HarmonyDsp.h"

#include <fancy/plugin/FancyProcessor.h>

#include <array>
#include <atomic>

class HarmonyProcessor final : public fancy::FancyProcessor
{
public:
    HarmonyProcessor();

    bool acceptsMidi() const override { return true; }   // MIDI mode (docs/harmony.md, decision 3A)

    void prepareAudio (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processAudio (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;

    // Phase 6 (P6-HARMONY-6, P6-CORE-9): the voices' longest lag (Lag and Humanize's timing) is
    // what plays on once the input stops.
    double getTailLengthSeconds() const override { return (HarmonyDsp::maxLagMs * 1.2 + HarmonyDsp::humanizeTimingMs) * 0.001; }

    HarmonyDsp::Targets readTargets() const;
    HarmonyDsp& getDsp() noexcept { return dsp; }

    float read (const char* parameterId) const;

    // The voices' parameter IDs, Soprano, Alto, Tenor.
    static constexpr const char* voiceNames[HarmonyDsp::numVoices] { "Soprano", "Alto", "Tenor" };
    static juce::String voiceId (int voice, const char* suffix);

    // Interval labels: intervals in seven-note scales ("+3rd"), notes in pentatonic ones ("+2 notes").
    static juce::String stepsText (int steps, int scale);
    static juce::String noteName (int midiNote);         // "A3"
    static juce::String pitchClassName (int pitchClass); // "A"

    static constexpr float lowCutOffHz = 20.0f, lowCutMaxHz = 1000.0f;
    static constexpr float highCutMinHz = 1000.0f, highCutOffHz = 20000.0f;
    static constexpr float mixFloorDb = -60.0f;

private:
    bool isOn (const char* parameterId) const;
    void updateLatency();

    // The voices' parameters, looked up once: building their IDs per block would allocate.
    struct VoiceParameters { std::atomic<float>* on {}, * steps {}, * semis {}, * octave {}, * level {}, * pan {}; };
    std::array<VoiceParameters, HarmonyDsp::numVoices> voiceParameters;

    // P6-HARMONY-2 (H4): the other parameters readTargets() reads, looked up once too.
    enum Global { gLowCut, gHighCut, gMode, gKey, gScale, gFormant, gHumanize, gGlide, gVibrato, gSensitivity,
                  gBreaths, gKeepFormants, gSnapLead, gRange, gInput, gMidiChannel, gQuality, gLag, gVibRate,
                  gWet, gDry, gOutput, gBypass,
                  gSopFormant, gAltoFormant, gTenFormant, gFollowVibrato,   // Phase 6 round 2
                  numGlobals };
    static constexpr const char* globalIds[numGlobals] { "lowCut", "highCut", "mode", "key", "scale", "formant",
        "humanize", "glide", "vibrato", "sensitivity", "breaths", "keepFormants", "snapLead", "range", "input",
        "midiChannel", "quality", "lag", "vibRate", "wet", "dry", "output", "bypass",
        "sopFormant", "altoFormant", "tenFormant", "followVibrato" };
    std::array<std::atomic<float>*, numGlobals> globals {};
    float global (Global g) const noexcept { return globals[(size_t) g]->load (std::memory_order_relaxed); }

    HarmonyDsp dsp;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HarmonyProcessor)
};
