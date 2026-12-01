// Phase 6 for Soul Delay (docs/research/phase6/delay.md, section 6): P6-DELAY-2 (the loop's
// shaping shared with the output's when they're the same value) and P6-DELAY-3 (a shorter loop for
// plain taps) and P6-DELAY-4 (rings only for the taps in use), bit-exact for every project, and
// revision 1's P6-DELAY-1 (Mod rate and Random glide) and P6-DELAY-6 (Character Amount and Duck's
// threshold glide). LegacyDelayV174Dsp is DelayDsp as released in v1.7.4.

#include "DelayDsp.h"
#include "DelayProcessor.h"
#include "LegacyDelayV174Dsp.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double rate = 48000.0;
constexpr double pi = std::numbers::pi;

struct Stereo
{
    std::vector<float> left, right;
    explicit Stereo (int numSamples) : left ((size_t) numSamples, 0.0f), right ((size_t) numSamples, 0.0f) {}
    int size() const { return (int) left.size(); }
};

LegacyDelayV174Dsp::Targets toLegacy (const DelayDsp::Targets& now)
{
    LegacyDelayV174Dsp::Targets old;

    for (size_t t = 0; t < now.taps.size(); ++t)
    {
        const auto& n = now.taps[t];
        auto& o = old.taps[t];
        o.used = n.used; o.on = n.on; o.solo = n.solo; o.noteMode = n.noteMode; o.pingPong = n.pingPong;
        o.filtersInLoop = n.filtersInLoop; o.saturate = n.saturate; o.lengthMs = n.lengthMs; o.noteLength = n.noteLength;
        o.feedback = n.feedback; o.lowpassHz = n.lowpassHz; o.highpassHz = n.highpassHz; o.bits = n.bits;
        o.width = n.width; o.volumeGain = n.volumeGain; o.pan = n.pan;
        o.character = n.character; o.characterAmount = n.characterAmount; o.modRateHz = n.modRateHz;
        o.modDepthCents = n.modDepthCents; o.modRandom = n.modRandom; o.diffusion = n.diffusion;
        o.modShape = n.modShape; o.modStereoDegrees = n.modStereoDegrees;
        o.reverse = n.reverse; o.pitchSemitones = n.pitchSemitones;
    }

    old.bpm = now.bpm; old.wetGain = now.wetGain; old.dryGain = now.dryGain; old.outputGain = now.outputGain;
    old.smoothTime = now.smoothTime; old.bypass = now.bypass;
    old.duckAmountDb = now.duckAmountDb; old.duckThresholdDb = now.duckThresholdDb; old.duckReleaseMs = now.duckReleaseMs;
    old.swing = now.swing; old.fastTanh = now.fastTanh; old.freeze = now.freeze;
    old.hostPlaying = now.hostPlaying; old.hostPpq = now.hostPpq;
    return old;
}

// Two taps; each variant turns on a different set of features. Saturate is on in several, with
// Filters inside the loop (the default), the case P6-DELAY-2 shares.
DelayDsp::Targets variantTargets (int variant)
{
    DelayDsp::Targets t;
    t.taps[0].used = true;
    t.taps[0].feedback = 0.6;
    t.taps[0].lowpassHz = 6000.0;
    t.taps[0].modDepthCents = 12.0;
    t.taps[1].used = true;
    t.taps[1].noteMode = false;
    t.taps[1].lengthMs = 230.0;
    t.taps[1].feedback = 0.4;
    t.taps[1].pan = -0.5;
    t.dryGain = 0.7;

    switch (variant)
    {
        case 1: t.taps[0].saturate = true; t.taps[0].feedback = 1.05; t.taps[1].saturate = true; t.fastTanh = true; break;
        case 2: t.taps[0].saturate = true; t.taps[0].filtersInLoop = false; t.taps[1].bits = 10.0; t.taps[1].saturate = true; break;
        case 3: t.taps[0].character = DelayDsp::tape; t.taps[0].saturate = true; t.taps[1].character = DelayDsp::bbd; t.duckAmountDb = 12.0; break;
        case 4: t.taps[0].reverse = true; t.taps[0].saturate = true; t.taps[1].pitchSemitones = 7.0; t.taps[1].modRandom = 1.0; break;
        case 5: t.smoothTime = false; t.taps[1].diffusion = 0.5; t.taps[1].modDepthCents = 20.0; t.taps[0].pingPong = true; break;
        default: break;
    }

    return t;
}

