// Fancy Harmony (docs/harmony.md, "Tests"). The model's figures are from docs/research/harmony-model.py,
// whose signals these tests rebuild; the plugin's own detector, at Low range and Quality High, is the
// measuring instrument, as the model's is. Automation, state, bypass, the offline render, pop-ups,
// presets and Listen run from the suite's shared tests (test 9).

#include "HarmonyDsp.h"
#include "HarmonyProcessor.h"

#if FANCY_HAS_COMP
 #include "CompProcessor.h"
#endif

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <array>
#include <memory>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double pi = std::numbers::pi;
constexpr double rate = 48000.0;

double hzToSemitones (double hz) { return 69.0 + 12.0 * std::log2 (hz / 440.0); }
double semitonesToHz (double st) { return 440.0 * std::exp2 ((st - 69.0) / 12.0); }

double dbOf (double x) { return 20.0 * std::log10 (std::max (x, 1.0e-12)); }

double rmsOf (const std::vector<float>& x, int from, int to)
{
    double sum = 0.0;
    from = std::max (0, from);
    to = std::min ((int) x.size(), to);

    for (int i = from; i < to; ++i)
        sum += (double) x[(size_t) i] * x[(size_t) i];

    return to > from ? std::sqrt (sum / (to - from)) : 0.0;
}

// The model's vowel(): a pulse-like source through three formant resonances.
double formantGain (double f)
{
    const double formants[3][2] { { 700.0, 110.0 }, { 1200.0, 120.0 }, { 2600.0, 160.0 } };
    double g = 1.0;

    for (const auto& [fc, bw] : formants)
        g *= fc * fc / std::sqrt ((fc * fc - f * f) * (fc * fc - f * f) + (bw * f) * (bw * f));

    return g;
}

std::vector<float> vowel (const std::vector<double>& f0, double sampleRate = rate)
{
    const auto n = f0.size();
    std::vector<double> out (n, 0.0);
    double phase = 0.0, peak = 0.0;
    constexpr double top = 8000.0;

    for (size_t i = 0; i < n; ++i)
    {
        phase += 2.0 * pi * f0[i] / sampleRate;
        const auto kMax = (int) (top / std::max (f0[i], 30.0));
        double acc = 0.0;

        for (int k = 1; k <= kMax; ++k)
        {
            const auto fk = k * f0[i];
            acc += formantGain (fk) / (1.0 + fk / 200.0) * std::sin (k * phase);
        }

        out[i] = acc;
        peak = std::max (peak, std::abs (acc));
    }

    std::vector<float> result (n);

    for (size_t i = 0; i < n; ++i)
        result[i] = (float) (0.5 * out[i] / peak);

    return result;
}

std::vector<double> steadyTrack (double hz, double seconds, double sampleRate = rate)
{
    return std::vector<double> ((size_t) (seconds * sampleRate), hz);
}

std::vector<double> vibratoTrack (double semitones, double seconds, double cents, double vibHz)
{
    std::vector<double> track ((size_t) (seconds * rate));

    for (size_t i = 0; i < track.size(); ++i)
        track[i] = semitonesToHz (semitones + cents / 100.0 * std::sin (2.0 * pi * vibHz * (double) i / rate));

    return track;
}

// A plain voice path: one voice, centred, no lag, drift, breaths or filters; Dry off.
HarmonyDsp::Targets voiceOnly (int mode = HarmonyDsp::fixedMode)
{
    HarmonyDsp::Targets t;
    t.mode = mode;
    t.on = { true, false, false };
    t.levels = { 1.0, 1.0, 1.0 };
    t.pans = { 0.0, 0.0, 0.0 };
    t.humanize = 0.0;
    t.lagMs = 0.0;
    t.breaths = 0.0;
    t.lowCutOn = t.highCutOn = false;
    t.wetGain = 1.0;
    t.dryGain = 0.0;
    t.glideMs = 0.0;
    return t;
}

struct Rendered
{
    std::vector<float> left, right;
    std::vector<HarmonyDsp::Frame> frames;
    int latency = 0, hop = 96;

    // The voice: the centred voice is at -3 dB on each side, so L + R over sqrt 2 is the voice.
    std::vector<float> voice() const
    {
        std::vector<float> v (left.size());

        for (size_t i = 0; i < v.size(); ++i)
            v[i] = (float) ((left[i] + right[i]) / std::numbers::sqrt2);

        return v;
    }

    // The output moved back by the latency, so sample i lines up with the input's.
    std::vector<float> aligned (const std::vector<float>& x) const
    {
        std::vector<float> out (x.size(), 0.0f);

        for (size_t i = 0; i + (size_t) latency < x.size(); ++i)
            out[i] = x[i + (size_t) latency];

        return out;
    }
};

struct MidiEvent
{
    int sample;
    juce::MidiMessage message;
};

template <typename Change>
Rendered render (HarmonyDsp::Targets targets, const std::vector<float>& input, int blockSize, Change&& change,
                 const std::vector<MidiEvent>& events = {}, double sampleRate = rate)
{
    HarmonyDsp dsp;
    dsp.setTargets (targets);
    dsp.prepare (sampleRate);

    Rendered result;
    result.left = input;
    result.right = input;
    result.hop = dsp.getHop();
    long long framesTaken = 0;

    for (int start = 0; start < (int) input.size(); start += blockSize)
    {
        const auto count = std::min (blockSize, (int) input.size() - start);
        change (targets, start);
        dsp.setTargets (targets);

        juce::MidiBuffer midi;

        for (const auto& event : events)
            if (event.sample >= start && event.sample < start + count)
                midi.addEvent (event.message, event.sample - start);

        float* channels[] { result.left.data() + start, result.right.data() + start };
        dsp.process (channels, 2, count, midi);

        for (; framesTaken < dsp.getFramesDone(); ++framesTaken)
            result.frames.push_back (dsp.frameAt (framesTaken));
    }

    result.latency = dsp.getLatency();
    return result;
}

