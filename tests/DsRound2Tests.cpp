// Phase 6 round 2 for Soul DS and DS-Mini (docs/phase6-design/ds.md): the engine's revision 3
// (DS-S1, the band's energy over 5 ms; DS-S2, Shelf is a shelf), DS-Mini's mapping and Auto Amount
// on it (DSMINI-S1, DSMINI-2), DS-7's Lookahead 10 and 15 ms, and DS-9's measurement.
// LegacyDeEsserV175 is fancy::dsp::DeEsser before round 2 (revisions 0 to 2).
// The figures are from tools run on round 2's port of the engine (docs/research/phase6/sound/
// ds-sound-model.py) with S1 and the -16 dB offset, quoted at each test.
#include <fancy/dsp/DeEsser.h>
#include "LegacyDeEsserV175.h"
#include "DeEsserSignals.h"

#if FANCY_HAS_DS
 #include "DsProcessor.h"
#endif

#if FANCY_HAS_DSMINI
 #include "DsMiniProcessor.h"
#endif

#include <juce_dsp/juce_dsp.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <utility>
#include <vector>

using namespace deesser_test;
using fancy::dsp::DeEsser;
using fancy::dsp::LegacyDeEsserV175;

namespace
{
constexpr double pi = std::numbers::pi;

// The test voice on the left; on the right a quieter copy 37 samples late, with a 2.7 kHz tone.
Stereo programme()
{
    const Voice voice (-18.0, -6.0, 2.0);
    auto s = voice.audio;

    for (int i = 0; i < s.size(); ++i)
        s.right[(size_t) i] = (float) (0.8 * (i >= 37 ? voice.audio.left[(size_t) (i - 37)] : 0.0f)
                                       + 0.01 * std::sin (2.0 * pi * 2700.0 * i / rate));

    return s;
}

Stereo keyProgramme()
{
    const Voice voice (-24.0, 0.0, 2.0);
    auto s = voice.audio;

    for (auto& x : s.right)
        x *= 0.7f;

    return s;
}

// The enum values are the same in both engines. 13 and 14 are DS-7's new Lookahead choices,
// which the old engine doesn't have, so they run only on the new one.
template <typename Targets>
void configure (Targets& t, int variant)
{
    switch (variant)
    {
        case 1: t.shelf = true; break;
        case 2: t.shelf = true; t.hiss = true; t.relative = false; t.thresholdDb = -50.0; t.rangeDb = -9.0; break;
        case 3: t.wide = true; t.link = false; t.lookahead = DeEsser::lookahead1; break;
        case 4: t.linearPhase = true; t.lookahead = DeEsser::lookahead2; break;
        case 5: t.dual = true; t.slopeStages = 2; break;
        case 6: t.dual = true; t.linearPhase = true; t.shelf = true; break;
        case 7: t.detector = DeEsser::mainMid; t.slopeStages = 4; t.relative = false; t.thresholdDb = -30.0; break;
        case 8: t.detector = DeEsser::sideLR; t.link = false; break;
        case 9: t.detector = DeEsser::sideL; t.reduce = DeEsser::reduceMid; break;
        case 10: t.reduce = DeEsser::reduceSide; t.listen = true; t.lookahead = DeEsser::lookahead5; break;
        case 11: t.detector = DeEsser::mainL; t.wide = true; t.dual = true; t.link = false; break;
        case 12: t.linearPhase = true; t.link = false; t.dual = true; t.shelf = true; t.wide = true; break;
        default: break;
    }
}

constexpr int numVariants = 13;

template <typename Targets>
void change (Targets& t)
{
    t.thresholdDb += 6.0;
    t.rangeDb -= 4.0;
    t.freqHz = 7500.0;
    t.widthOctaves = 1.5;
    t.link = ! t.link;
    t.dual = ! t.dual;
    t.lowThresholdDb = -26.0;
}

struct Render
{
    Stereo audio;
    std::vector<float> columns, meters;
    int latency = 0;
};

// Through the engine in uneven blocks.
template <typename Dsp, typename Targets>
Render render (Targets targets, int numMain, const Stereo& input, const Stereo* key, int numKey, bool changeHalfWay)
{
    Dsp dsp;
    dsp.setTargets (targets);
    dsp.setSynchronousDesign (true);
    dsp.prepare (rate);
    dsp.setHistoryColumns (3000);

    Render result { input, {}, {}, 0 };
    auto& signal = result.audio;
    constexpr int sizes[] { 333, 1, 64, 517, 7, 256, 1024 };
    auto turn = 0;
    auto changed = false;
    typename Dsp::HistoryColumn columns[64];

    for (int start = 0; start < signal.size(); ++turn)
    {
        if (changeHalfWay && ! changed && start >= signal.size() / 2)
        {
            change (targets);
            changed = true;
        }

        const auto count = std::min (sizes[turn % 7], signal.size() - start);
        float* main[] { signal.left.data() + start, signal.right.data() + start };
        const float* keys[] { nullptr, nullptr };

        if (key != nullptr && numKey > 0)
        {
            keys[0] = key->left.data() + start;
            keys[1] = numKey > 1 ? key->right.data() + start : nullptr;
        }

        dsp.setTargets (targets);
        dsp.process (main, numMain, keys, key != nullptr ? numKey : 0, count);

        for (int n; (n = dsp.popHistory (columns, 64)) > 0;)
            for (int c = 0; c < n; ++c)
                result.columns.insert (result.columns.end(), { columns[c].levelDb, columns[c].reductionDb, columns[c].lowLevelDb, columns[c].lowReductionDb });

        result.meters.insert (result.meters.end(), { dsp.levelMeter.take (0), dsp.levelMeter.take (1), dsp.lowLevelMeter.take (0),
                                                     dsp.lowLevelMeter.take (1), dsp.takeReduction(), dsp.takeLowReduction() });
        start += count;
    }

    result.latency = dsp.getLatencySamples();
    return result;
}

bool sameBits (const std::vector<float>& a, const std::vector<float>& b)
{
    return a.size() == b.size() && (a.empty() || std::memcmp (a.data(), b.data(), a.size() * sizeof (float)) == 0);
}

template <typename Dsp, typename Targets>
Render renderVariant (int variant, int revision, int numMain, int numKey, bool changeHalfWay)
{
    Targets t;
    configure (t, variant);
    t.dspRevision = revision;

    static const auto input = programme();
    static const auto key = keyProgramme();
    return render<Dsp> (t, numMain, input, &key, numKey, changeHalfWay);
}

// Steady-state runs: the engine in 256-sample blocks, no sidechain unless given.
Stereo run (const DeEsser::Targets& targets, Stereo signal, const Stereo* key = nullptr)
{
    DeEsser dsp;
    dsp.setTargets (targets);
    dsp.setSynchronousDesign (true);
    dsp.prepare (rate);

    for (int start = 0; start < signal.size(); start += 256)
    {
        const auto count = std::min (256, signal.size() - start);
        float* main[] { signal.left.data() + start, signal.right.data() + start };
        const float* keys[] { key != nullptr ? key->left.data() + start : nullptr, key != nullptr ? key->right.data() + start : nullptr };
        dsp.setTargets (targets);
        dsp.process (main, 2, keys, key != nullptr ? 2 : 0, count);
    }

    return signal;
}

// The model's 4-9 kHz measure: two 6 kHz band-passes at Q 0.9, each segment filtered from rest,
// output against input energy in dB.
double highChangeDb (const Stereo& input, const Stereo& output, const std::vector<Segment>& segments)
{
    fancy::dsp::SvfCoefficients band;
    band.set (6000.0, 0.9, rate);

    const auto energy = [&] (const std::vector<float>& x, const Segment& segment)
    {
        fancy::dsp::Svf first, second;
        auto sum = 0.0;

        for (int i = segment.start; i < segment.end; ++i)
        {
            const auto once = band.k * first.tick (band, (double) x[(size_t) i]).band;
            const auto twice = band.k * second.tick (band, once).band;
            sum += twice * twice;
        }

        return sum;
    };

    auto in = 0.0, out = 0.0;

    for (const auto& segment : segments)
    {
        in += energy (input.left, segment);
        out += energy (output.left, segment);
    }

    return 10.0 * std::log10 (out / in);
}

#if FANCY_HAS_DS || FANCY_HAS_DSMINI
[[maybe_unused]] Stereo renderProcessor (fancy::FancyProcessor& processor, const Stereo& input, int blockSize = 256)
{
    processor.setNonRealtime (true);
    processor.prepareToPlay (rate, blockSize);

    const auto channels = juce::jmax (processor.getTotalNumInputChannels(), processor.getTotalNumOutputChannels());
    juce::AudioBuffer<float> buffer (channels, blockSize);
    juce::MidiBuffer midi;
    auto output = input;

    for (int start = 0; start < input.size(); start += blockSize)
    {
        const auto count = std::min (blockSize, input.size() - start);
        buffer.setSize (channels, count, false, false, true);
        buffer.clear();
        buffer.copyFrom (0, 0, input.left.data() + start, count);
        buffer.copyFrom (1, 0, input.right.data() + start, count);
        processor.processBlock (buffer, midi);
        midi.clear();
        std::copy (buffer.getReadPointer (0), buffer.getReadPointer (0) + count, output.left.data() + start);
        std::copy (buffer.getReadPointer (1), buffer.getReadPointer (1) + count, output.right.data() + start);
    }

    processor.releaseResources();
    return output;
}
#endif
} // namespace

