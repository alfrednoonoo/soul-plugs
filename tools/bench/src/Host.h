#pragma once

// Hosting a VST3 for measurement, and the measurements themselves (docs/phase3-Q1.md §4).

#include "Analysis.h"
#include "TestFile.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <memory>

namespace bench
{

using Log = std::function<void (const juce::String&)>;

struct RunOptions
{
    bool quick = false; // CI: short CPU runs without pacing, shorter sweeps
};

class BenchPlayHead final : public juce::AudioPlayHead
{
public:
    double rate = 48000.0, bpm = 120.0;
    juce::int64 position = 0;

    juce::Optional<PositionInfo> getPosition() const override;
};

// One plugin instance, stereo in and out, with no sidechain.
class Rig
{
public:
    Rig (double rate, double tempo, bool realtime);
    ~Rig();

    juce::Result open (const juce::File& bundle, const juce::String& typeName, int maxBlock);
    juce::Result apply (const PluginEntry& entry, std::vector<ParamSetting>& settings);
    void prepare();

    // Renders silence, so a plugin's glides and parameter smoothing finish before measuring.
    void settle (double seconds);

    // Feeds `input` to every main input channel and returns the first output channel.
    Signal render (const Signal& input, int block, const std::function<void (int position)>& beforeBlock = {});

    // Phase 6 (P6-BENCH-1): a stereo render, input channel 0 to the left input and 1 (or 0 again,
    // for a mono input) to the right; returns both output channels, as long as the input.
    // `beforeBlock` gets each block's first sample position (P6-BENCH-2's moves).
    juce::AudioBuffer<float> renderStereo (const juce::AudioBuffer<float>& input, int block,
                                           const std::function<void (int position)>& beforeBlock = {});

    struct Timing
    {
        std::vector<double> blockLoads; // time / block duration
        double totalSeconds = 0.0, otherThreadsCpuSeconds = 0.0;
    };

    // Renders `input` in real-time mode and times each block; with `pace`, one block per block duration.
    Timing time (const Signal& input, int block, bool pace);

    juce::AudioPluginInstance& plugin() { return *instance; }
    int latency() const { return instance->getLatencySamples(); }
    double sampleRate() const { return rate; }

private:
    double rate;
    bool realtime;
    int maxBlock = 512;
    bool prepared = false;

    juce::VST3PluginFormat format;
    std::unique_ptr<juce::AudioPluginInstance> instance;
    BenchPlayHead playHead;
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;

    void processOne (const Signal& input, Signal* output, int position, int size);
};

// Every test in the file on one plugin. Returns the result object written to the child's JSON.
juce::var measurePlugin (const TestSpec& spec, const PluginEntry& entry, const RunOptions& options, const Log& log);

// Phase 6 (P6-BENCH-1): the old engine against the new on the user's clips (Revisions.cpp).
juce::var revisionsTest (const TestSpec& spec, const PluginEntry& entry, const Log& log);

// One render through a fresh instance: the old engine (revision `oldRevision`, 0 unless the test
// says, by its state) or the newest,
// aligned for its reported latency, as long as `clip`. Throws if it can't run.
// Phase 6 (P6-BENCH-2): `moves`, a setting's list of parameter moves, run the same on either
// engine; `endLatency`, if given, gets the latency reported after the last block.
juce::AudioBuffer<float> renderEngine (const TestSpec& spec, const PluginEntry& setting, const juce::AudioBuffer<float>& clip, double rate,
                                       bool oldEngine, int& latency, int& revision, const juce::var& moves = {},
                                       int* endLatency = nullptr, int oldRevision = 0);

// CPU only, at the plugin's defaults: the Soul Comp reference that every CPU figure is a ratio to.
juce::var measureReference (const TestSpec& spec, const juce::File& bundle, const RunOptions& options, const Log& log);

// Individual measurements, for the CI smoke checks.
struct CpuFigures
{
    double mean = 0.0, p99 = 0.0, worst = 0.0, allThreads = 0.0;
    std::vector<double> runs;
};

CpuFigures measureCpu (Rig& rig, int block, double seconds, int repeats, bool pace, bool uniformSignal, const Log& log);
int measureLatency (Rig& rig, int block, int& reported); // returns the measured delay; below -64 if silent
std::vector<ResponsePoint> measureResponse (Rig& rig, int block, double levelDb, double seconds);
Null measureNull (Rig& rig, int block, bool pink);

void pump (int milliseconds);

} // namespace bench
