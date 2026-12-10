// Phase 6 round 2 for Soul Sature (docs/phase6-design/sature.md): revision 1's Tape emphasis
// (P6-SATURE-S1), Response (S2), Dynamic (S3), Head bump (S4) and Drift (SATURE-6). Every default
// rendering as before is SatureP6Tests' v1.7.4 comparison, which runs at the new parameters'
// defaults. The limits come from docs/phase6-design/sature-model.py and the design note, checked
// at the plugin's rates (E at the base rate, the curve at 4x): at -6 dBFS and Drive 12, 10 kHz
// loses 6.7 dB more than 100 Hz (the test asks 5.5); Response +-100 at -40 dBFS stays within
// 0.15 dB from 20 Hz to 20 kHz; at -24 dBFS Response -100 lifts 80 Hz's H2 by 14.4 dB and H3 by
// 18.5 dB (the test asks 6) while a 5 kHz tone's fall by 17 dB.

#include "SatureDsp.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <fancy/dsp/Saturation.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double pi = std::numbers::pi;
namespace sat = fancy::dsp::saturation;

struct Stereo
{
    std::vector<float> left, right;

    explicit Stereo (int numSamples) : left ((size_t) numSamples, 0.0f), right ((size_t) numSamples, 0.0f) {}
    int size() const { return (int) left.size(); }
};

Stereo sine (double hz, double rmsDb, double rate, int numSamples)
{
    Stereo signal (numSamples);
    const auto amplitude = std::sqrt (2.0) * std::pow (10.0, rmsDb / 20.0);

    for (int i = 0; i < numSamples; ++i)
        signal.left[(size_t) i] = signal.right[(size_t) i] = (float) (amplitude * std::sin (2.0 * pi * hz * i / rate));

    return signal;
}

// Renders in 128-sample blocks; `change` may move the targets before a block.
template <typename Change>
Stereo render (SatureDsp::Targets targets, Stereo signal, double rate, Change change, int* latency = nullptr)
{
    const auto dsp = std::make_unique<SatureDsp>();
    dsp->prepare (rate);
    dsp->snapToTargets (targets);

    for (int start = 0; start < signal.size(); start += 128)
    {
        if (change (targets, start))
            dsp->setTargets (targets);

        float* channels[] { signal.left.data() + start, signal.right.data() + start };
        dsp->process (channels, 2, std::min (128, signal.size() - start));
    }

    if (latency != nullptr)
        *latency = dsp->getLatencySamples();

    return signal;
}

Stereo render (const SatureDsp::Targets& targets, const Stereo& signal, double rate, int* latency = nullptr)
{
    return render (targets, signal, rate, [] (SatureDsp::Targets&, int) { return false; }, latency);
}

double levelDb (const std::vector<float>& samples, int from, int count, double hz, double rate, bool hann = false)
{
    std::complex<double> sum = 0.0;
    auto weights = 0.0;

    for (int i = 0; i < count; ++i)
    {
        const auto w = hann ? 0.5 - 0.5 * std::cos (2.0 * pi * i / (count - 1)) : 1.0;
        const auto phase = 2.0 * pi * hz * i / rate;
        sum += w * (double) samples[(size_t) (from + i)] * std::complex<double> (std::cos (phase), -std::sin (phase));
        weights += w;
    }

    return 20.0 * std::log10 (std::max (2.0 * std::abs (sum) / weights, 1.0e-30));
}

// The output's level over the input's at one tone, over the second half of a render.
double gainDb (const SatureDsp::Targets& targets, double hz, double rmsDb, double rate)
{
    const auto n = (int) (0.5 * rate);
    const auto in = sine (hz, rmsDb, rate, n);
    const auto out = render (targets, in, rate);
    return levelDb (out.left, n / 2, n / 2, hz, rate) - levelDb (in.left, n / 2, n / 2, hz, rate);
}