// Settings moved while it plays: Mod rate, Random, Character Amount, Duck's threshold, Saturate.
void moveSettings (DelayDsp::Targets& t, int step)
{
    t.taps[0].modRateHz = step % 2 == 0 ? 0.8 : 3.0;
    t.taps[1].modRandom = step % 3 == 0 ? 0.3 : 0.9;
    t.taps[0].characterAmount = step % 2 == 0 ? 0.2 : 0.9;
    t.duckThresholdDb = step % 2 == 0 ? -30.0 : -12.0;
    t.taps[1].saturate = step % 4 >= 2;
}

// Renders a variant through today's engine at a revision and v1.7.4's in 300-sample blocks, with
// noise, changing the settings at four points when `moving`. Returns the samples that differ.
long long differences (int variant, int revision, bool moving)
{
    auto now = variantTargets (variant);
    now.dspRevision = revision;

    LegacyDelayV174Dsp legacy;
    DelayDsp current;
    legacy.prepare (rate);
    current.prepare (rate);
    legacy.snapToTargets (toLegacy (now));
    current.snapToTargets (now);

    std::mt19937 random (29);
    std::uniform_real_distribution<float> noise (-0.8f, 0.8f);
    Stereo a (96000);

    for (int i = 0; i < 30000; ++i)
        a.left[(size_t) i] = noise (random), a.right[(size_t) i] = noise (random);

    auto b = a;

    for (int start = 0, step = 0; start < a.size(); start += 300)
    {
        if (moving && (start == 18000 || start == 36000 || start == 54000 || start == 75000))
        {
            moveSettings (now, ++step);
            legacy.setTargets (toLegacy (now));
            current.setTargets (now);
        }

        const auto count = std::min (300, a.size() - start);
        float* first[] { a.left.data() + start, a.right.data() + start };
        float* second[] { b.left.data() + start, b.right.data() + start };
        legacy.process (first, 2, count);
        current.process (second, 2, count);
    }

    long long differing = 0;

    for (int i = 0; i < a.size(); ++i)
        differing += (a.left[(size_t) i] != b.left[(size_t) i] ? 1 : 0) + (a.right[(size_t) i] != b.right[(size_t) i] ? 1 : 0);

    return differing;
}

// The largest change from one sample to the next, from `from` on.
double worstStep (const std::vector<float>& x, int from)
{
    auto worst = 0.0;

    for (size_t i = (size_t) std::max (1, from); i < x.size(); ++i)
        worst = std::max (worst, std::abs ((double) x[i] - (double) x[i - 1]));

    return worst;
}

// One 20 ms tap, wet only, on a 1 kHz tone at -6 dBFS; `change` moves its settings at 0.3 s.
template <typename Change>
std::vector<float> renderTone (int revision, Change&& change)
{
    DelayDsp::Targets t;
    t.taps[0].used = true;
    t.taps[0].noteMode = false;
    t.taps[0].lengthMs = 20.0;
    t.dryGain = 0.0;
    t.dspRevision = revision;

    DelayDsp dsp;
    dsp.prepare (rate);
    change (t, false);
    dsp.snapToTargets (t);

    const auto numSamples = (int) (0.8 * rate);
    Stereo s (numSamples);

    for (int i = 0; i < numSamples; ++i)
        s.left[(size_t) i] = s.right[(size_t) i] = (float) (0.5 * std::sin (2.0 * pi * 1000.0 * i / rate));

    for (int start = 0; start < numSamples; start += 64)
    {
        if (start == 14400)
        {
            change (t, true);
            dsp.setTargets (t);
        }

        float* channels[] { s.left.data() + start, s.right.data() + start };
        dsp.process (channels, 2, std::min (64, numSamples - start));
    }

    return s.left;
}
} // namespace