Rendered render (HarmonyDsp::Targets targets, const std::vector<float>& input, const std::vector<MidiEvent>& events = {})
{
    return render (targets, input, 512, [] (auto&, int) {}, events);
}

// The measuring detector: Low range, Quality High, nothing else.
std::vector<HarmonyDsp::Frame> measure (const std::vector<float>& x, int& hop)
{
    HarmonyDsp::Targets t;
    t.range = HarmonyDsp::lowRange;
    t.highQuality = true;
    t.on = { false, false, false };
    auto result = render (t, x, 512, [] (auto&, int) {});
    hop = result.hop;
    return result.frames;
}

// The largest distance in cents between the measured pitch and the expected one over voiced frames
// whose samples lie in [from, to).
template <typename Expected>
double centsError (const std::vector<HarmonyDsp::Frame>& frames, int hop, int from, int to, Expected&& expected, int* voicedCount = nullptr)
{
    double worst = 0.0;
    auto count = 0;

    for (size_t h = 0; h < frames.size(); ++h)
    {
        const auto sample = (int) h * hop;

        if (sample < from || sample >= to || ! frames[h].voiced)
            continue;

        worst = std::max (worst, std::abs (frames[h].pitch - expected ((int) h)) * 100.0);
        ++count;
    }

    if (voicedCount != nullptr)
        *voicedCount = count;

    return count > 0 ? worst : 1.0e9;
}
} // namespace

// 1. Detector ---------------------------------------------------------------------------

TEST_CASE ("Harmony detector: sines and vowels within 5 cents two windows after onset", "[harmony]")
{
    const auto [range, hz] = GENERATE (table<int, double> ({ { HarmonyDsp::midRange, 80.0 }, { HarmonyDsp::midRange, 150.0 }, { HarmonyDsp::midRange, 220.0 },
                                                             { HarmonyDsp::midRange, 440.0 }, { HarmonyDsp::midRange, 1000.0 }, { HarmonyDsp::lowRange, 60.0 } }));
    const auto kind = GENERATE (0, 1);

    const auto onset = (int) (0.2 * rate);
    std::vector<float> x ((size_t) (0.8 * rate), 0.0f);
    const auto voiced = kind == 0 ? std::vector<float> {} : vowel (steadyTrack (hz, 0.6));

    for (int i = onset; i < (int) x.size(); ++i)
        x[(size_t) i] = kind == 0 ? (float) (0.5 * std::sin (2.0 * pi * hz * (i - onset) / rate)) : voiced[(size_t) (i - onset)];

    HarmonyDsp::Targets t;
    t.range = range;
    t.on = { false, false, false };
    const auto result = render (t, x, 512, [] (auto&, int) {});

    const auto window = (int) (2.0 * rate / HarmonyDsp::rangeFloorHz (range));
    int voicedFrames = 0;
    const auto err = centsError (result.frames, result.hop, onset + window, (int) x.size() - window,
                                 [hz] (int) { return hzToSemitones (hz); }, &voicedFrames);

    INFO ((kind == 0 ? "sine " : "vowel ") << hz << " Hz: " << err << " cents (model: within 0.17)");
    CHECK (voicedFrames > 0);
    CHECK (err <= 5.0);
}

TEST_CASE ("Harmony detector: noise and silence stay unvoiced", "[harmony]")
{
    std::mt19937 random (3);
    std::normal_distribution<float> gauss (0.0f, 0.25f);
    std::vector<float> noise ((size_t) (2.0 * rate));

    for (auto& s : noise)
        s = gauss (random);

    HarmonyDsp::Targets t;
    t.on = { false, false, false };

    for (const auto& x : { noise, std::vector<float> ((size_t) rate, 0.0f) })
    {
        const auto result = render (t, x, 512, [] (auto&, int) {});
        const auto voiced = std::count_if (result.frames.begin(), result.frames.end(), [] (const auto& f) { return f.voiced; });
        CHECK (voiced == 0);
    }
}

// 2. Shift and formants -----------------------------------------------------------------

namespace
{
// Each harmonic's level in dB (Hann window over the steady middle), and its frequency.
void harmonicLevels (const std::vector<float>& y, int from, int to, double f0, std::vector<double>& freqs, std::vector<double>& levels)
{
    freqs.clear();
    levels.clear();
    const auto n = to - from;

    for (int k = 1; k * f0 < 4000.0; ++k)
    {
        const auto f = k * f0;

        if (f <= 150.0)
            continue;

        double re = 0.0, im = 0.0;

        for (int i = 0; i < n; ++i)
        {
            const auto w = 0.5 - 0.5 * std::cos (2.0 * pi * i / (n - 1));
            const auto a = 2.0 * pi * f * i / rate;
            re += w * y[(size_t) (from + i)] * std::cos (a);
            im -= w * y[(size_t) (from + i)] * std::sin (a);
        }

        freqs.push_back (f);
        levels.push_back (dbOf (std::sqrt (re * re + im * im)));
    }
}

// The factor by which the vowel's envelope has moved: the s whose envelope E(f / s) best fits.
double formantScale (const std::vector<float>& y, int from, int to, double f0)
{
    std::vector<double> freqs, levels;
    harmonicLevels (y, from, to, f0, freqs, levels);
    auto best = 1.0, bestError = 1.0e9;

    for (int step = 0; step <= 2000; ++step)
    {
        const auto s = std::exp (std::log (0.4) + (std::log (2.5) - std::log (0.4)) * step / 2000.0);
        std::vector<double> d (freqs.size());
        double mean = 0.0;

        for (size_t i = 0; i < freqs.size(); ++i)
        {
            const auto f = freqs[i] / s;
            d[i] = levels[i] - dbOf (formantGain (f) / (1.0 + f / 200.0));
            mean += d[i];
        }

        mean /= (double) d.size();
        double error = 0.0;

        for (auto v : d)
            error += (v - mean) * (v - mean);

        error = std::sqrt (error / (double) d.size());

        if (error < bestError)
        {
            bestError = error;
            best = s;
        }
    }

    return best;
}
} // namespace

