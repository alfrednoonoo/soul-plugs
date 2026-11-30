// Phase 6 for Soul Gate (docs/research/phase6/gate.md, section 6): P6-GATE-1, 4, 5, 7 and 13,
// bit-exact for every project, and revision 1's P6-GATE-2 (the machine on a held level), P6-GATE-3
// (Hold in expander mode) and P6-CORE-8 (the detector's cuts rest while off). LegacyGateV174Dsp is
// GateDsp as released in v1.7.4, on the frozen v1.7.4 crossover. The bounds of the GATE-2 and 3
// tests come from docs/research/phase6/gate-model.py (Hold 2 ms: 119 retriggers in 2 s for v1.7.4,
// none for revision 1; THD -33 and -22 dB for v1.7.4 at Release 100 and 20 ms, -156 dB for
// revision 1).
#include "GateDsp.h"
#include "LegacyGateV174Dsp.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double pi = std::numbers::pi;
constexpr double rate = 48000.0;

struct Stereo
{
    std::vector<float> left, right;
    explicit Stereo (int numSamples) : left ((size_t) numSamples, 0.0f), right ((size_t) numSamples, 0.0f) {}
    int size() const { return (int) left.size(); }
};

// Hits from -50 to -6 dBFS over a quiet floor, a low tone that hovers around the thresholds, and
// a stretch of silence; the right channel differs.
Stereo programme (int numSamples, unsigned seed)
{
    std::mt19937 random (seed);
    std::uniform_real_distribution<double> noise (-1.0, 1.0);
    Stereo s (numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto t = (double) i / rate;
        const auto hitIndex = i / 7000;
        const auto sinceHit = (double) (i % 7000) / rate;
        const auto hitDb = -50.0 + 44.0 * (double) ((hitIndex * 7) % 11) / 10.0;
        const auto hit = std::pow (10.0, hitDb / 20.0) * std::exp (-sinceHit / 0.06) * std::sin (2.0 * pi * (90.0 + 40.0 * (hitIndex % 3)) * sinceHit);
        const auto tone = std::pow (10.0, (-34.0 + 6.0 * std::sin (2.0 * pi * 0.7 * t)) / 20.0) * std::sin (2.0 * pi * 55.0 * t);
        const auto floor = 0.002 * noise (random);
        const auto silent = t > 1.0 && t < 1.15;

        s.left[(size_t) i] = silent ? 0.0f : (float) (hit + tone + floor);
        s.right[(size_t) i] = silent ? 0.0f : (float) (0.7 * hit + 0.5 * tone + 0.002 * noise (random) + 0.01 * std::sin (2.0 * pi * 3100.0 * t));
    }

    return s;
}

template <typename Targets>
void configure (Targets& t, int variant)
{
    t.thresholdDb = -30.0;
    t.holdMs = 20.0;
    t.releaseMs = 50.0;

    switch (variant)
    {
        case 1: t.highpassHz = 150.0; t.lowpassHz = 5000.0; t.rmsMs = 10.0; t.link = false; t.rangeDb = -40.0; break;
        case 2: t.lookahead = true; t.preOpenMs = 5.0; t.midi = true; t.velocityFromLevel = true; t.noiseGain = 0.1; t.dryGain = 0.1; break;
        case 3: t.duck = true; t.rangeDb = -20.0; break;
        case 4: t.ratio = 3.0; t.rangeDb = -60.0; t.holdMs = 0.0; break;
        case 5: t.upward = true; t.boostDb = 6.0; t.link = false; break;
        case 6: t.transient = true; t.riseDb = 6.0; t.midi = true; break;
        case 7: t.deBleed = 0.7; t.highpassHz = 400.0; t.link = false; t.rangeDb = -40.0; break;
        case 8: t.detector = 3; t.lookahead = true; break;   // sidechain L+R
        case 9: t.detector = 7; t.ratio = 2.0; break;          // Side
        case 10: t.midiIn = true; t.midi = true; break;
        case 11: t.bands = 3; t.crossoverLr48 = true; t.bandOffsetDb = { 0.0, 6.0, -3.0 }; t.bandDepth = { 1.0, 0.5, 0.8 }; t.rangeDb = -40.0; break;
        case 12: t.bands = 2; t.link = false; t.ratio = 2.0; t.rangeDb = -50.0; t.midi = true; break;
        case 13: t.preview = true; t.highpassHz = 300.0; t.detector = 6; break;   // Mid
        default: break;
    }
}

