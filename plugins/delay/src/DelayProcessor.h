#pragma once

#include "DelayDsp.h"

#include <fancy/dsp/OutputCeiling.h>
#include <fancy/plugin/FancyProcessor.h>

#include <array>
#include <atomic>

class DelayProcessor final : public fancy::FancyProcessor
{
public:
    DelayProcessor();
    ~DelayProcessor() override;

    void prepareAudio (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processAudio (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    void stateApplied() override;
    bool waitForBackgroundWork (int timeoutMs) override;

    // Phase 6 (P6-DELAY-10): unending while Freeze is on or a tap's Feedback is 100 % or more.
    double getTailLengthSeconds() const override;

    juce::AudioProcessorEditor* createEditor() override;

    static juce::String id (int tap, const char* suffix) { return "t" + juce::String (tap + 1) + suffix; }

    // Phase 3 Q2.3: a state saved before the fast tanh keeps the exact one.
    float valueForMissingParameter (const juce::String& parameterId, float defaultValue) const override
    {
        return parameterId == "satCurve" ? 0.0f : defaultValue;
    }

    DelayDsp::TapSpec readTap (int tap) const;
    DelayDsp::Targets readTargets() const;
    bool isTapUsed (int tap) const;

    double getBpm() const noexcept { return tempo.load (std::memory_order_relaxed); }
    bool hasHostTempo() const noexcept { return hostTempo.load (std::memory_order_relaxed); }

    // Exposed so tests can stand in for the host.
    void setTempoForTesting (double bpm) noexcept { tempo.store (bpm, std::memory_order_relaxed); }

    // Message thread.
    void setParameter (const juce::String& parameterId, float value);
    void resetTap (int tap);
    int addTap (int after); // returns -1 when all 16 are in use
    void removeTap (int tap);
    int countTaps() const;

    // Phase 6 (P6-DELAY-4): the rings' memory now, for tests.
    std::size_t getRingBytes() const { return dsp.getRingBytes(); }

private:
    // P6-DELAY-4: makes rings for the taps in use and frees the ones handed back, every
    // ringIntervalMs or when woken. Never the audio thread, except in an offline render.
    class RingKeeper final : public juce::Thread
    {
    public:
        explicit RingKeeper (DelayProcessor& owner) : Thread ("Soul Delay rings"), processor (owner) {}
        void run() override;

    private:
        DelayProcessor& processor;
    };

    std::array<bool, delay::maxTaps> usedTaps() const;
    void keepRings();
    struct TapValues
    {
        std::atomic<float>* used, *on, *solo, *mode, *ms, *note, *feel, *mult, *feedback;
        std::atomic<float>* lowpass, *highpass, *bits, *width, *volume, *pan, *ping, *inLoop, *saturate;

        // Phase 3 Q2.3.
        std::atomic<float>* character, *characterAmount, *modRate, *modDepth, *modRandom, *diffusion;

        // Phase 4 Wave 2.
        std::atomic<float>* modShape, *modStereo;

        // Phase 4 Wave 3.
        std::atomic<float>* reverse, *pitch;

        // Phase 6 round 2 (P6-DELAY-8).
        std::atomic<float>* flutter;
    };

    float read (const char* parameterId) const;
    void updateTempo();

    std::array<TapValues, delay::maxTaps> tapValues {};
    std::atomic<double> tempo { 120.0 };
    std::atomic<bool> hostTempo { false };

    // Phase 4 Wave 3: the host's transport, for Note-mode reverse windows. Audio thread only.
    bool transportPlaying = false;
    double transportPpq = 0.0;
    DelayDsp dsp;
    fancy::dsp::OutputCeiling ceiling; // Phase 4 Wave 1
    RingKeeper ringKeeper { *this };   // after dsp, so it stops first

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DelayProcessor)
};