TEST_CASE ("DS round 2: revisions 0 to 2 render, meter and draw their history as before round 2, to the bit", "[ds][round2]")
{
    const auto variant = GENERATE (range (0, numVariants));
    const auto revision = GENERATE (0, 1, 2);
    const auto changeHalfWay = GENERATE (false, true);
    const auto numMain = GENERATE (2, 1);
    const auto numKey = GENERATE (2, 0);

    const auto now = renderVariant<DeEsser, DeEsser::Targets> (variant, revision, numMain, numKey, changeHalfWay);
    const auto old = renderVariant<LegacyDeEsserV175, LegacyDeEsserV175::Targets> (variant, revision, numMain, numKey, changeHalfWay);

    INFO ("variant " << variant << ", revision " << revision << (changeHalfWay ? ", settings moved half-way" : "") << ", "
                     << numMain << " main and " << numKey << " sidechain channel(s)");
    REQUIRE (now.columns.size() > 100);
    CHECK (now.latency == old.latency);
    CHECK (sameBits (now.audio.left, old.audio.left));
    CHECK (sameBits (now.audio.right, old.audio.right));
    CHECK (sameBits (now.columns, old.columns));
    CHECK (sameBits (now.meters, old.meters));
}

TEST_CASE ("DS round 2: revision 3 runs every variant, the new Lookahead choices too, with finite output", "[ds][round2]")
{
    const auto variant = GENERATE (range (0, numVariants + 2));
    const auto changeHalfWay = GENERATE (false, true);

    DeEsser::Targets t;
    configure (t, variant < numVariants ? variant : 0);
    t.dspRevision = 3;

    if (variant == numVariants)
        t.lookahead = DeEsser::lookahead10;
    else if (variant == numVariants + 1)
        t.lookahead = DeEsser::lookahead15;

    static const auto input = programme();
    static const auto key = keyProgramme();
    const auto result = render<DeEsser> (t, 2, input, &key, 2, changeHalfWay);

    INFO ("variant " << variant);

    for (size_t i = 0; i < result.audio.left.size(); ++i)
        REQUIRE ((std::isfinite (result.audio.left[i]) && std::isfinite (result.audio.right[i])));
}