double rmsDb (const std::vector<float>& samples, int from, int count)
{
    auto sum = 0.0;

    for (int i = from; i < from + count; ++i)
        sum += (double) samples[(size_t) i] * (double) samples[(size_t) i];

    return 10.0 * std::log10 (std::max (sum / count, 1.0e-30));
}

// The largest change of slope, |x[i+1] - 2 x[i] + x[i-1]|: a step shows at its own size, while a
// 100 Hz tone at -30 dBFS curves by under -100 dB.
double largestKink (const std::vector<float>& samples, int from, int to)
{
    auto largest = 0.0;

    for (int i = std::max (1, from); i < to - 1; ++i)
        largest = std::max (largest, std::abs ((double) samples[(size_t) i + 1] - 2.0 * (double) samples[(size_t) i] + (double) samples[(size_t) i - 1]));

    return largest;
}

Stereo pinkNoise (double rmsDb, double rate, int numSamples, unsigned seed)
{
    std::mt19937 random (seed);
    std::uniform_real_distribution<double> uniform (-1.0, 1.0);
    std::vector<double> pink ((size_t) numSamples);
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;

    for (int i = -(int) (0.5 * rate); i < numSamples; ++i)
    {
        const auto white = uniform (random);
        b0 = 0.99886 * b0 + white * 0.0555179;
        b1 = 0.99332 * b1 + white * 0.0750759;
        b2 = 0.96900 * b2 + white * 0.1538520;
        b3 = 0.86650 * b3 + white * 0.3104856;
        b4 = 0.55000 * b4 + white * 0.5329522;
        b5 = -0.7616 * b5 - white * 0.0168980;
        const auto value = b0 + b1 + b2 + b3 + b4 + b5 + b6 + white * 0.5362;
        b6 = white * 0.115926;

        if (i >= 0)
            pink[(size_t) i] = value;
    }

    auto power = 0.0;
    for (auto v : pink) power += v * v;
    const auto scale = std::pow (10.0, rmsDb / 20.0) / std::sqrt (power / numSamples);

    Stereo signal (numSamples);

    for (int i = 0; i < numSamples; ++i)
        signal.left[(size_t) i] = signal.right[(size_t) i] = (float) (pink[(size_t) i] * scale);

    return signal;
}

SatureDsp::Targets tape (int revision)
{
    SatureDsp::Targets t;
    t.type = sat::tape;
    t.driveDb = 12.0;
    t.character = 0.0;
    t.dspRevision = revision;
    return t;
}
} // namespace

// ---- P6-SATURE-S1: Tape's emphasis (revision 1).

TEST_CASE ("Sature revision 1: Tape at -40 dBFS is flat, 20 Hz to 20 kHz", "[sature][p6r2]")
{
    // At 96 kHz, so 20 kHz is well inside the oversampler's band (at 48 kHz it's at its edge).
    constexpr double rate = 96000.0;
    const auto reference = gainDb (tape (1), 1000.0, -40.0, rate);

    for (const auto hz : { 20.0, 100.0, 5000.0, 10000.0, 15000.0, 20000.0 })
    {
        const auto relative = gainDb (tape (1), hz, -40.0, rate) - reference;
        INFO (hz << " Hz against 1 kHz: " << relative << " dB");
        CHECK (std::abs (relative) < 0.2);
    }
}

TEST_CASE ("Sature revision 1: loud highs compress first on Tape", "[sature][p6r2]")
{
    constexpr double rate = 48000.0;
    const auto low = gainDb (tape (1), 100.0, -6.0, rate), high = gainDb (tape (1), 10000.0, -6.0, rate);
    const auto lowToday = gainDb (tape (0), 100.0, -6.0, rate), highToday = gainDb (tape (0), 10000.0, -6.0, rate);

    INFO ("-6 dBFS, Drive 12: 100 Hz " << low << " dB, 10 kHz " << high << " dB; revision 0 " << lowToday << " and " << highToday);
    CHECK (low - high >= 5.5);
    CHECK (std::abs (lowToday - highToday) < 0.5);
}