TEST_CASE ("Delay P6: every project renders as v1.7.4, to the bit", "[delay][p6]")
{
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5);
    const auto moving = GENERATE (false, true);
    INFO ("variant " << variant << ", moving " << moving);
    CHECK (differences (variant, 0, moving) == 0);
}

TEST_CASE ("Delay P6: at revision 1, still settings render as v1.7.4, to the bit", "[delay][p6]")
{
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5);
    INFO ("variant " << variant);
    CHECK (differences (variant, DelayDsp::latestDspRevision, false) == 0);
}

TEST_CASE ("Delay P6-DELAY-1: at revision 1, moving Mod rate doesn't click", "[delay][p6]")
{
    // Depth 12 cents, Random 0, Rate jumping from 0.8 to 1.75 Hz: at revision 0 the read centre
    // jumps by about 72 samples, a click; at revision 1 it glides, so no step is much larger than
    // the tone's own (2 pi 1000 / 48000 x 0.5 = 0.0654). Model (docs/research/phase6/delay-model.py):
    // revision 0 15.1 times the tone's step, revision 1 1.07 times.
    const auto change = [] (DelayDsp::Targets& t, bool later)
    {
        t.taps[0].modDepthCents = 12.0;
        t.taps[0].modRandom = 0.0;
        t.taps[0].modRateHz = later ? 1.75 : 0.8;
    };

    const auto toneStep = 2.0 * pi * 1000.0 / rate * 0.5;
    const auto before = worstStep (renderTone (0, change), 4800);
    const auto after = worstStep (renderTone (DelayDsp::latestDspRevision, change), 4800);

    CAPTURE (toneStep, before, after);
    CHECK (before > 5.0 * toneStep);
    CHECK (after < 1.12 * toneStep);
}

TEST_CASE ("Delay P6-DELAY-1: at revision 1, moving Random doesn't click", "[delay][p6]")
{
    // Depth 30 cents at 0.5 Hz (a read swing of about 270 samples), Random 0 to 1. Model: revision
    // 0 10.8 times the tone's step, revision 1 1.20 times (the glide's own pitch change).
    const auto change = [] (DelayDsp::Targets& t, bool later)
    {
        t.taps[0].modDepthCents = 30.0;
        t.taps[0].modRateHz = 0.5;
        t.taps[0].modRandom = later ? 1.0 : 0.0;
    };

    const auto toneStep = 2.0 * pi * 1000.0 / rate * 0.5;
    const auto before = worstStep (renderTone (0, change), 4800);
    const auto after = worstStep (renderTone (DelayDsp::latestDspRevision, change), 4800);

    CAPTURE (toneStep, before, after);
    CHECK (before > 5.0 * toneStep);
    CHECK (after < 1.3 * toneStep);
}