// DS-S1. Model: the Threshold that cuts the bursts' 4-9 kHz by 6 dB (Range -24) is -31.0 dB, and
// there the vowels' 4-9 kHz lose 0.24 dB (0.97 at revision 0's 6 dB Threshold, round 2's model).
TEST_CASE ("DS round 2 S1: a 6 dB cut on the bursts' 4-9 kHz leaves the vowels' within 0.4 dB", "[ds][round2]")
{
    const Voice voice (-18.0);

    const auto measure = [&] (int revision)
    {
        DeEsser::Targets t;
        t.rangeDb = -24.0;
        t.dspRevision = revision;

        auto low = -60.0, high = 0.0;

        for (int step = 0; step < 12; ++step)
        {
            t.thresholdDb = 0.5 * (low + high);
            const auto output = run (t, voice.audio);

            if (highChangeDb (voice.audio, output, voice.bursts) < -6.0)
                low = t.thresholdDb;
            else
                high = t.thresholdDb;
        }

        t.thresholdDb = low;
        const auto output = run (t, voice.audio);
        return std::array<double, 3> { low, highChangeDb (voice.audio, output, voice.bursts), highChangeDb (voice.audio, output, voice.vowels) };
    };

    const auto before = measure (2);
    const auto now = measure (3);

    std::printf ("ds round 2 S1: a 6 dB cut on the bursts' 4-9 kHz: revision 2 at Threshold %.2f, vowels' 4-9 kHz %.3f dB; "
                 "revision 3 at %.2f, vowels' %.3f dB\n", before[0], before[2], now[0], now[2]);
    CHECK (now[1] < -5.9);
    CHECK (now[1] > -6.5);
    CHECK (now[2] > -0.4);
    CHECK (now[2] > before[2]);
}