// Half-way: Threshold, Hysteresis, the cuts, Range, Pre-open and Link move.
template <typename Targets>
void change (Targets& t)
{
    t.thresholdDb -= 6.0;
    t.hysteresisDb = -3.0;
    t.highpassHz = t.highpassHz > 21.0 ? 20.0 : 250.0;
    t.lowpassHz = t.lowpassHz < 21000.0 ? 22000.0 : 3000.0;
    t.rangeDb = t.rangeDb < -100.0 ? -30.0 : -200.0;
    t.preOpenMs = 2.0;
    t.link = ! t.link;
}

struct Render
{
    Stereo audio;
    std::vector<std::uint8_t> midi;   // time (8 bytes) and the message's bytes, for every event
    std::vector<float> meters;        // per block: reduction, three band reductions
    std::vector<int> lights;          // per block: the light and the three bands' open flags
    std::vector<float> columns;       // every history column
};

// Detector moves (main, sidechain L+R, main) for the mono exit test.
enum class Moves { none, halfWay, detectorAround };

template <typename Dsp, typename Targets>
Render render (Targets targets, int numMain, const Stereo& input, const Stereo* key, Moves moves)
{
    Dsp dsp;
    dsp.prepare (rate);
    dsp.setHistoryColumns (3000);
    dsp.snapToTargets (targets);

    Render result { input, {}, {}, {}, {} };
    auto& signal = result.audio;
    constexpr int sizes[] { 333, 1, 64, 517, 7, 256, 1024 };
    auto turn = 0;
    auto changed = false;
    typename Dsp::HistoryColumn columns[64];

    for (int start = 0; start < signal.size(); ++turn)
    {
        if (moves == Moves::halfWay && ! changed && start >= signal.size() / 2)
        {
            change (targets);
            changed = true;
        }

        if (moves == Moves::detectorAround)
            targets.detector = start >= signal.size() / 3 && start < 2 * signal.size() / 3 ? 3 : 0;

        const auto count = std::min (sizes[turn % 7], signal.size() - start);
        float* main[] { signal.left.data() + start, signal.right.data() + start };
        const float* keys[] { nullptr, nullptr };

        if (key != nullptr)
        {
            keys[0] = key->left.data() + start;
            keys[1] = key->right.data() + start;
        }

        // The MIDI trigger: a note held for a while every seventh block.
        typename Dsp::IncomingNote notes[1];
        const auto noteCount = turn % 7 == 0 ? 1 : (turn % 7 == 3 ? 1 : 0);
        notes[0] = { std::min (5, count - 1), turn % 7 == 0 };

        dsp.setTargets (targets);
        dsp.setIncomingNotes (notes, noteCount);

        juce::MidiBuffer midi;
        dsp.process (main, numMain, keys, key != nullptr ? 2 : 0, count, &midi);

        for (const auto metadata : midi)
        {
            const auto time = (std::int64_t) (start + metadata.samplePosition);
            const auto* bytes = reinterpret_cast<const std::uint8_t*> (&time);
            result.midi.insert (result.midi.end(), bytes, bytes + sizeof (time));
            result.midi.insert (result.midi.end(), metadata.data, metadata.data + metadata.numBytes);
        }

        result.meters.insert (result.meters.end(), { dsp.takeReduction(), dsp.takeBandReduction (0), dsp.takeBandReduction (1), dsp.takeBandReduction (2) });
        result.lights.insert (result.lights.end(), { dsp.getLight(), (int) dsp.isBandOpen (0), (int) dsp.isBandOpen (1), (int) dsp.isBandOpen (2), dsp.getActiveBands() });

        for (int n; (n = dsp.popHistory (columns, 64)) > 0;)
            for (int c = 0; c < n; ++c)
                result.columns.insert (result.columns.end(), { columns[c].levelDb, columns[c].gainDb });

        start += count;
    }

    return result;
}