TEST_CASE ("Delay P6-DELAY-6: at revision 1, Character Amount and Duck's threshold glide", "[delay][p6]")
{
    // Tape's Amount from 0 to 1 at once, and (separately) Duck at 12 dB with its threshold from
    // 0 to -40 dB on a steady tone: at revision 1 the tape glide steps the output no more than
    // the tone itself does, and the duck's change spreads over the glide.
    const auto tapeChange = [] (DelayDsp::Targets& t, bool later)
    {
        t.taps[0].character = DelayDsp::tape;
        t.taps[0].characterAmount = later ? 1.0 : 0.0;
    };

    const auto duckChange = [] (DelayDsp::Targets& t, bool later)
    {
        t.duckAmountDb = 12.0;
        t.duckThresholdDb = later ? -40.0 : 0.0;
    };

    // Tape: no step beyond the tone's own (2 pi 1000 / 48000 x 0.5 = 0.0654). Revision 0 jumps
    // straight to the darker Amount 1, so its steps are smaller still (run 46564865704: 0.0592 at
    // revision 0, 0.0650 at revision 1, the glide passing through the brighter settings).
    const auto toneStep = 2.0 * pi * 1000.0 / rate * 0.5;
    const auto tapeBefore = worstStep (renderTone (0, tapeChange), 14400);
    const auto tapeAfter = worstStep (renderTone (DelayDsp::latestDspRevision, tapeChange), 14400);
    CAPTURE (toneStep, tapeBefore, tapeAfter);
    CHECK (tapeAfter <= 1.02 * toneStep);

    // The duck: the output's level 2 ms after the change. At revision 0 the gain has already
    // moved most of its way (Duck's own 1 ms attack); at revision 1 the threshold is still
    // gliding, so less of it has.
    const auto levelAt = [] (const std::vector<float>& x, int from)
    {
        auto peak = 0.0;

        for (int i = from; i < from + 96; ++i)
            peak = std::max (peak, std::abs ((double) x[(size_t) i]));

        return peak;
    };

    const auto duckBefore = renderTone (0, duckChange);
    const auto duckAfter = renderTone (DelayDsp::latestDspRevision, duckChange);
    const auto steady = levelAt (duckBefore, 13000);
    const auto early0 = levelAt (duckBefore, 14400 + 96);
    const auto early1 = levelAt (duckAfter, 14400 + 96);
    const auto late0 = levelAt (duckBefore, 30000);
    const auto late1 = levelAt (duckAfter, 30000);

    CAPTURE (steady, early0, early1, late0, late1);
    CHECK (early1 > early0);
    CHECK (std::abs (late1 - late0) < 1.0e-3 * steady);
}

// P6-DELAY-3: each factory preset's settings, as the engine gets them (feedback, pan and gains as
// fractions), with two more taps that use none of Motion, Character, Diffusion, Pitch or Reverse,
// which the fast path takes.
DelayDsp::Targets presetTargets (int preset)
{
    constexpr double minus6dB = 0.5011872336272722;
    DelayDsp::Targets t;
    auto& a = t.taps[0];
    auto& b = t.taps[1];
    a.used = true;
    t.wetGain = minus6dB;

    const auto note = [] (int n, int feel) { return delay::NoteLength { n, feel, 1 }; };

    switch (preset)
    {
        case 1: a.noteMode = false; a.lengthMs = 110.0; a.feedback = 0.1; a.lowpassHz = 5000.0; break;            // Slapback
        case 2: a.noteLength = note (3, delay::dotted); a.feedback = 0.35; a.lowpassHz = 6000.0; break;            // 1/8 dotted
        case 3: a.noteLength = note (2, delay::straight); a.feedback = 0.45; a.pingPong = true; a.lowpassHz = 7000.0; break;
        case 4: a.noteLength = note (3, delay::triplet); a.feedback = 0.4; a.lowpassHz = 8000.0; break;           // Triplet echo
        case 5: a.noteLength = note (2, delay::straight); a.feedback = 0.5; a.bits = 10.0; a.lowpassHz = 3000.0;   // Lo-fi tape
                a.highpassHz = 150.0; a.saturate = true; t.smoothTime = false; break;
        case 6: a.noteMode = false; a.lengthMs = 8.0; a.pan = -1.0;                                                // Haas widener
                b.used = true; b.noteMode = false; b.lengthMs = 13.0; b.pan = 1.0; break;
        case 7: a.noteLength = note (2, delay::dotted); a.feedback = 0.45; a.character = DelayDsp::tape;           // Tape Echo
                a.characterAmount = 0.6; a.modDepthCents = 12.0; a.modRateHz = 0.6; break;
        case 8: a.noteLength = note (3, delay::straight); a.feedback = 0.35; a.character = DelayDsp::bbd;         // BBD Chorus Echo
                a.characterAmount = 0.5; a.modDepthCents = 20.0; a.modRateHz = 1.1; break;
        case 9: a.noteLength = note (2, delay::straight); a.feedback = 0.6; a.diffusion = 0.7; a.lowpassHz = 7000.0; a.pan = -0.6;
                b.used = true; b.noteLength = note (2, delay::dotted); b.feedback = 0.6; b.diffusion = 0.7; b.pan = 0.6;
                t.wetGain = 0.3981071705534972; break;                                                             // Diffused Wash (-8 dB)
        case 10: a.noteLength = note (2, delay::straight); a.feedback = 0.3; a.lowpassHz = 6000.0;                 // Ducked Vocal Echo
                 t.duckAmountDb = 12.0; t.duckThresholdDb = -30.0; break;
        default: t.wetGain = 1.0; break;                                                                           // Default
    }

    // One saturated tap with Filters outside the loop, and one crushed, high-passed, narrowed
    // ping-pong tap, both in ms mode.
    auto& c = t.taps[2];
    auto& d = t.taps[3];
    c.used = true; c.noteMode = false; c.lengthMs = 47.0; c.feedback = 0.7; c.saturate = true; c.filtersInLoop = false;
    d.used = true; d.noteMode = false; d.lengthMs = 310.0; d.feedback = 0.5; d.bits = 8.0; d.highpassHz = 300.0;
    d.pingPong = true; d.width = 0.4;
    return t;
}