TEST_CASE ("Harmony shift: Fixed +7 and -12 hit their pitch, keep the level, and place the formants", "[harmony]")
{
    const auto [f0, semis, keep, formant] = GENERATE (table<double, int, bool, double> ({
        { 220.0, 7, true, 0.0 }, { 220.0, -12, true, 0.0 }, { 220.0, 7, false, 0.0 }, { 220.0, -12, false, 0.0 },
        { 110.0, 7, true, 0.0 }, { 220.0, 0, true, 3.0 }, { 220.0, 7, true, 3.0 } }));

    const auto x = vowel (steadyTrack (f0, 2.0));
    auto t = voiceOnly();
    t.semis = { semis, 0, 0 };
    t.keepFormants = keep;
    t.formant = formant;

    const auto result = render (t, x);
    const auto y = result.aligned (result.voice());

    int hop = 0;
    const auto frames = measure (y, hop);
    const auto want = hzToSemitones (f0) + semis;
    const auto err = centsError (frames, hop, (int) (0.3 * rate), (int) (1.7 * rate), [want] (int) { return want; });

    const auto ratio = std::exp2 (semis / 12.0);
    const auto wantScale = std::exp2 (formant / 12.0) * (keep ? 1.0 : ratio);
    const auto scale = formantScale (y, (int) (0.4 * rate), (int) (0.4 * rate) + 32768, f0 * ratio);
    const auto level = dbOf (rmsOf (y, (int) (0.5 * rate), (int) (1.5 * rate)) / rmsOf (x, (int) (0.5 * rate), (int) (1.5 * rate)));

    INFO (f0 << " Hz " << semis << " st keep " << keep << " Formant " << formant << ": pitch " << err << " cents, envelope x" << scale
              << " (want x" << wantScale << "), level " << level << " dB");
    CHECK (err <= 5.0);
    CHECK (std::abs (scale / wantScale - 1.0) <= 0.08);
    CHECK (std::abs (level) <= 1.5);
}

// 3. Scale mode ----------------------------------------------------------------------------

TEST_CASE ("Harmony Scale mode chooses the sung note with hysteresis", "[harmony]")
{
    HarmonyDsp::ScaleChooser chooser;
    chooser.setScale (0, 0);   // C major

    CHECK (chooser.notes[(size_t) chooser.note (60.0) + 2] == 64.0);   // C4 +2 steps: E4
    chooser.reset();
    CHECK (chooser.notes[(size_t) chooser.note (59.0) + 2] == 62.0);   // B3 +2 steps: D4
    chooser.reset();

    const auto sharp = chooser.notes[(size_t) chooser.note (61.0)];   // C#4: C4 or D4 by nearness
    CHECK ((sharp == 60.0 || sharp == 62.0));
    chooser.reset();

    chooser.note (60.0);
    auto changes = 0;

    for (int i = 0; i < 2000; ++i)
        if (chooser.notes[(size_t) chooser.note (60.0 + 0.4 * std::sin (40.0 * pi * i / 1999.0))] != 60.0)
            ++changes;

    CHECK (changes == 0);

    CHECK (HarmonyProcessor::stepsText (2, 0) == "+3rd");
    CHECK (HarmonyProcessor::stepsText (7, 0) == "+8ve");
    CHECK (HarmonyProcessor::stepsText (14, 0) == "+15th");
    CHECK (HarmonyProcessor::stepsText (0, 0) == "unison");
    CHECK (HarmonyProcessor::stepsText (2, 6) == "+2 notes");
}

TEST_CASE ("Harmony Scale mode: the voice follows the lead's vibrato a third above", "[harmony]")
{
    // C4 with +-40 cents of vibrato, +2 steps in C major: E4, four semitones up, vibrato kept.
    const auto x = vowel (vibratoTrack (60.0, 2.0, 40.0, 5.5));
    auto t = voiceOnly (HarmonyDsp::scaleMode);
    t.steps = { 2, 0, 0 };

    const auto result = render (t, x);
    const auto y = result.aligned (result.voice());

    int hop = 0;
    const auto voiceFrames = measure (y, hop);
    const auto leadFrames = measure (x, hop);
    const auto err = centsError (voiceFrames, hop, (int) (0.4 * rate), (int) (1.6 * rate),
                                 [&] (int h) { return (size_t) h < leadFrames.size() ? leadFrames[(size_t) h].pitch + 4.0 : 0.0; });

    INFO ("voice against the lead + 4 semitones: " << err << " cents (model 1.39)");
    CHECK (err <= 3.0);
}

// 4. MIDI mode -----------------------------------------------------------------------------

TEST_CASE ("Harmony MIDI mode assigns held notes from the lowest", "[harmony]")
{
    const auto assign = [] (std::vector<int> held) { return HarmonyDsp::assignNotes (held.data(), (int) held.size()); };

    using Voices = std::array<int, 3>;
    CHECK ((assign ({ 57, 60, 64 }) == Voices { 57, 60, 64 }));
    CHECK ((assign ({ 60 }) == Voices { 60, 60, 60 }));
    CHECK ((assign ({ 55, 57, 60, 64 }) == Voices { 57, 60, 64 }));
    CHECK ((assign ({ 57, 64 }) == Voices { 57, 64, 64 }));
    CHECK ((assign ({}) == Voices { -1, -1, -1 }));
}