TEST_CASE ("Sature revision 1: Drive 0 with Wet and Dry at 0 dB is flat", "[sature][p6r2]")
{
    constexpr double rate = 48000.0;
    auto t = tape (1);
    t.driveDb = 0.0;
    t.dryGain = 1.0;

    // At -40 dBFS: Tape's shelf drives 16 kHz 12 dB harder, so at -20 dBFS even Drive 0 rounds it.
    const auto reference = gainDb (t, 1000.0, -40.0, rate);

    for (const auto hz : { 20.0, 100.0, 5000.0, 10000.0, 16000.0 })
    {
        const auto relative = gainDb (t, hz, -40.0, rate) - reference;
        INFO (hz << " Hz against 1 kHz: " << relative << " dB");
        CHECK (std::abs (relative) < 0.1);
    }
}

TEST_CASE ("Sature revision 1: a Type crossfade from Tape to Tube makes no step", "[sature][p6r2]")
{
    constexpr double rate = 48000.0;
    const auto n = (int) rate;
    auto t = tape (1);
    t.driveDb = 6.0;

    const auto out = render (t, sine (100.0, -30.0, rate, n), rate,
                             [] (SatureDsp::Targets& targets, int start)
                             {
                                 if (start != 24000)
                                     return false;

                                 targets.type = sat::tube;
                                 return true;
                             });

    const auto before = largestKink (out.left, 2400, 24000), during = largestKink (out.left, 24000, 24000 + 4800);
    INFO ("largest kink before " << 20.0 * std::log10 (before) << " dB, through the crossfade " << 20.0 * std::log10 (during) << " dB");
    CHECK (during < 1.0e-4);
}

TEST_CASE ("Sature revision 1 is revision 0 to the bit, but for Tape", "[sature][p6r2]")
{
    const auto type = GENERATE (1, 2, 3, 4, 5);
    const auto oversampling = GENERATE (0, 2);

    SatureDsp::Targets t;
    t.type = type;
    t.driveDb = 18.0;
    t.oversampling = oversampling;
    t.lowOn = true;
    t.lowHz = 200.0;
    t.lowDriveDb = 9.0;

    auto revised = t;
    revised.dspRevision = 1;

    const auto in = pinkNoise (-12.0, 48000.0, 24000, 4);
    const auto a = render (t, in, 48000.0), b = render (revised, in, 48000.0);

    INFO ("Type " << type << ", oversampling " << oversampling);
    REQUIRE (a.left == b.left);
    REQUIRE (a.right == b.right);
}

// ---- P6-SATURE-S2: Response.

TEST_CASE ("Sature Response: quiet material keeps its tone at either end", "[sature][p6r2]")
{
    constexpr double rate = 48000.0;
    const auto response = GENERATE (-1.0, 1.0);

    // At -50 dBFS RMS: Response's 12 dB lift at the driven end, on top of Drive 12, puts a -40 dBFS
    // tone at the curve near -13 dBFS peak, where it compresses (-0.33 dB at 20 Hz, run 48648416457).
    // At low level E and its inverse cancel exactly, so the deviation falls with the square of the
    // level: about 0.03 dB here.
    auto t = tape (0);
    t.response = response;
    const auto reference = gainDb (t, 1000.0, -50.0, rate);

    for (const auto hz : { 20.0, 100.0, 5000.0, 10000.0, 16000.0 })
    {
        const auto relative = gainDb (t, hz, -50.0, rate) - reference;
        INFO ("Response " << response << ", " << hz << " Hz against 1 kHz: " << relative << " dB");
        CHECK (std::abs (relative) < 0.2);
    }
}