// DS-S1. Wide, the main input a steady 0.5 and the voice on the sidechain, so the output is the
// gain. Model, Release 5 ms at the defaults: the cut is under 1 dB 17.8 ms after a burst at worst
// (over 400 ms at revision 0 whatever Release says, round 2's model).
TEST_CASE ("DS round 2 S1: at Release 5 ms the cut is under 1 dB within 40 ms of a burst's end", "[ds][round2]")
{
    const Voice voice (-18.0);

    const auto worstMs = [&] (int revision)
    {
        DeEsser::Targets t;
        t.wide = true;
        t.detector = DeEsser::sideLR;
        t.releaseMs = 5.0;
        t.dspRevision = revision;

        Stereo main (voice.audio.size());
        std::fill (main.left.begin(), main.left.end(), 0.5f);
        std::fill (main.right.begin(), main.right.end(), 0.5f);

        const auto output = run (t, main, &voice.audio);
        auto worst = 0.0, deepest = 0.0;

        for (const auto& burst : voice.bursts)
        {
            auto i = burst.end;

            while (i < output.size() && 20.0 * std::log10 ((double) output.left[(size_t) i] / 0.5) < -1.0)
                ++i;

            worst = std::max (worst, 1000.0 * (i - burst.end) / rate);

            for (int j = burst.start; j < burst.end; ++j)
                deepest = std::min (deepest, 20.0 * std::log10 ((double) output.left[(size_t) j] / 0.5));
        }

        return std::pair { worst, deepest };
    };

    const auto [before, beforeDepth] = worstMs (2);
    const auto [now, nowDepth] = worstMs (3);

    std::printf ("ds round 2 S1: Release 5 ms, the cut under 1 dB after a burst: revision 2 %.1f ms (deepest %.1f dB), "
                 "revision 3 %.1f ms (deepest %.1f dB)\n", before, beforeDepth, now, nowDepth);
    CHECK (nowDepth < -6.0);
    CHECK (now < 40.0);
    CHECK (before > 100.0);
}