// Changes that move taps between the fast path and the full one: a filter moving, a new time
// (a crossfade, or in tape mode a glide), Motion, Reverse, Freeze, Pitch and Diffusion switched on
// and back off, a tap muted. Mod rate, Random, Amount and Duck's threshold stay where they are, so
// revision 1 renders as v1.7.4 too.
void switchFeatures (DelayDsp::Targets& t, int step)
{
    auto& c = t.taps[2];
    auto& d = t.taps[3];

    switch (step % 8)
    {
        case 1: c.lowpassHz = 4000.0; d.lengthMs = 180.0; break;
        case 2: c.modDepthCents = 15.0; d.reverse = true; break;
        case 3: c.modDepthCents = 0.0; d.reverse = false; t.freeze = true; break;
        case 4: t.freeze = false; c.pitchSemitones = 5.0; d.on = false; break;
        case 5: c.pitchSemitones = 0.0; d.on = true; d.diffusion = 0.4; t.smoothTime = ! t.smoothTime; break;
        case 6: d.diffusion = 0.0; c.lengthMs = 61.0; c.feedback = 0.9; break;
        case 7: c.saturate = false; d.pingPong = false; d.bits = 24.0; break;
        default: c.lowpassHz = DelayDsp::lowpassOffHz; break;
    }
}

TEST_CASE ("Delay P6-DELAY-3: every preset with plain taps renders as v1.7.4 in random blocks, to the bit", "[delay][p6]")
{
    const auto preset = GENERATE (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10);
    const auto revision = GENERATE (0, DelayDsp::latestDspRevision);
    INFO ("preset " << preset << ", revision " << revision);

    auto now = presetTargets (preset);
    now.dspRevision = revision;

    LegacyDelayV174Dsp legacy;
    DelayDsp current;
    legacy.prepare (rate);
    current.prepare (rate);
    legacy.snapToTargets (toLegacy (now));
    current.snapToTargets (now);

    // Noise, with half a second of silence in every 1.5 s, so the loops decay as well as fill.
    std::mt19937 random (41u + (unsigned) preset);
    std::uniform_real_distribution<float> noise (-0.7f, 0.7f);
    Stereo a (6 * 48000);

    for (int i = 0; i < a.size(); ++i)
        if ((i / 24000) % 3 != 2)
            a.left[(size_t) i] = noise (random), a.right[(size_t) i] = noise (random);

    auto b = a;
    std::uniform_int_distribution<int> blockSize (1, 700);

    for (int start = 0, step = 0, nextSwitch = 9000; start < a.size();)
    {
        if (start >= nextSwitch)
        {
            switchFeatures (now, ++step);
            nextSwitch += 15000;
        }

        const auto count = std::min (blockSize (random), a.size() - start);
        float* first[] { a.left.data() + start, a.right.data() + start };
        float* second[] { b.left.data() + start, b.right.data() + start };
        legacy.setTargets (toLegacy (now));
        current.setTargets (now);
        legacy.process (first, 2, count);
        current.process (second, 2, count);
        start += count;
    }

    long long differing = 0;

    for (int i = 0; i < a.size(); ++i)
        differing += (a.left[(size_t) i] != b.left[(size_t) i] ? 1 : 0) + (a.right[(size_t) i] != b.right[(size_t) i] ? 1 : 0);

    CHECK (differing == 0);
}