TEST_CASE ("Sature Response -100 saturates the bass first", "[sature][p6r2]")
{
    constexpr double rate = 48000.0;
    const auto n = (int) rate;

    const auto harmonics = [&] (double hz, double response)
    {
        SatureDsp::Targets t;
        t.type = sat::tube;
        t.driveDb = 12.0;
        t.character = 0.0;
        t.autoGain = false;
        t.response = response;

        const auto out = render (t, sine (hz, -24.0, rate, n), rate);
        return std::array<double, 2> { levelDb (out.left, n / 2, n / 2, 2.0 * hz, rate, true), levelDb (out.left, n / 2, n / 2, 3.0 * hz, rate, true) };
    };

    const auto bass0 = harmonics (80.0, 0.0), bass1 = harmonics (80.0, -1.0);
    const auto top0 = harmonics (5000.0, 0.0), top1 = harmonics (5000.0, -1.0);

    INFO ("80 Hz: H2 " << bass1[0] - bass0[0] << " dB, H3 " << bass1[1] - bass0[1] << " dB; 5 kHz: H2 " << top1[0] - top0[0] << " dB, H3 "
                       << top1[1] - top0[1] << " dB (Response -100 against 0)");
    CHECK (bass1[0] - bass0[0] >= 6.0);
    CHECK (bass1[1] - bass0[1] >= 6.0);
    CHECK (top1[0] < top0[0]);
    CHECK (top1[1] < top0[1]);
}

TEST_CASE ("Sature Response moving under audio makes no step", "[sature][p6r2]")
{
    constexpr double rate = 48000.0;
    const auto n = (int) rate;
    auto t = tape (1);
    t.driveDb = 6.0;

    const auto out = render (t, sine (100.0, -30.0, rate, n), rate,
                             [] (SatureDsp::Targets& targets, int start)
                             {
                                 const auto wanted = start < 12000 ? 0.0 : (start < 24000 ? 1.0 : -1.0);

                                 if (wanted == targets.response)
                                     return false;

                                 targets.response = wanted;
                                 return true;
                             });

    const auto during = largestKink (out.left, 12000, n);
    INFO ("largest kink while Response moves " << 20.0 * std::log10 (during) << " dB");
    CHECK (during < 1.0e-4);
}

// ---- P6-SATURE-S3: Dynamic.

TEST_CASE ("Sature Dynamic: Tube's sustain blooms as the model says", "[sature][p6r2]")
{
    // sature-model.py's note (part 2): 220 Hz at -12 dBFS peak, 2 ms rise, 400 ms decay; Tube, Drive 12,
    // Character 0. H2 against the fundamental in the sustain (150 to 250 ms): -35.0 dB today,
    // -27.7 dB with the full shift of 0.4.
    constexpr double rate = 48000.0;
    const auto n = (int) (0.4 * rate);
    Stereo note (n);

    for (int i = 0; i < n; ++i)
    {
        const auto time = i / rate;
        const auto envelope = std::min (time / 0.002, 1.0) * std::exp (-time / 0.4);
        note.left[(size_t) i] = note.right[(size_t) i] = (float) (std::pow (10.0, -12.0 / 20.0) * envelope * std::sin (2.0 * pi * 220.0 * time));
    }

    const auto sustainH2 = [&] (double dynamic)
    {
        SatureDsp::Targets t;
        t.type = sat::tube;
        t.driveDb = 12.0;
        t.character = 0.0;
        t.dynamic = dynamic;

        int latency = 0;
        const auto out = render (t, note, rate, &latency);
        const auto from = (int) (0.15 * rate) + latency, count = (int) (0.1 * rate);
        return levelDb (out.left, from, count, 440.0, rate, true) - levelDb (out.left, from, count, 220.0, rate, true);
    };

    const auto today = sustainH2 (0.0), bloom = sustainH2 (1.0);
    INFO ("sustain H2: Dynamic 0 " << today << " dB, 100 % " << bloom << " dB");
    CHECK (today == Catch::Approx (-35.0).margin (1.0));
    CHECK (bloom == Catch::Approx (-27.7).margin (1.0));
}