// DS-S2. A steady 12 dB cut (Range -12, a loud key far over an absolute Threshold), Freq 6.2 kHz,
// Shelf, Split: the main input's sines measured once settled. Model (round 2's, part 5): 3 kHz -0.7,
// 4 kHz -1.9, 5 kHz -3.7, 6 kHz -5.6, 8 kHz -8.9, 10 kHz -10.7, 16 kHz -11.9 dB; revision 2 lifts
// 5 kHz by 1.5 dB.
TEST_CASE ("DS round 2 S2: Shelf is a high shelf: no lift, half the cut at Freq, the whole cut at 16 kHz", "[ds][round2]")
{
    const auto response = [] (int revision, double hz)
    {
        DeEsser::Targets t;
        t.shelf = true;
        t.relative = false;
        t.thresholdDb = -60.0;
        t.rangeDb = -12.0;
        t.detector = DeEsser::sideLR;
        t.dspRevision = revision;

        const auto n = (int) (1.0 * rate);
        Stereo main (n), key (n);

        for (int i = 0; i < n; ++i)
        {
            main.left[(size_t) i] = main.right[(size_t) i] = (float) (0.25 * std::sin (2.0 * pi * hz * i / rate));
            key.left[(size_t) i] = key.right[(size_t) i] = (float) (0.5 * std::sin (2.0 * pi * 6200.0 * i / rate));
        }

        const auto output = run (t, main, &key);
        auto in = 0.0, out = 0.0;

        // The last half second: a whole number of cycles of every frequency measured.
        for (int i = n / 2; i < n; ++i)
        {
            in += (double) main.left[(size_t) i] * main.left[(size_t) i];
            out += (double) output.left[(size_t) i] * output.left[(size_t) i];
        }

        return 10.0 * std::log10 (out / in);
    };

    auto highest = -100.0;

    for (const auto hz : { 1000.0, 2000.0, 3000.0, 4000.0, 5000.0, 6200.0, 8000.0, 10000.0, 12000.0, 16000.0 })
    {
        const auto before = response (2, hz), now = response (3, hz);
        std::printf ("ds round 2 S2: %5.0f Hz: revision 2 %+.2f dB, revision 3 %+.2f dB\n", hz, before, now);
        highest = std::max (highest, now);

        if (hz == 5000.0)
            CHECK (before > 0.5);

        if (hz == 6200.0)
            CHECK (std::abs (now - -6.0) < 0.5);

        if (hz == 16000.0)
            CHECK (std::abs (now - -12.0) < 0.5);
    }

    CHECK (highest < 0.1);
}

// DS-S2: with no reduction the shelf's output is its input, to the bit, as the bell's is.
TEST_CASE ("DS round 2 S2: the shelf with nothing to cut passes the input untouched", "[ds][round2]")
{
    const Voice voice (-40.0, -6.0, 1.0);

    DeEsser::Targets t;
    t.shelf = true;
    t.relative = false;
    t.thresholdDb = 0.0;
    t.dspRevision = 3;

    const auto output = run (t, voice.audio);
    CHECK (output.left == voice.audio.left);
    CHECK (output.right == voice.audio.right);
}

// DS-7: the new choices' latency, and the first 1 ms of a burst already cut, as at 2 ms.
TEST_CASE ("DS round 2 DS-7: Lookahead 10 and 15 ms report their latency and cut the first 1 ms of a burst", "[ds][round2]")
{
    const auto choice = GENERATE ((int) DeEsser::lookahead10, (int) DeEsser::lookahead15);
    const auto expected = choice == DeEsser::lookahead10 ? 480 : 720;
    const Voice voice (-18.0);

    DeEsser::Targets t;
    t.lookahead = choice;

    DeEsser probe;
    probe.setTargets (t);
    probe.prepare (rate);
    CHECK (probe.getLatencySamples() == expected);

    t.bypass = true;
    const auto bypassed = run (t, voice.audio);
    auto identical = true;

    for (int i = expected; i < bypassed.size(); ++i)
        identical = identical && bypassed.left[(size_t) i] == voice.audio.left[(size_t) (i - expected)];

    CHECK (identical);

    t.bypass = false;
    std::vector<Segment> onsets;

    for (const auto& burst : voice.bursts)
        onsets.push_back ({ burst.start, burst.start + (int) (0.001 * rate) });

    const auto cut = changeDb (voice.audio, run (t, voice.audio), onsets, expected);
    std::printf ("ds round 2 DS-7: Lookahead %d samples, the first 1 ms of each burst %.2f dB\n", expected, cut);
    CHECK (cut <= -3.0);
}