TEST_CASE ("Delay P6-DELAY-10: the tail is unending while it can ring forever, finite on AU", "[delay][p6]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (const auto au : { false, true })
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (au ? juce::AudioProcessor::wrapperType_AudioUnit
                                                         : juce::AudioProcessor::wrapperType_VST3);
        DelayProcessor processor;
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
        INFO ("AU " << au);

        const auto set = [&] (const juce::String& id, float value)
        {
            auto& parameter = *processor.getApvts().getParameter (id);
            parameter.setValueNotifyingHost (parameter.convertTo0to1 (value));
        };

        const auto unending = [&] (double tail)
        {
            return au ? tail == fancy::FancyProcessor::unendingTailOnAuSeconds : std::isinf (tail);
        };

        CHECK (processor.getTailLengthSeconds() == delay::maxDelayMs * 0.001);

        set ("freeze", 1.0f);
        CHECK (unending (processor.getTailLengthSeconds()));
        set ("freeze", 0.0f);

        // A tap at 100 % rings forever; an unused tap at 100 % plays nothing.
        set (DelayProcessor::id (1, "fb"), 100.0f);
        CHECK (processor.getTailLengthSeconds() == delay::maxDelayMs * 0.001);
        set (DelayProcessor::id (1, "used"), 1.0f);
        CHECK (unending (processor.getTailLengthSeconds()));
        set (DelayProcessor::id (1, "fb"), 99.0f);
        CHECK (processor.getTailLengthSeconds() == delay::maxDelayMs * 0.001);
    }
}