TEST_CASE ("Harmony MIDI mode sings the held note, an octave up, and fades on release", "[harmony]")
{
    const auto x = vowel (steadyTrack (220.0, 1.5));
    auto t = voiceOnly (HarmonyDsp::midiMode);
    t.octaves = { 1, 0, 0 };
    const auto release = (int) rate;

    const std::vector<MidiEvent> events { { 0, juce::MidiMessage::noteOn (1, 69, (juce::uint8) 100) },
                                          { 300, juce::MidiMessage::noteOn (2, 40, (juce::uint8) 100) },   // ignored: channel 1 only
                                          { release, juce::MidiMessage::noteOff (1, 69) } };
    t.midiChannel = 1;

    const auto result = render (t, x, events);
    const auto y = result.aligned (result.voice());

    int hop = 0;
    const auto frames = measure (std::vector<float> (y.begin(), y.begin() + release), hop);
    const auto err = centsError (frames, hop, (int) (0.3 * rate), (int) (0.9 * rate), [] (int) { return 81.0; });

    float peak = 0.0f, after = 0.0f;

    for (int i = 0; i < (int) y.size(); ++i)
    {
        peak = std::max (peak, std::abs (y[(size_t) i]));

        if (i >= release + (int) (0.025 * rate))
            after = std::max (after, std::abs (y[(size_t) i]));
    }

    INFO ("A5: " << err << " cents; " << dbOf (after / peak) << " dB 25 ms after release");
    CHECK (err <= 5.0);
    CHECK (dbOf (after / peak) <= -80.0);
}

// 5. Latency -------------------------------------------------------------------------------

TEST_CASE ("Harmony latency follows Lead voice range, and the Dry path lands on it", "[harmony]")
{
    const auto [range, ms] = GENERATE (table<int, double> ({ { HarmonyDsp::lowRange, 35.333 }, { HarmonyDsp::midRange, 27.0 }, { HarmonyDsp::highRange, 15.333 } }));
    const auto sampleRate = GENERATE (44100.0, 48000.0, 96000.0);

    const auto latency = HarmonyDsp::latencyFor (sampleRate, range);
    CHECK (std::abs (1000.0 * latency / sampleRate - ms) < 0.05);

    HarmonyProcessor processor;
    processor.getApvts().getParameter ("range")->setValueNotifyingHost (processor.getApvts().getParameter ("range")->convertTo0to1 ((float) range));
    processor.getApvts().getParameter ("wet")->setValueNotifyingHost (0.0f);
    processor.setPlayConfigDetails (2, 2, sampleRate, 256);
    processor.prepareToPlay (sampleRate, 256);
    CHECK (processor.getLatencySamples() == latency);

    // An impulse on the Dry path comes out exactly at the latency.
    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer midi;
    std::vector<float> out;

    for (int block = 0; block < 40; ++block)
    {
        buffer.clear();

        if (block == 0)
        {
            buffer.setSample (0, 10, 1.0f);
            buffer.setSample (1, 10, 1.0f);
        }

        processor.processBlock (buffer, midi);

        for (int i = 0; i < 256; ++i)
            out.push_back (buffer.getSample (0, i));
    }

    const auto peak = std::distance (out.begin(), std::max_element (out.begin(), out.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); }));
    CHECK (peak == 10 + latency);
    CHECK (out[(size_t) peak] == 1.0f);
}

TEST_CASE ("Harmony Fixed 0 matches the dry signal", "[harmony]")
{
    const auto x = vowel (steadyTrack (150.0, 2.0));
    auto t = voiceOnly();
    t.semis = { 0, 0, 0 };   // Soprano's default is +4
    const auto result = render (t, x);
    const auto y = result.aligned (result.voice());

    const auto from = (int) (0.25 * rate), to = (int) (1.75 * rate);
    double xy = 0.0, xx = 0.0, yy = 0.0;

    for (int i = from; i < to; ++i)
    {
        xy += (double) x[(size_t) i] * y[(size_t) i];
        xx += (double) x[(size_t) i] * x[(size_t) i];
        yy += (double) y[(size_t) i] * y[(size_t) i];
    }

    const auto correlation = xy / std::sqrt (xx * yy);
    INFO ("correlation " << correlation << " (model 1.00000), level " << dbOf (std::sqrt (yy / xx)) << " dB");
    CHECK (correlation > 0.99);
}

// 6. Breaths -------------------------------------------------------------------------------

TEST_CASE ("Harmony Breaths: noise plays at the voice's level, or not at all", "[harmony]")
{
    std::mt19937 random (3);
    std::normal_distribution<float> gauss (0.0f, 0.25f);
    std::vector<float> noise ((size_t) (2.0 * rate));

    for (auto& s : noise)
        s = gauss (random);

    const auto [breaths, levelDb] = GENERATE (table<double, double> ({ { 0.0, 0.0 }, { 1.0, 0.0 }, { 1.0, -6.0 } }));
    auto t = voiceOnly (HarmonyDsp::scaleMode);
    t.steps = { 2, 0, 0 };
    t.breaths = breaths;
    t.levels = { std::pow (10.0, levelDb / 20.0), 1.0, 1.0 };

    const auto result = render (t, noise);
    const auto y = result.aligned (result.voice());
    const auto from = (int) (0.2 * rate), to = (int) (1.8 * rate);
    const auto level = dbOf (rmsOf (y, from, to));
    const auto input = dbOf (rmsOf (noise, from, to));

    INFO ("Breaths " << breaths << ", Level " << levelDb << ": voice " << level << " dBFS against input " << input);

    if (breaths == 0.0)
        CHECK (level < -80.0);
    else
        CHECK (std::abs (level - (input + levelDb)) <= 0.5);
}

// 7. Snap lead to scale ----------------------------------------------------------------------