template <typename T>
bool sameBits (const std::vector<T>& a, const std::vector<T>& b)
{
    return a.size() == b.size() && (a.empty() || std::memcmp (a.data(), b.data(), a.size() * sizeof (T)) == 0);
}

void requireIdentical (const Render& now, const Render& old, int numMain)
{
    REQUIRE (now.columns.size() > 100);
    CHECK (sameBits (now.audio.left, old.audio.left));

    if (numMain > 1)
        CHECK (sameBits (now.audio.right, old.audio.right));

    CHECK (sameBits (now.midi, old.midi));
    CHECK (sameBits (now.meters, old.meters));
    CHECK (sameBits (now.lights, old.lights));
    CHECK (sameBits (now.columns, old.columns));
}

template <typename Dsp, typename Targets>
Render renderVariant (int variant, int revision, int numMain, Moves moves)
{
    Targets t;
    configure (t, variant);

    if constexpr (requires { t.dspRevision; })
        t.dspRevision = revision;

    const auto input = programme ((int) (2.0 * rate), 5);
    const auto key = programme ((int) (2.0 * rate), 9);
    const auto usesKey = variant == 8 || moves == Moves::detectorAround;
    return render<Dsp> (t, numMain, input, usesKey ? &key : nullptr, moves);
}

double thdDb (const std::vector<float>& y, double hz)
{
    // The last second: a whole number of cycles, so a plain DFT at each harmonic.
    const auto n = (int) rate;
    const auto from = (int) y.size() - n;
    const auto power = [&] (double f)
    {
        double re = 0.0, im = 0.0;

        for (int i = 0; i < n; ++i)
        {
            re += (double) y[(size_t) (from + i)] * std::cos (2.0 * pi * f * i / rate);
            im += (double) y[(size_t) (from + i)] * std::sin (2.0 * pi * f * i / rate);
        }

        return re * re + im * im;
    };

    auto harmonics = 0.0;

    for (int h = 2; h < 20; ++h)
        harmonics += power (hz * h);

    return 10.0 * std::log10 (std::max (harmonics, 1.0e-300) / power (hz));
}
} // namespace

TEST_CASE ("Gate P6: revision 0 renders, meters, lights and sends MIDI as v1.7.4, to the bit", "[gate][p6]")
{
    const auto variant = GENERATE (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13);
    const auto moves = GENERATE (Moves::none, Moves::halfWay);
    const auto numMain = GENERATE (2, 1);

    INFO ("variant " << variant << (moves == Moves::halfWay ? ", settings moved half-way" : "") << ", " << numMain << " main channel(s)");
    requireIdentical (renderVariant<GateDsp, GateDsp::Targets> (variant, 0, numMain, moves),
                      renderVariant<LegacyGateV174Dsp, LegacyGateV174Dsp::Targets> (variant, 0, numMain, moves), numMain);
}

TEST_CASE ("Gate P6-GATE-4: a mono bus whose detector moves to a stereo sidechain and back is v1.7.4's", "[gate][p6]")
{
    const auto variant = GENERATE (0, 1, 5, 11, 12);

    INFO ("variant " << variant);
    requireIdentical (renderVariant<GateDsp, GateDsp::Targets> (variant, 0, 1, Moves::detectorAround),
                      renderVariant<LegacyGateV174Dsp, LegacyGateV174Dsp::Targets> (variant, 0, 1, Moves::detectorAround), 1);
}

TEST_CASE ("Gate P6: revision 1 is v1.7.4's where it changes nothing (Transient, the MIDI trigger)", "[gate][p6]")
{
    // Neither hears the level's held value, and their cuts never come back from fully off.
    const auto variant = GENERATE (6, 10);
    const auto numMain = GENERATE (2, 1);

    INFO ("variant " << variant << ", " << numMain << " main channel(s)");
    requireIdentical (renderVariant<GateDsp, GateDsp::Targets> (variant, GateDsp::latestDspRevision, numMain, Moves::none),
                      renderVariant<LegacyGateV174Dsp, LegacyGateV174Dsp::Targets> (variant, 0, numMain, Moves::none), numMain);
}