// P6-DELAY-4: rings on demand. The keeper is stood in for by keepRings() between blocks, as an
// offline render does it.
TEST_CASE ("Delay P6-DELAY-4: rings only for taps in use, and the same output", "[delay][p6]")
{
    const auto numSamples = (int) (26.0 * rate);
    const auto addAt = (int) (0.5 * rate), removeAt = (int) (2.0 * rate), backAt = (int) (16.0 * rate);

    std::mt19937 random (41);
    std::normal_distribution<float> noise (0.0f, 0.2f);
    Stereo input (numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto on = (i / 12000) % 4 == 0;   // bursts
        input.left[(size_t) i] = on ? noise (random) : 0.0f;
        input.right[(size_t) i] = on ? 0.7f * noise (random) : 0.0f;
    }

    struct Result
    {
        std::vector<float> left, right;
        std::size_t bytesOneTap = 0, bytesTwoTaps = 0, bytesAfterRemove = 0;
        bool ringFreed = false, ringBack = false;
    };

    const auto render = [&] (bool onDemand)
    {
        DelayDsp dsp;
        dsp.setRingsOnDemand (onDemand);
        dsp.prepare (rate);

        DelayDsp::Targets t;
        t.taps[0].used = true;
        t.taps[0].noteMode = false;
        t.taps[0].lengthMs = 180.0;
        t.taps[0].feedback = 0.4;
        t.taps[1].noteMode = false;
        t.taps[1].lengthMs = 420.0;
        t.taps[1].feedback = 0.6;
        t.taps[1].pan = -0.5;
        t.dryGain = 0.5;

        const auto used = [&t]
        {
            std::array<bool, delay::maxTaps> u {};

            for (size_t i = 0; i < u.size(); ++i)
                u[i] = t.taps[i].used;

            return u;
        };

        Result r;
        r.left = input.left;
        r.right = input.right;

        dsp.keepRings (used());
        dsp.snapToTargets (t);
        r.bytesOneTap = dsp.getRingBytes();

        std::mt19937 sizes (7);
        std::uniform_int_distribution<int> size (1, 900);

        for (int start = 0; start < numSamples;)
        {
            const auto count = std::min (size (sizes), numSamples - start);

            if (start <= addAt && addAt < start + count)
                t.taps[1].used = true;

            if (start <= removeAt && removeAt < start + count)
                t.taps[1].used = false;

            if (start <= backAt && backAt < start + count)
            {
                r.ringFreed = ! dsp.hasRing (1);
                t.taps[1].used = true;
            }

            dsp.keepRings (used());
            dsp.setTargets (t);

            if (start <= addAt && addAt < start + count)
                r.bytesTwoTaps = dsp.getRingBytes();

            if (start <= backAt && backAt < start + count)
                r.ringBack = dsp.hasRing (1) && ! dsp.isTapAsleep (1);

            float* channels[] { r.left.data() + start, r.right.data() + start };
            dsp.process (channels, 2, count);
            start += count;

            if (start > removeAt + (int) (12.0 * rate) && start < backAt)
            {
                dsp.keepRings (used());
                r.bytesAfterRemove = dsp.getRingBytes();
            }
        }

        return r;
    };

    const auto eager = render (false);
    const auto lazy = render (true);

    REQUIRE (lazy.left == eager.left);
    REQUIRE (lazy.right == eager.right);

    // Every tap's ring up front, against only the ones in use.
    CHECK (eager.bytesOneTap == 16 * lazy.bytesOneTap);
    CHECK (lazy.bytesTwoTaps == 2 * lazy.bytesOneTap);

    // The removed tap slept once a ring's worth of silence had gone in, gave its ring back, and
    // got a new one when it was used again.
    CHECK (lazy.bytesAfterRemove == lazy.bytesOneTap);
    CHECK (lazy.ringFreed);
    CHECK (lazy.ringBack);
}

TEST_CASE ("Delay P6-DELAY-4: a tap without its ring yet stays asleep, then wakes", "[delay][p6]")
{
    DelayDsp dsp;
    dsp.setRingsOnDemand (true);
    dsp.prepare (rate);

    DelayDsp::Targets t;
    t.taps[0].used = true;
    std::array<bool, delay::maxTaps> used {};
    used[0] = true;
    dsp.keepRings (used);
    dsp.snapToTargets (t);

    Stereo s (256);
    float* channels[] { s.left.data(), s.right.data() };

    t.taps[2].used = true;
    dsp.setTargets (t);
    dsp.process (channels, 2, 256);
    CHECK (! dsp.hasRing (2));
    CHECK (dsp.isTapAsleep (2));

    used[2] = true;
    dsp.keepRings (used);
    dsp.setTargets (t);
    dsp.process (channels, 2, 256);
    CHECK (dsp.hasRing (2));
    CHECK (! dsp.isTapAsleep (2));
}

TEST_CASE ("Delay P6-DELAY-4: the plug-in holds rings for its used taps only", "[delay][p6]")
{
    DelayProcessor processor;
    processor.setPlayConfigDetails (2, 2, rate, 512);
    processor.prepareToPlay (rate, 512);

    const auto oneTap = processor.getRingBytes();
    CHECK (oneTap > 0);

    const auto added = processor.addTap (0);
    REQUIRE (added >= 0);
    CHECK (processor.getRingBytes() == 2 * oneTap);

    processor.releaseResources();
}