#if FANCY_HAS_DS
TEST_CASE ("DS round 2: Lookahead lists 10 and 15 ms after 5 ms, and a new instance runs revision 3", "[ds][round2]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    DsProcessor ds;
    auto* lookahead = dynamic_cast<juce::AudioParameterChoice*> (ds.getApvts().getParameter ("lookahead"));
    REQUIRE (lookahead != nullptr);
    CHECK (lookahead->choices == juce::StringArray { "Off", "1 ms", "2 ms", "5 ms", "10 ms", "15 ms" });
    CHECK (! lookahead->isAutomatable());
    CHECK (ds.getDspRevision() == 3);

    ds.setParameter ("lookahead", 5.0f);
    CHECK (ds.readTargets().lookahead == DeEsser::lookahead15);

    ds.prepareToPlay (rate, 256);
    CHECK (ds.getLatencySamples() == 720);
    ds.releaseResources();
}
#endif

#if FANCY_HAS_DSMINI
TEST_CASE ("DS-Mini round 2 DSMINI-S1: Amount maps to -24 - Amount at revision 3, as before at 2, Hiss unchanged", "[dsmini][round2]")
{
    const auto now = DsMiniProcessor::mapProfile (0, 5.0f, 3);
    const auto before = DsMiniProcessor::mapProfile (0, 5.0f, 2);
    const auto hissNow = DsMiniProcessor::mapProfile (DsMiniProcessor::hissProfile, 5.0f, 3);
    const auto hissBefore = DsMiniProcessor::mapProfile (DsMiniProcessor::hissProfile, 5.0f, 2);

    CHECK (now.threshold == -29.0f);
    CHECK (now.range == -9.0f);
    CHECK (before.threshold == -20.0f);
    CHECK (before.range == -9.0f);
    CHECK (hissNow.threshold == hissBefore.threshold);
    CHECK (hissNow.range == hissBefore.range);
    CHECK (DsMiniProcessor::mapProfile (0, 0.0f, 3).range == 0.0f);
}

// Model (Female voice profile, revision 3): the bursts' 4-9 kHz cut 1.4, 2.8, 4.0, 5.0, 5.9, 6.6,
// 7.3, 7.9, 8.6 and 9.2 dB at Amount 1 to 10; the vowels' 0.21 dB at Amount 5.
TEST_CASE ("DS-Mini round 2: the default cuts the bursts' 4-9 kHz by 5 dB with the vowels' under 0.4, deeper at every step", "[dsmini][round2]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const Voice voice (-18.0);

    auto previous = 0.0;

    for (int amount = 1; amount <= 10; ++amount)
    {
        DsMiniProcessor mini;
        CHECK (mini.getDspRevision() == 3);
        mini.setParameter ("amount", (float) amount);

        const auto output = renderProcessor (mini, voice.audio);
        const auto bursts = highChangeDb (voice.audio, output, voice.bursts);
        const auto vowels = highChangeDb (voice.audio, output, voice.vowels);
        std::printf ("dsmini round 2: Female voice, Amount %d: bursts' 4-9 kHz %.2f dB, vowels' %.3f dB, vowels full band %.3f dB\n",
                     amount, bursts, vowels, changeDb (voice.audio, output, voice.vowels));

        INFO ("Amount " << amount);
        CHECK (bursts < previous - 0.2);
        previous = bursts;

        if (amount == 5)
        {
            CHECK (bursts <= -5.0);
            CHECK (vowels > -0.4);
        }
    }
}
#endif