TEST_CASE ("Gate P6-GATE-2: hysteresis holds on a bass tone at Threshold", "[gate][p6]")
{
    // A 60 Hz tone drifting +-1 dB around Threshold, Hysteresis -6 dB, Hold 2 ms: v1.7.4 re-arms at
    // every zero crossing of |x|^2 and re-triggers about twice a cycle; revision 1 opens once.
    const auto measure = [] (int revision)
    {
        GateDsp::Targets t;
        t.thresholdDb = -20.0;
        t.hysteresisDb = -6.0;
        t.attackMs = 0.5;
        t.holdMs = 2.0;
        t.releaseMs = 100.0;
        t.midi = true;
        t.dspRevision = revision;

        Stereo s ((int) (2.0 * rate));

        for (int i = 0; i < s.size(); ++i)
        {
            const auto t0 = (double) i / rate;
            s.left[(size_t) i] = s.right[(size_t) i] = (float) (std::pow (10.0, (-20.0 + std::sin (2.0 * pi * 0.5 * t0)) / 20.0) * std::sin (2.0 * pi * 60.0 * t0));
        }

        GateDsp dsp;
        dsp.prepare (rate);
        dsp.snapToTargets (t);

        auto noteOns = 0;

        for (int start = 0; start < s.size(); start += 256)
        {
            float* main[] { s.left.data() + start, s.right.data() + start };
            juce::MidiBuffer midi;
            dsp.setTargets (t);
            dsp.process (main, 2, nullptr, 0, std::min (256, s.size() - start), &midi);

            for (const auto metadata : midi)
                if (metadata.getMessage().isNoteOn())
                    ++noteOns;
        }

        return noteOns;
    };

    const auto now = measure (GateDsp::latestDspRevision);
    const auto old = measure (0);

    INFO ("note-ons: revision 1 " << now << ", revision 0 " << old);
    CHECK (now == 1);
    CHECK (old > 50);
}

TEST_CASE ("Gate P6-GATE-3: Hold keeps the expander from distorting a bass tone", "[gate][p6]")
{
    // A 50 Hz tone 5 dB under Threshold, Ratio 2:1, Attack 0.5 ms: v1.7.4's expander follows |x|^2
    // down at every zero crossing (THD -33 dB at Release 100 ms, -22 at 20 ms in the model).
    const auto releaseMs = GENERATE (100.0, 20.0);

    const auto measure = [releaseMs] (int revision, double& gainDb)
    {
        GateDsp::Targets t;
        t.thresholdDb = -20.0;
        t.ratio = 2.0;
        t.attackMs = 0.5;
        t.holdMs = 20.0;
        t.releaseMs = releaseMs;
        t.dspRevision = revision;

        const auto amplitude = std::pow (10.0, -25.0 / 20.0);
        Stereo s ((int) (2.0 * rate));

        for (int i = 0; i < s.size(); ++i)
            s.left[(size_t) i] = s.right[(size_t) i] = (float) (amplitude * std::sin (2.0 * pi * 50.0 * i / rate));

        GateDsp dsp;
        dsp.prepare (rate);
        dsp.snapToTargets (t);

        for (int start = 0; start < s.size(); start += 256)
        {
            float* main[] { s.left.data() + start, s.right.data() + start };
            dsp.setTargets (t);
            dsp.process (main, 2, nullptr, 0, std::min (256, s.size() - start), nullptr);
        }

        auto peak = 0.0;

        for (int i = s.size() - (int) rate; i < s.size(); ++i)
            peak = std::max (peak, (double) std::abs (s.left[(size_t) i]));

        gainDb = 20.0 * std::log10 (peak / amplitude);
        return thdDb (s.left, 50.0);
    };

    double gainNow = 0.0, gainOld = 0.0;
    const auto now = measure (GateDsp::latestDspRevision, gainNow);
    const auto old = measure (0, gainOld);

    INFO ("Release " << releaseMs << " ms: THD revision 1 " << now << " dB (gain " << gainNow << " dB), revision 0 " << old << " dB (gain " << gainOld << " dB)");
    CHECK (now < -100.0);
    CHECK (old > -45.0);
    CHECK (std::abs (gainNow + 5.0) < 0.05);   // the 2:1 curve's -5 dB, steady
}