TEST_CASE ("Harmony Snap lead to scale tunes a flat D4", "[harmony]")
{
    const auto cents = GENERATE (0.0, 30.0);
    const auto x = vowel (vibratoTrack (61.7, 1.5, cents, 5.5));

    HarmonyDsp::Targets t;
    t.on = { false, false, false };
    t.wetGain = 0.0;
    t.snapLead = true;

    const auto result = render (t, x);
    const auto y = result.aligned (result.left);

    int hop = 0;
    const auto out = measure (y, hop);
    const auto lead = measure (x, hop);
    const auto onset = [&]
    {
        for (size_t h = 0; h < lead.size(); ++h)
            if (lead[h].voiced)
                return (int) h * hop;

        return 0;
    }();

    const auto settle = cents == 0.0 ? 0.1 : 0.3;
    const auto err = centsError (out, hop, onset + (int) (settle * rate), (int) x.size() - (int) (0.2 * rate),
                                 [&] (int h) { return (size_t) h < lead.size() ? lead[(size_t) h].pitch + 0.3 : 0.0; });

    INFO ("+-" << cents << " cents vibrato: within " << err << " cents of D4 from " << settle * 1000 << " ms (model 0.04 / 2.5)");
    CHECK (err <= 5.0);
}

TEST_CASE ("Harmony with Snap off passes the Dry path bit-exact, delayed", "[harmony]")
{
    const auto x = vowel (vibratoTrack (61.7, 1.0, 30.0, 5.5));
    HarmonyDsp::Targets t;
    t.wetGain = 0.0;

    const auto result = render (t, x);

    for (size_t i = 0; i + (size_t) result.latency < x.size(); ++i)
    {
        if (result.left[i + (size_t) result.latency] != x[i])
        {
            FAIL ("sample " << i << " differs");
            break;
        }
    }
}

// 8. No clicks ------------------------------------------------------------------------------

TEST_CASE ("Harmony changes Interval, Mode, Key, voices and Range without clicks", "[harmony]")
{
    const auto blockSize = GENERATE (1, 64, 511, 8192);
    const auto x = vowel (vibratoTrack (57.0, 2.5, 20.0, 5.0));

    const auto largestStep = [] (const std::vector<float>& y)
    {
        double worst = 0.0;

        for (size_t i = 1; i < y.size(); ++i)
            worst = std::max (worst, (double) std::abs (y[i] - y[i - 1]));

        return worst;
    };

    HarmonyDsp::Targets t;
    const auto steady = render (t, x, blockSize, [] (auto&, int) {});

    auto latencyChanged = false;
    HarmonyDsp::Targets changing;
    const auto moved = render (changing, x, blockSize, [&] (HarmonyDsp::Targets& s, int start)
    {
        const auto at = [&] (double seconds) { return start <= (int) (seconds * rate) && (int) (seconds * rate) < start + blockSize; };

        if (at (0.4)) s.steps[0] = 4;
        if (at (0.7)) s.mode = HarmonyDsp::fixedMode;
        if (at (1.0)) s.key = 2;
        if (at (1.2)) s.on[1] = false;
        if (at (1.5)) { s.range = HarmonyDsp::highRange; latencyChanged = true; }
        if (at (1.9)) s.mode = HarmonyDsp::scaleMode;
    });

    const auto worst = std::max (largestStep (moved.left), largestStep (moved.right));
    const auto reference = std::max (largestStep (steady.left), largestStep (steady.right));

    INFO ("block " << blockSize << ": largest step " << worst << " against " << reference << " without changes");
    CHECK (latencyChanged);
    CHECK (moved.latency == HarmonyDsp::latencyFor (rate, HarmonyDsp::highRange));
    CHECK (worst <= 1.5 * reference);
}

// 9. Rates, buses and silence ---------------------------------------------------------------

TEST_CASE ("Harmony runs at 44.1 to 384 kHz, mono and stereo, and silence stays silent", "[harmony]")
{
    const auto sampleRate = GENERATE (44100.0, 96000.0, 384000.0);
    const auto x = vowel (steadyTrack (220.0, 0.5, sampleRate), sampleRate);

    HarmonyDsp::Targets t;
    const auto result = render (t, x, 480, [] (auto&, int) {}, {}, sampleRate);
    CHECK (std::all_of (result.left.begin(), result.left.end(), [] (float s) { return std::isfinite (s) && std::abs (s) < 8.0f; }));

    // Mono.
    HarmonyDsp dsp;
    dsp.setTargets (t);
    dsp.prepare (sampleRate);
    std::vector<float> mono (x);
    float* channels[] { mono.data() };
    dsp.process (channels, 1, (int) mono.size(), {});
    CHECK (std::all_of (mono.begin(), mono.end(), [] (float s) { return std::isfinite (s); }));

    // Silence in, silence out.
    std::vector<float> silence ((size_t) (0.3 * sampleRate), 0.0f);
    const auto quiet = render (t, silence, 256, [] (auto&, int) {}, {}, sampleRate);
    CHECK (std::all_of (quiet.left.begin(), quiet.left.end(), [] (float s) { return s == 0.0f; }));
}