// DS-9 (decision D8): Wide multiplies the whole signal by the gain, and the gain's own content above
// 9 kHz moves a 15 kHz tone past Nyquist, where it folds. The gain is measured with a steady main
// input; a 6 kHz key with abrupt 50 ms bursts makes it move as fast as it can (Attack 0.5 ms) to a
// 12 dB cut. The folded power is the tone's power times the gain's above 9 kHz, halved (the half
// that lands above Nyquist). Only over -90 dBFS does 2x get a note of its own.
TEST_CASE ("ds round 2 DS-9 wide aliasing measurement", "[.measure]")
{
    constexpr int order = 16, size = 1 << order;
    constexpr double toneAmplitude = 0.5;   // -6 dBFS at 15 kHz

    for (const auto revision : { 0, 3 })
    {
        DeEsser::Targets t;
        t.wide = true;
        t.relative = false;
        t.thresholdDb = -40.0;
        t.rangeDb = -12.0;
        t.detector = DeEsser::sideLR;
        t.dspRevision = revision;

        Stereo main (size), key (size);

        for (int i = 0; i < size; ++i)
        {
            const auto on = std::fmod (i / rate, 0.25) < 0.05;
            main.left[(size_t) i] = main.right[(size_t) i] = 0.5f;
            key.left[(size_t) i] = key.right[(size_t) i] = on ? (float) (0.5 * std::sin (2.0 * pi * 6000.0 * i / rate)) : 0.0f;
        }

        const auto output = run (t, main, &key);

        // The gain, its mean taken off, into the FFT; Parseval gives its power above 9 kHz.
        std::vector<float> gain ((size_t) (2 * size), 0.0f);
        auto mean = 0.0, deepest = 0.0;

        for (int i = 0; i < size; ++i)
        {
            mean += output.left[(size_t) i] / 0.5;
            deepest = std::min (deepest, 20.0 * std::log10 (output.left[(size_t) i] / 0.5));
        }

        mean /= size;

        for (int i = 0; i < size; ++i)
            gain[(size_t) i] = (float) (output.left[(size_t) i] / 0.5 - mean);

        juce::dsp::FFT fft (order);
        fft.performFrequencyOnlyForwardTransform (gain.data());

        auto above = 0.0, total = 0.0;

        for (int bin = 1; bin < size / 2; ++bin)
        {
            const auto power = 2.0 * (double) gain[(size_t) bin] * gain[(size_t) bin] / ((double) size * size);
            total += power;

            if (bin * rate / size > 9000.0)
                above += power;
        }

        const auto folded = 0.5 * toneAmplitude * toneAmplitude * above * 0.5;
        std::printf ("ds round 2 DS-9 (revision %d): Wide, a 12 dB cut (deepest %.1f dB) moving with 50 ms bursts: the gain's power "
                     "above 9 kHz %.1f dB of its movement; a -6 dBFS 15 kHz tone folds at %.1f dBFS (2x's note only over -90)\n",
                     revision, deepest, 10.0 * std::log10 (above / total + 1.0e-300), 10.0 * std::log10 (folded + 1.0e-300));
    }

    SUCCEED();
}

// CPU before and after, in the same run (Phase 2.1 §0.4: five runs, the median): the engine before
// round 2 at revision 2 against revision 3, on the test voice, at the defaults and with Shelf.
TEST_CASE ("ds round 2 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, runs = 5;
    static const Voice voice (-18.0, -6.0, 4.0);

    const auto measure = [] (auto& dsp, auto targets)
    {
        dsp.setTargets (targets);
        dsp.setSynchronousDesign (true);
        dsp.prepare (rate);

        auto signal = voice.audio;
        const float* keys[] { nullptr, nullptr };
        std::chrono::duration<double> spent {};

        for (int start = 0; start + blockSize <= signal.size(); start += blockSize)
        {
            float* channels[] { signal.left.data() + start, signal.right.data() + start };
            const auto begin = std::chrono::steady_clock::now();
            dsp.setTargets (targets);
            dsp.process (channels, 2, keys, 0, blockSize);
            spent += std::chrono::steady_clock::now() - begin;
        }

        return 100.0 * spent.count() / ((double) signal.size() / rate);
    };

    for (const auto shelf : { false, true })
    {
        std::vector<double> old, now;

        for (int r = 0; r < runs; ++r)
        {
            LegacyDeEsserV175::Targets o;
            DeEsser::Targets n;
            o.shelf = n.shelf = shelf;
            o.dspRevision = 2;
            n.dspRevision = 3;

            LegacyDeEsserV175 a;
            DeEsser b;
            old.push_back (measure (a, o));
            now.push_back (measure (b, n));
        }

        std::sort (old.begin(), old.end());
        std::sort (now.begin(), now.end());

        const auto o = old[runs / 2], n = now[runs / 2];
        std::printf ("ds round 2 cpu (median of %d, 48 kHz, 128 samples, the test voice), %s: revision 2 %.3f %%; revision 3 %.3f %% (%+.0f %%)\n",
                     runs, shelf ? "Shelf" : "defaults", o, n, 100.0 * (n / o - 1.0));
    }

    SUCCEED();
}