TEST_CASE ("delay p6 cpu measurement", "[.measure]")
{
    // Four saturated taps, Filters inside the loop (the default): P6-DELAY-2's case.
    constexpr int blockSize = 128, runs = 5;
    const auto numSamples = (int) (4.0 * rate);

    DelayDsp::Targets t;

    for (int tap = 0; tap < 4; ++tap)
    {
        t.taps[(size_t) tap].used = true;
        t.taps[(size_t) tap].saturate = true;
        t.taps[(size_t) tap].feedback = 0.7;
        t.taps[(size_t) tap].noteMode = false;
        t.taps[(size_t) tap].lengthMs = 100.0 + 70.0 * tap;
    }

    std::mt19937 random (3);
    std::uniform_real_distribution<float> noise (-0.5f, 0.5f);
    Stereo input (numSamples);

    for (int i = 0; i < numSamples; ++i)
        input.left[(size_t) i] = input.right[(size_t) i] = noise (random);

    const auto measure = [&] <typename Dsp, typename Targets> (const Targets& targets)
    {
        std::vector<double> results;

        for (int r = 0; r < runs; ++r)
        {
            Dsp dsp;
            dsp.prepare (rate);
            dsp.snapToTargets (targets);
            auto s = input;
            std::chrono::duration<double> spent {};

            for (int start = 0; start + blockSize <= numSamples; start += blockSize)
            {
                float* channels[] { s.left.data() + start, s.right.data() + start };
                const auto begin = std::chrono::steady_clock::now();
                dsp.setTargets (targets);
                dsp.process (channels, 2, blockSize);
                spent += std::chrono::steady_clock::now() - begin;
            }

            results.push_back (100.0 * spent.count() / ((double) numSamples / rate));
        }

        std::sort (results.begin(), results.end());
        return results[(size_t) runs / 2];
    };

    const auto old = measure.template operator()<LegacyDelayV174Dsp> (toLegacy (t));
    const auto now = measure.template operator()<DelayDsp> (t);

    std::printf ("delay p6 cpu (median of 5, 48 kHz, 128 samples, stereo), 4 saturated taps: v1.7.4 %.3f %%; today %.3f %% (%+.0f %%)\n",
                 old, now, 100.0 * (now / old - 1.0));

    // P6-DELAY-3: plain taps (Feedback 40 %, everything else at its default) take the fast path.
    for (const auto count : { 1, 4, 16 })
    {
        DelayDsp::Targets plain;

        for (int tap = 0; tap < count; ++tap)
        {
            plain.taps[(size_t) tap].used = true;
            plain.taps[(size_t) tap].feedback = 0.4;
            plain.taps[(size_t) tap].noteMode = false;
            plain.taps[(size_t) tap].lengthMs = 100.0 + 37.0 * tap;
        }

        const auto plainOld = measure.template operator()<LegacyDelayV174Dsp> (toLegacy (plain));
        const auto plainNow = measure.template operator()<DelayDsp> (plain);

        std::printf ("delay p6 cpu (median of 5, 48 kHz, 128 samples, stereo), %d plain taps: v1.7.4 %.3f %%; today %.3f %% (%+.0f %%)\n",
                     count, plainOld, plainNow, 100.0 * (plainNow / plainOld - 1.0));
    }

    // P6-DELAY-12: 16 modulated taps (Depth 10 cents), the interleaved rings' case.
    DelayDsp::Targets modulated;

    for (int tap = 0; tap < 16; ++tap)
    {
        modulated.taps[(size_t) tap].used = true;
        modulated.taps[(size_t) tap].feedback = 0.4;
        modulated.taps[(size_t) tap].noteMode = false;
        modulated.taps[(size_t) tap].lengthMs = 100.0 + 37.0 * tap;
        modulated.taps[(size_t) tap].modDepthCents = 10.0;
    }

    const auto modOld = measure.template operator()<LegacyDelayV174Dsp> (toLegacy (modulated));
    const auto modNow = measure.template operator()<DelayDsp> (modulated);

    std::printf ("delay p6 cpu (median of 5, 48 kHz, 128 samples, stereo), 16 modulated taps: v1.7.4 %.3f %%; today %.3f %% (%+.0f %%)\n",
                 modOld, modNow, 100.0 * (modNow / modOld - 1.0));

    SUCCEED();
}