// CPU, by §0.4 of the Phase 2.1 brief: five runs in one build, the median, and the ratio to Fancy
// Comp at its defaults. Decision 3A: under 2 x at the defaults (three voices, Normal), under 4 x with
// Quality High and Snap on. The input is a sung A3 with vibrato, so the detector finds a pitch and
// every shifter runs; on noise the voices would stay idle and the figure would read low. Low range
// with High and Snap, the slowest setting, is printed for the record.
TEST_CASE ("Harmony CPU measurement", "[.measure]")
{
    constexpr double seconds = 10.0;
    constexpr int measureBlock = 128;

    const auto sung = vowel (vibratoTrack (57.0, 2.0, 30.0, 5.5));

    const auto cpu = [&sung] (fancy::FancyProcessor& processor)
    {
        std::vector<double> runs;

        for (int pass = 0; pass < 5; ++pass)
        {
            processor.setRateAndBufferSizeDetails (rate, measureBlock);
            processor.prepareToPlay (rate, measureBlock);
            processor.waitForBackgroundWork (20000);

            juce::AudioBuffer<float> block (juce::jmax (2, processor.getTotalNumInputChannels()), measureBlock);
            juce::MidiBuffer midi;
            std::chrono::duration<double> spent {};
            size_t read = 0;

            for (int done = 0; done < (int) (seconds * rate); done += measureBlock)
            {
                block.clear();

                for (int i = 0; i < measureBlock; ++i)
                {
                    for (int ch = 0; ch < processor.getMainBusNumInputChannels(); ++ch)
                        block.setSample (ch, i, sung[read]);

                    read = (read + 1) % sung.size();
                }

                midi.clear();
                const auto start = std::chrono::steady_clock::now();
                processor.processBlock (block, midi);
                spent += std::chrono::steady_clock::now() - start;
            }

            processor.releaseResources();
            runs.push_back (100.0 * spent.count() / seconds);
        }

        std::sort (runs.begin(), runs.end());
        return runs[2];
    };

    const auto set = [] (HarmonyProcessor& processor, const char* id, float value)
    {
        auto* parameter = processor.getApvts().getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    };

    double reference = 0.0;

   #if FANCY_HAS_COMP
    {
        CompProcessor comp;
        reference = cpu (comp);
    }
   #endif

    auto defaultsOwned = std::make_unique<HarmonyProcessor>();   // on the heap: seven of them on the stack came near its 1 MB
    auto& defaults = *defaultsOwned;
    const auto plain = cpu (defaults);

    auto heavyOwned = std::make_unique<HarmonyProcessor>();
    auto& heavy = *heavyOwned;
    set (heavy, "quality", 1.0f);
    set (heavy, "snapLead", 1.0f);
    const auto highSnap = cpu (heavy);

    auto slowestOwned = std::make_unique<HarmonyProcessor>();
    auto& slowest = *slowestOwned;
    set (slowest, "quality", 1.0f);
    set (slowest, "snapLead", 1.0f);
    set (slowest, "range", 0.0f);
    const auto lowHighSnap = cpu (slowest);

    // Where the time goes: the detector alone (every voice off), one voice, Quality High alone and
    // Snap alone, each at otherwise default settings.
    auto detectorOnlyOwned = std::make_unique<HarmonyProcessor>();
    auto& detectorOnly = *detectorOnlyOwned;
    set (detectorOnly, "sopOn", 0.0f);
    set (detectorOnly, "altoOn", 0.0f);
    set (detectorOnly, "tenOn", 0.0f);
    const auto detector = cpu (detectorOnly);

    auto oneVoiceOwned = std::make_unique<HarmonyProcessor>();
    auto& oneVoice = *oneVoiceOwned;
    set (oneVoice, "altoOn", 0.0f);
    set (oneVoice, "tenOn", 0.0f);
    const auto single = cpu (oneVoice);

    auto highOnlyOwned = std::make_unique<HarmonyProcessor>();
    auto& highOnly = *highOnlyOwned;
    set (highOnly, "quality", 1.0f);
    const auto high = cpu (highOnly);

    auto snapOnlyOwned = std::make_unique<HarmonyProcessor>();
    auto& snapOnly = *snapOnlyOwned;
    set (snapOnly, "snapLead", 1.0f);
    const auto snap = cpu (snapOnly);

    const auto ratio = [reference] (double value) { return reference > 0.0 ? value / reference : 0.0; };

    std::printf ("harmony cpu parts (x Comp): voices off %.2f, one voice %.2f, three voices %.2f, Quality High %.2f, Snap %.2f\n",
                 ratio (detector), ratio (single), ratio (plain), ratio (high), ratio (snap));

    std::printf ("harmony cpu (median of 5, 48 kHz, 128 samples, stereo, a sung A3): Fancy Comp default %.3f %%; "
                 "Harmony default %.3f %% (%.2f x Comp, target < 2 x); High + Snap %.3f %% (%.2f x Comp, target < 4 x); "
                 "Low range + High + Snap %.3f %% (%.2f x Comp)\n",
                 reference, plain, ratio (plain), highSnap, ratio (highSnap), lowHighSnap, ratio (lowHighSnap));

    // The detector's input stage alone, inside HarmonyDsp: the decimation filter, then the filter
    // and the NSDF frames, at Quality Normal and High (Mid range). The same five-run median.
    const auto detectorCpu = [&sung] (bool highQuality, bool withFrames)
    {
        std::vector<double> runs;

        for (int pass = 0; pass < 5; ++pass)
        {
            auto owned = std::make_unique<HarmonyDsp>();   // too large for the test thread's stack
            auto& dsp = *owned;
            HarmonyDsp::Targets t;
            t.highQuality = highQuality;
            dsp.setTargets (t);
            dsp.prepare (rate);

            std::vector<float> block ((size_t) measureBlock);
            std::chrono::duration<double> spent {};
            size_t read = 0;

            for (int done = 0; done < (int) (seconds * rate); done += measureBlock)
            {
                for (auto& x : block)
                {
                    x = sung[read];
                    read = (read + 1) % sung.size();
                }

                const auto start = std::chrono::steady_clock::now();
                dsp.runDetectorOnly (block.data(), measureBlock, withFrames);
                spent += std::chrono::steady_clock::now() - start;
            }

            runs.push_back (100.0 * spent.count() / seconds);
        }

        std::sort (runs.begin(), runs.end());
        return runs[2];
    };

    const auto filterNormal = detectorCpu (false, false), framesNormal = detectorCpu (false, true);
    const auto filterHigh = detectorCpu (true, false), framesHigh = detectorCpu (true, true);

    std::printf ("harmony cpu detector (x Comp): Normal: decimation filter %.3f %% (%.2f x), filter + NSDF frames %.3f %% (%.2f x); "
                 "High: input copy %.3f %% (%.2f x), copy + NSDF frames %.3f %% (%.2f x)\n",
                 filterNormal, ratio (filterNormal), framesNormal, ratio (framesNormal),
                 filterHigh, ratio (filterHigh), framesHigh, ratio (framesHigh));

    // HarmonyDsp::process alone, stereo, without the processor around it (meters, parameter reads).
    const auto dspCpu = [&sung] (bool voicesOn)
    {
        std::vector<double> runs;

        for (int pass = 0; pass < 5; ++pass)
        {
            auto owned = std::make_unique<HarmonyDsp>();   // too large for the test thread's stack
            auto& dsp = *owned;
            HarmonyDsp::Targets t;
            t.on = { voicesOn, voicesOn, voicesOn };
            dsp.setTargets (t);
            dsp.prepare (rate);

            std::vector<float> left ((size_t) measureBlock), right ((size_t) measureBlock);
            float* channels[] { left.data(), right.data() };
            const juce::MidiBuffer midi;
            std::chrono::duration<double> spent {};
            size_t read = 0;

            for (int done = 0; done < (int) (seconds * rate); done += measureBlock)
            {
                for (int i = 0; i < measureBlock; ++i)
                {
                    left[(size_t) i] = right[(size_t) i] = sung[read];
                    read = (read + 1) % sung.size();
                }

                const auto start = std::chrono::steady_clock::now();
                dsp.process (channels, 2, measureBlock, midi);
                spent += std::chrono::steady_clock::now() - start;
            }

            runs.push_back (100.0 * spent.count() / seconds);
        }

        std::sort (runs.begin(), runs.end());
        return runs[2];
    };

    const auto dspDefaults = dspCpu (true), dspVoicesOff = dspCpu (false);

    std::printf ("harmony cpu HarmonyDsp::process alone (x Comp): defaults %.3f %% (%.2f x), voices off %.3f %% (%.2f x)\n",
                 dspDefaults, ratio (dspDefaults), dspVoicesOff, ratio (dspVoicesOff));
}