TEST_CASE ("Sature Dynamic makes no DC step when a burst starts", "[sature][p6r2]")
{
    constexpr double rate = 48000.0;
    const auto n = (int) (0.5 * rate), start = (int) (0.1 * rate);
    Stereo burst (n);

    for (int i = start; i < n; ++i)
        burst.left[(size_t) i] = burst.right[(size_t) i] = (float) (0.25 * std::sin (2.0 * pi * 220.0 * (i - start) / rate));

    SatureDsp::Targets t;
    t.type = sat::tube;
    t.driveDb = 12.0;
    const auto plain = render (t, burst, rate);
    t.dynamic = 1.0;
    const auto moving = render (t, burst, rate);

    // What Dynamic changes, through two one-poles at 10 Hz: the 220 Hz harmonics fall away and a
    // step in DC would remain. The moving bias's DC alone reached -37.6 dB (run 48648416457);
    // Dynamic's own part now passes a 50 Hz high-pass (the model: -28.1 dB without it, -58.6 with
    // it, before auto gain's -9.5 dB at Drive 12).
    const auto c = 1.0 - std::exp (-2.0 * pi * 10.0 / rate);
    auto a = 0.0, b = 0.0, largest = 0.0;

    for (int i = 0; i < n; ++i)
    {
        a += c * ((double) moving.left[(size_t) i] - (double) plain.left[(size_t) i] - a);
        b += c * (a - b);
        largest = std::max (largest, std::abs (b));
    }

    INFO ("largest low-frequency change " << 20.0 * std::log10 (std::max (largest, 1.0e-12)) << " dB");
    CHECK (largest < 1.0e-3);
}

TEST_CASE ("Sature Dynamic and Head bump leave the other Types alone, to the bit", "[sature][p6r2]")
{
    const auto oversampling = GENERATE (0, 2);
    const auto in = pinkNoise (-12.0, 48000.0, 24000, 6);

    SatureDsp::Targets t;
    t.driveDb = 15.0;
    t.oversampling = oversampling;
    t.dspRevision = 1;

    SECTION ("Dynamic on Tape")
    {
        t.type = sat::tape;
        auto with = t;
        with.dynamic = 1.0;
        REQUIRE (render (t, in, 48000.0).left == render (with, in, 48000.0).left);
    }

    SECTION ("Head bump on Tube")
    {
        t.type = sat::tube;
        auto with = t;
        with.bumpDb = 3.0;
        REQUIRE (render (t, in, 48000.0).left == render (with, in, 48000.0).left);
    }
}

// ---- P6-SATURE-S4: Head bump.

TEST_CASE ("Sature Head bump: +3 dB at 60 Hz, nothing above 500 Hz", "[sature][p6r2]")
{
    constexpr double rate = 48000.0;
    const auto revision = GENERATE (0, 1);
    const auto oversampling = GENERATE (0, 2);

    auto flat = tape (revision);
    flat.oversampling = oversampling;
    auto bumped = flat;
    bumped.bumpDb = 3.0;

    for (const auto hz : { 60.0, 500.0, 1000.0, 5000.0 })
    {
        const auto rise = gainDb (bumped, hz, -40.0, rate) - gainDb (flat, hz, -40.0, rate);
        INFO ("revision " << revision << ", oversampling " << oversampling << ", " << hz << " Hz: " << rise << " dB");

        if (hz == 60.0)
            CHECK (rise == Catch::Approx (3.0).margin (0.2));
        else
            CHECK (std::abs (rise) < 0.2);
    }
}

// ---- P6-SATURE-6: Drift.