TEST_CASE ("Gate P6-CORE-8: a detector cut that was fully off starts from rest", "[gate][p6]")
{
    // Preview plays what the detector hears: a 60 Hz and 3 kHz mix, Highpass off, then 1 kHz half-way.
    const auto measure = [] (int revision)
    {
        GateDsp::Targets t;
        t.preview = true;
        t.dspRevision = revision;

        Stereo s ((int) rate);

        for (int i = 0; i < s.size(); ++i)
            s.left[(size_t) i] = s.right[(size_t) i] = (float) (0.5 * std::sin (2.0 * pi * 60.0 * i / rate) + 0.2 * std::sin (2.0 * pi * 3000.0 * i / rate));

        GateDsp dsp;
        dsp.prepare (rate);
        dsp.snapToTargets (t);

        for (int start = 0; start < s.size(); start += 128)
        {
            if (start >= s.size() / 2)
                t.highpassHz = 1000.0;

            float* main[] { s.left.data() + start, s.right.data() + start };
            dsp.setTargets (t);
            dsp.process (main, 2, nullptr, 0, std::min (128, s.size() - start), nullptr);
        }

        return s.left;
    };

    const auto now = measure (GateDsp::latestDspRevision);
    const auto old = measure (0);
    const auto half = now.size() / 2;

    CHECK (std::memcmp (now.data(), old.data(), half * sizeof (float)) == 0);
    CHECK (std::memcmp (now.data() + half, old.data() + half, (now.size() - half) * sizeof (float)) != 0);

    for (const auto x : now)
        REQUIRE (std::isfinite (x));
}

// CPU before and after, in the same run: v1.7.4's engine against a new instance, at the gate cpu
// rows' settings with a finite Range (so the meters' log10 runs), on a stereo and a mono bus, and
// with three bands.
TEST_CASE ("gate p6 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, blocks = 6000, runs = 5;

    const auto measure = [] (auto& dsp, auto targets, int numMain)
    {
        dsp.prepare (rate);
        dsp.snapToTargets (targets);

        std::mt19937 random (8);
        std::uniform_real_distribution<float> noise (-0.25f, 0.25f);
        float left[blockSize], right[blockSize];
        float* channels[] { left, right };
        std::chrono::duration<double> spent {};

        for (int block = 0; block < blocks; ++block)
        {
            // Loud for a fifth of the time, as the gate cpu rows: the gate opens and closes.
            const auto loud = block % 50 < 10;

            for (int i = 0; i < blockSize; ++i)
            {
                left[i] = noise (random) * (loud ? 1.0f : 0.01f);
                right[i] = noise (random) * (loud ? 1.0f : 0.01f);
            }

            juce::MidiBuffer midi;
            const auto start = std::chrono::steady_clock::now();
            dsp.setTargets (targets);
            dsp.process (channels, numMain, nullptr, 0, blockSize, &midi);
            spent += std::chrono::steady_clock::now() - start;
        }

        return 100.0 * spent.count() / ((double) (blocks * blockSize) / rate);
    };

    struct Row { const char* name; int numMain; int bands; };

    for (const auto& row : { Row { "stereo", 2, 1 }, Row { "mono", 1, 1 }, Row { "stereo, 3 bands", 2, 3 } })
    {
        std::vector<double> old, now;

        for (int run = 0; run < runs; ++run)
        {
            LegacyGateV174Dsp::Targets o;
            GateDsp::Targets n;
            o.thresholdDb = n.thresholdDb = -30.0;
            o.rangeDb = n.rangeDb = -40.0;
            o.bands = n.bands = row.bands;
            n.dspRevision = GateDsp::latestDspRevision;

            LegacyGateV174Dsp a;
            GateDsp b;
            old.push_back (measure (a, o, row.numMain));
            now.push_back (measure (b, n, row.numMain));
        }

        std::sort (old.begin(), old.end());
        std::sort (now.begin(), now.end());

        const auto o = old[runs / 2], n = now[runs / 2];
        std::printf ("gate p6 cpu (median of %d, 48 kHz, 128 samples, Range -40 dB), %s: v1.7.4 %.3f %%; today %.3f %% (%+.0f %%)\n",
                     runs, row.name, o, n, 100.0 * (n / o - 1.0));
    }

    SUCCEED();
}