// Phase 6 round 2 (docs/phase6-design/harmony.md) -------------------------------------------

namespace
{
// 3 s notes of a steady 220 Hz vowel with 0.25 s gaps; three voices in Scale mode, Humanize
// 100 %. Each voice's lag is read every 32 samples.
struct LagTrace
{
    std::vector<std::array<double, HarmonyDsp::numVoices>> lags;   // one per 32 samples
    int latency = 0;
};

constexpr double noteSeconds = 3.0, gapSeconds = 0.25;
constexpr int lagStep = 32;

LagTrace traceLags (int revision, double humanize, int notes)
{
    const auto period = noteSeconds + gapSeconds;
    const auto numSamples = (int) (notes * period * rate);
    const auto tone = vowel (steadyTrack (220.0, noteSeconds + 0.1));
    std::vector<float> input ((size_t) numSamples, 0.0f);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto t = std::fmod ((double) i / rate, period);

        if (t < noteSeconds)
            input[(size_t) i] = tone[(size_t) (t * rate)];
    }

    HarmonyDsp::Targets t;
    t.humanize = humanize;
    t.dspRevision = revision;

    auto owned = std::make_unique<HarmonyDsp>();
    auto& dsp = *owned;
    dsp.setTargets (t);
    dsp.prepare (rate);

    LagTrace trace;
    auto left = input, right = input;

    for (int start = 0; start + lagStep <= numSamples; start += lagStep)
    {
        float* channels[] { left.data() + start, right.data() + start };
        dsp.process (channels, 2, lagStep, juce::MidiBuffer());
        trace.lags.push_back ({ dsp.getLagSamples (0), dsp.getLagSamples (1), dsp.getLagSamples (2) });
    }

    trace.latency = dsp.getLatency();
    return trace;
}

// The worst pitch change, in cents, that the voices' moving lag makes during held notes, from
// 150 ms into each note (output time) to 50 ms before its end.
double worstLagPitch (const LagTrace& trace, int notes)
{
    auto worst = 0.0;

    for (int note = 0; note < notes; ++note)
    {
        const auto from = (int) ((note * (noteSeconds + gapSeconds) + 0.15) * rate) + trace.latency;
        const auto to = (int) ((note * (noteSeconds + gapSeconds) + noteSeconds - 0.05) * rate) + trace.latency;

        for (int k = from / lagStep + 1; k < to / lagStep && k < (int) trace.lags.size(); ++k)
            for (int v = 0; v < HarmonyDsp::numVoices; ++v)
            {
                const auto speed = 1.0 - (trace.lags[(size_t) k][(size_t) v] - trace.lags[(size_t) k - 1][(size_t) v]) / lagStep;
                worst = std::max (worst, std::abs (1200.0 * std::log2 (speed)));
            }
    }

    return worst;
}
} // namespace

TEST_CASE ("Harmony round 2 S1: Humanize's timing holds through each held note", "[harmony][p6r2]")
{
    // Model (part 1, Humanize 100 %): today up to 36.2 cents from the moving timing; revision 1
    // 4.3 cents 60 ms into a run, far less from 150 ms, where the 30 ms smoother has settled.
    constexpr int notes = 8;
    const auto today = worstLagPitch (traceLags (0, 1.0, notes), notes);
    const auto revised = worstLagPitch (traceLags (1, 1.0, notes), notes);

    CAPTURE (today, revised);
    CHECK (today > 10.0);
    CHECK (revised < 2.0);
}

TEST_CASE ("Harmony round 2 S1: the voices' onsets still spread with Humanize", "[harmony][p6r2]")
{
    // Model: 4.8 ms sd across runs, today and revision 1 alike. Each run's lag, 300 ms in.
    constexpr int notes = 8;
    const auto trace = traceLags (1, 1.0, notes);

    for (int v = 0; v < HarmonyDsp::numVoices; ++v)
    {
        std::vector<double> starts;

        for (int note = 0; note < notes; ++note)
        {
            const auto at = (int) ((note * (noteSeconds + gapSeconds) + 0.3) * rate) + trace.latency;
            starts.push_back (trace.lags[(size_t) (at / lagStep)][(size_t) v] * 1000.0 / rate);
        }

        double mean = 0.0, sum = 0.0;

        for (const auto s : starts)
            mean += s / (double) starts.size();

        for (const auto s : starts)
            sum += (s - mean) * (s - mean);

        const auto sd = std::sqrt (sum / (double) starts.size());
        CAPTURE (v, sd);
        CHECK (sd > 1.5);
        CHECK (sd < 10.0);
    }
}