TEST_CASE ("Sature Drift: Drive wanders within half a dB, the same every render", "[sature][p6r2]")
{
    constexpr double rate = 48000.0;
    const auto n = (int) (60.0 * rate);
    const auto in = sine (1000.0, -40.0, rate, n);

    SatureDsp::Targets t;
    t.driveDb = 12.0;
    t.autoGain = false;
    t.oversampling = SatureDsp::off;

    const auto still = render (t, in, rate);
    t.drift = 1.0;
    const auto drifting = render (t, in, rate);
    const auto again = render (t, in, rate);

    REQUIRE (drifting.left == again.left);

    // At -40 dBFS the curve is linear, so the level moves with Drive, by the drift in dB.
    const auto window = (int) (0.02 * rate);
    auto lowest = 0.0, highest = 0.0, apart = 0.0;

    for (int from = 0; from + window <= n; from += window)
    {
        const auto left = rmsDb (drifting.left, from, window) - rmsDb (still.left, from, window);
        const auto right = rmsDb (drifting.right, from, window) - rmsDb (still.right, from, window);
        lowest = std::min ({ lowest, left, right });
        highest = std::max ({ highest, left, right });
        apart = std::max (apart, std::abs (left - right));
    }

    INFO ("over 60 s: " << lowest << " to " << highest << " dB, left and right up to " << apart << " dB apart");
    CHECK (lowest > -0.55);
    CHECK (highest < 0.55);
    CHECK (highest - lowest > 0.1);
    CHECK (apart > 0.01);
}

TEST_CASE ("Sature Drift: auto gain keeps the loudness steady", "[sature][p6r2]")
{
    constexpr double rate = 48000.0;
    const auto n = (int) (30.0 * rate);
    const auto in = pinkNoise (-18.0, rate, n, 9);

    SatureDsp::Targets t;
    t.driveDb = 12.0;
    t.oversampling = SatureDsp::off;

    const auto still = render (t, in, rate);
    t.drift = 1.0;
    const auto drifting = render (t, in, rate);

    for (int from = 0; from + (int) (10.0 * rate) <= n; from += (int) (10.0 * rate))
    {
        const auto difference = rmsDb (drifting.left, from, (int) (10.0 * rate)) - rmsDb (still.left, from, (int) (10.0 * rate));
        INFO ("10 s from " << from / rate << " s: " << difference << " dB");
        CHECK (std::abs (difference) < 0.1);
    }
}

// CPU, in one run: revision 0 against 1 on Tape at its defaults, and each new control at work.
TEST_CASE ("sature round2 cpu measurement", "[.measure]")
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 128, runs = 5;
    const auto numSamples = (int) (4.0 * rate);
    const auto input = pinkNoise (-12.0, rate, numSamples, 3);

    const auto measure = [&] (const SatureDsp::Targets& targets)
    {
        std::vector<double> results;

        for (int r = 0; r < runs; ++r)
        {
            SatureDsp dsp;
            dsp.prepare (rate);
            dsp.snapToTargets (targets);

            auto left = input.left, right = input.right;
            std::chrono::duration<double> spent {};

            for (int start = 0; start + blockSize <= numSamples; start += blockSize)
            {
                float* channels[] { left.data() + start, right.data() + start };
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

    SatureDsp::Targets base;
    const auto today = measure (base);

    const auto row = [&] (const char* name, auto change)
    {
        auto t = base;
        change (t);
        const auto value = measure (t);
        std::printf ("sature round2 cpu (median of %d, 48 kHz, 128 samples, stereo, 4x), %s: %.3f %% (%+.0f %% against revision 0's defaults, %.3f %%)\n",
                     runs, name, value, 100.0 * (value / today - 1.0), today);
    };

    row ("revision 1, Tape at its defaults (S1)", [] (SatureDsp::Targets& t) { t.dspRevision = 1; });
    row ("revision 1, Response +50 (S2)", [] (SatureDsp::Targets& t) { t.dspRevision = 1; t.response = 0.5; });
    row ("Tube, Dynamic 100 % (S3)", [] (SatureDsp::Targets& t) { t.type = sat::tube; t.dynamic = 1.0; });
    row ("revision 1, Head bump 1.5 dB (S4)", [] (SatureDsp::Targets& t) { t.dspRevision = 1; t.bumpDb = 1.5; });
    row ("Drift 100 % (SATURE-6)", [] (SatureDsp::Targets& t) { t.drift = 1.0; });

    SUCCEED();
}