TEST_CASE ("Harmony round 2: Humanize 0, voice formants 0 and Follow 100 % render as revision 0, to the bit", "[harmony][p6r2]")
{
    const auto x = vowel (vibratoTrack (57.0, 2.0, 40.0, 5.5));
    HarmonyDsp::Targets t;
    t.humanize = 0.0;
    t.vibrato = 0.2;

    const auto old = render (t, x);
    t.dspRevision = 1;
    t.voiceFormants = { 0.0, 0.0, 0.0 };
    t.followVibrato = 1.0;
    const auto now = render (t, x);

    CHECK (now.left == old.left);
    CHECK (now.right == old.right);
}

TEST_CASE ("Harmony round 2 HARMONY-8: each voice's formant moves by its offset", "[harmony][p6r2]")
{
    // Round 1's target, 8 %, as for Formant.
    const auto [voiceFormant, globalFormant] = GENERATE (table<double, double> ({ { 3.0, 0.0 }, { -3.0, 0.0 }, { 6.0, 0.0 }, { -3.0, 2.0 } }));
    const auto f0 = 220.0;
    const auto x = vowel (steadyTrack (f0, 2.0));

    auto t = voiceOnly();
    t.semis = { 7, 0, 0 };
    t.formant = globalFormant;
    t.voiceFormants = { voiceFormant, 0.0, 0.0 };

    const auto result = render (t, x);
    const auto y = result.aligned (result.voice());
    const auto ratio = std::exp2 (7.0 / 12.0);
    const auto wantScale = std::exp2 ((globalFormant + voiceFormant) / 12.0);
    const auto scale = formantScale (y, (int) (0.4 * rate), (int) (0.4 * rate) + 32768, f0 * ratio);

    INFO ("voice " << voiceFormant << " st, Formant " << globalFormant << " st: envelope x" << scale << " (want x" << wantScale << ")");
    CHECK (std::abs (scale / wantScale - 1.0) <= 0.08);
}

TEST_CASE ("Harmony round 2 S3: Follow vibrato 0 % straightens the voice", "[harmony][p6r2]")
{
    // A lead with +-50 cents of vibrato at 5.5 Hz, Fixed +4. Model: +-5.9 cents left at Follow 0.
    const auto x = vowel (vibratoTrack (57.0, 2.0, 50.0, 5.5));

    const auto residual = [&x] (double follow)
    {
        auto t = voiceOnly();
        t.semis = { 4, 0, 0 };
        t.followVibrato = follow;
        const auto result = render (t, x);

        auto low = 1.0e9, high = -1.0e9;

        for (size_t h = 0; h < result.frames.size(); ++h)
        {
            const auto seconds = (double) h * result.hop / rate;

            if (seconds < 0.6 || seconds > 1.9 || ! result.frames[h].voiced)
                continue;

            const auto voice = result.frames[h].pitch + result.frames[h].offsets[0];
            low = std::min (low, voice);
            high = std::max (high, voice);
        }

        return (high - low) / 2.0 * 100.0;
    };

    const auto full = residual (1.0), none = residual (0.0), half = residual (0.5);
    CAPTURE (full, none, half);
    CHECK (full > 40.0);
    CHECK (none < 10.0);
    CHECK (half > 20.0);
    CHECK (half < 32.0);
}

TEST_CASE ("Harmony round 2 S3: at Follow 0 % a voice reaches a new note within 30 ms", "[harmony][p6r2]")
{
    // A steady A3, then B3 at 1 s, Fixed +4. The reference snaps when the sung semitone changes.
    std::vector<double> track ((size_t) (2.0 * rate));

    for (size_t i = 0; i < track.size(); ++i)
        track[i] = semitonesToHz ((double) i < rate ? 57.0 : 59.0);

    auto t = voiceOnly();
    t.semis = { 4, 0, 0 };
    t.followVibrato = 0.0;
    const auto result = render (t, vowel (track));

    // The first frame the detector puts on the new note.
    size_t arrived = 0;

    for (size_t h = 0; h < result.frames.size(); ++h)
        if (result.frames[h].voiced && result.frames[h].pitch > 58.9 && (double) h * result.hop > rate)
        {
            arrived = h;
            break;
        }

    REQUIRE (arrived > 0);

    auto worst = 0.0;
    const auto settle = (size_t) std::ceil (0.03 * rate / result.hop);

    for (size_t h = arrived + settle; h < result.frames.size() && (double) h * result.hop < 1.8 * rate; ++h)
        if (result.frames[h].voiced)
            worst = std::max (worst, std::abs (result.frames[h].pitch + result.frames[h].offsets[0] - 63.0) * 100.0);

    CAPTURE (arrived, worst);
    CHECK (worst < 20.0);
}

TEST_CASE ("Harmony round 2: the four parameters are appended, and new instances run revision 1", "[harmony][p6r2]")
{
    HarmonyProcessor processor;
    const auto& parameters = processor.getParameters();
    const auto idAt = [&] (int i) { return dynamic_cast<const juce::RangedAudioParameter*> (parameters[i])->getParameterID(); };
    const auto last = parameters.size() - 1;

    CHECK (idAt (last - 3) == "sopFormant");
    CHECK (idAt (last - 2) == "altoFormant");
    CHECK (idAt (last - 1) == "tenFormant");
    CHECK (idAt (last) == "followVibrato");
    CHECK (processor.getApvts().getParameter ("sopFormant")->convertFrom0to1 (processor.getApvts().getParameter ("sopFormant")->getDefaultValue()) == 0.0f);
    CHECK (processor.getApvts().getParameter ("followVibrato")->convertFrom0to1 (processor.getApvts().getParameter ("followVibrato")->getDefaultValue()) == 100.0f);
    CHECK (processor.getDspRevision() == 1);
}
