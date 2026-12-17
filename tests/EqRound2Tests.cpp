// Phase 6 round 2 for Soul EQ (docs/phase6-design/eq.md): revision 2. Revisions 0 and 1 render as
// they did before round 2, to the bit, against LegacyEqV175Dsp (EqDsp and LinearPhase2 frozen
// before it). Then each item: EQ-S1 (Character adds only the curve's bend), EQ-S2 (the dynamic
// hold), EQ-S4 (spectral levels over 1/6 octave), EQ-6 (Hann, and 32768 and 65536), EQ-S5 (Bell
// shape), EQ-S7 (Air 40k) and EQ-10's measurement; EQ-S3 is the adaptive Auto gain (user, 11
// December 2026, model eqr2_ag in round 2's As built). Figures from docs/research/phase6/sound/eq-sound-model.py, as noted at each test.
#include "EqDsp.h"
#include "EqProcessor.h"
#include "LegacyEqV175Dsp.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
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
    int size() const { return (int) left.size(); }
};

// Noise, a bass line and bursts that wake the dynamic bands; the right channel differs.
Stereo programme (int n, unsigned seed)
{
    std::mt19937 random (seed);
    std::normal_distribution<double> white (0.0, 1.0);
    Stereo s { std::vector<float> ((size_t) n), std::vector<float> ((size_t) n) };
    auto low = 0.0;

    for (int i = 0; i < n; ++i)
    {
        const auto t = (double) i / rate;
        const auto loud = std::fmod (t, 0.4) < 0.15;
        low += 0.02 * (white (random) - low);
        const auto x = 0.03 * white (random) + 0.2 * std::sin (2.0 * pi * 70.0 * t) + (loud ? 0.25 : 0.02) * std::sin (2.0 * pi * 2500.0 * t);
        s.left[(size_t) i] = (float) (x + 0.5 * low);
        s.right[(size_t) i] = (float) (0.7 * x - 0.3 * low + 0.05 * std::sin (2.0 * pi * 440.0 * t));
    }

    return s;
}

eq::BandSpec band (eq::BandType type, double hz, double gainDb, double q, int order = 2)
{
    eq::BandSpec spec;
    spec.type = type;
    spec.frequencyHz = hz;
    spec.gainDb = gainDb;
    spec.q = q;
    spec.order = order;
    spec.on = true;
    return spec;
}

eq::DynamicSpec dynamics (double thresholdDb, double rangeDb, double attackMs, bool spectral = false, bool sidechain = false)
{
    eq::DynamicSpec spec;
    spec.on = true;
    spec.thresholdDb = thresholdDb;
    spec.rangeDb = rangeDb;
    spec.attackMs = attackMs;
    spec.releaseMs = 60.0;
    spec.spectral = spectral;
    spec.sidechain = sidechain;
    return spec;
}

template <typename Targets>
void configure (Targets& t, int variant)
{
    using eq::BandType;
    const double hz[] { 80.0, 200.0, 450.0, 900.0, 1800.0, 3500.0, 7000.0, 12000.0 };

    for (int b = 0; b < 8; ++b)
        t.bands[(size_t) b] = band (BandType::band, hz[b], b % 2 == 0 ? 3.0 : -2.5, 1.2);

    t.bands[0].type = BandType::lowShelf;
    t.bands[7].type = BandType::highShelf;

    switch (variant)
    {
        case 1:   // Brickwall cuts
            t.bands[8] = band (BandType::highPass, 40.0, 0.0, 0.7071, 16);
            t.bands[9] = band (BandType::lowPass, 15000.0, 0.0, 0.7071, 16);
            t.bands[10] = band (BandType::highPass, 25.0, 0.0, 0.7071, 4);
            break;
        case 2:   // a band per channel
            t.bands[2].channel = eq::Channel::mid;
            t.bands[3].channel = eq::Channel::side;
            t.bands[4].channel = eq::Channel::left;
            t.bands[5].channel = eq::Channel::right;
            break;
        case 3:   // dynamic bells, one very fast
            t.dynamics[4] = dynamics (-30.0, -9.0, 0.01);
            t.dynamics[5] = dynamics (-28.0, 6.0, 5.0);
            t.bands[6].type = BandType::notch;
            t.dynamics[6] = dynamics (-35.0, -12.0, 1.0);
            break;
        case 4:   // a spectral band and a dynamic one
            t.dynamics[5] = dynamics (-30.0, -9.0, 5.0, true);
            t.dynamics[2] = dynamics (-30.0, -6.0, 5.0);
            break;
        case 5: t.oversampling = 1; break;
        case 6: t.oversampling = 2; t.character = 2; t.dynamics[4] = dynamics (-30.0, -9.0, 2.0); break;
        case 7: t.linearPhase = true; t.firLength = 0; t.bands[3].channel = eq::Channel::mid; break;
        case 8: t.autoGain = true; t.soloBand = 2; break;
        case 9:   // tilt, and a dynamic band on the sidechain
            t.bands[8] = band (BandType::tilt, 1000.0, 3.0, 0.7071, 1);
            t.dynamics[3] = dynamics (-30.0, -8.0, 3.0, false, true);
            break;
        case 10: t.character = 1; t.bands[2].channel = eq::Channel::side; t.dynamics[2] = dynamics (-30.0, -6.0, 5.0); break;
        default: break;
    }
}

constexpr int numVariants = 11;

// Half-way: bands move (Freq, Gain, Q), one turns off, one changes type, a threshold moves.
template <typename Targets>
void change (Targets& t)
{
    t.bands[1].frequencyHz = 260.0;
    t.bands[1].gainDb = -6.0;
    t.bands[3].q = 3.0;
    t.bands[6].on = ! t.bands[6].on;
    t.bands[7].type = t.bands[7].type == eq::BandType::highShelf ? eq::BandType::band : eq::BandType::highShelf;
    t.dynamics[4].thresholdDb -= 6.0;
    t.gain = 0.8;
}

struct Render
{
    Stereo audio;
    int latency = 0;
};

// In uneven blocks; with sweep, band 2's Freq moves a little every block (automation).
template <typename Dsp, typename Targets>
Render render (int variant, int numChannels, bool changeHalfWay, bool sweep,
               const std::function<void (Targets&)>& setup = {})
{
    Targets t;
    configure (t, variant);

    if (setup)
        setup (t);

    static const auto input = programme ((int) (1.5 * rate), 3);
    static const auto key = programme ((int) (1.5 * rate), 8);

    // On the heap: each engine is a few hundred kilobytes.
    const auto engine = std::make_unique<Dsp>();
    auto& dsp = *engine;
    dsp.setSynchronousDesign (true);
    dsp.prepare (rate, numChannels);
    dsp.snapToTargets (t);
    dsp.setTargets (t);

    Render result { input, 0 };
    auto& s = result.audio;
    constexpr int sizes[] { 333, 1, 64, 517, 7, 256, 1024, 16, 15 };
    auto turn = 0;
    auto changed = false;

    for (int start = 0; start < s.size(); ++turn)
    {
        if (changeHalfWay && ! changed && start >= s.size() / 2)
        {
            change (t);
            changed = true;
        }

        if (sweep)
            t.bands[2].frequencyHz = 450.0 * std::pow (2.0, std::sin ((double) start / rate * 3.0));

        const auto count = std::min (sizes[turn % 9], s.size() - start);
        float* channels[] { s.left.data() + start, s.right.data() + start };
        const float* keys[] { key.left.data() + start, key.right.data() + start };

        dsp.setTargets (t);
        dsp.process (channels, numChannels, count, keys, 2);
        start += count;
    }

    result.latency = dsp.getLatencySamples();
    return result;
}

bool sameBits (const std::vector<float>& a, const std::vector<float>& b)
{
    return a.size() == b.size() && std::memcmp (a.data(), b.data(), a.size() * sizeof (float)) == 0;
}

// --- round 2's own helpers ---------------------------------------------------------------------

std::unique_ptr<EqDsp> makeEngine (const EqDsp::Targets& t, double sampleRate = rate)
{
    auto dsp = std::make_unique<EqDsp>();
    dsp->setSynchronousDesign (true);
    dsp->prepare (sampleRate, 2);
    dsp->snapToTargets (t);
    dsp->setTargets (t);
    return dsp;
}

void process (EqDsp& dsp, Stereo& s, int blockSize = 256)
{
    for (int start = 0; start < s.size(); start += blockSize)
    {
        float* channels[] { s.left.data() + start, s.right.data() + start };
        dsp.process (channels, 2, std::min (blockSize, s.size() - start));
    }
}

Stereo sineOf (double hz, double amplitude, int n, double sampleRate = rate)
{
    Stereo s { std::vector<float> ((size_t) n), std::vector<float> ((size_t) n) };

    for (int i = 0; i < n; ++i)
        s.left[(size_t) i] = s.right[(size_t) i] = (float) (amplitude * std::sin (2.0 * pi * hz * (double) i / sampleRate));

    return s;
}

// One 1 Hz bin over the last second, Hann-windowed (EqW2Tests' binMagnitude).
double binMagnitude (const std::vector<float>& x, double hz, double sampleRate = rate)
{
    const auto length = (int) sampleRate;
    const auto from = x.size() - (size_t) length;
    std::complex<double> sum {};

    for (int n = 0; n < length; ++n)
    {
        const auto window = 0.5 - 0.5 * std::cos (2.0 * pi * n / (double) (length - 1));
        sum += (double) x[from + (size_t) n] * window * std::polar (1.0, -2.0 * pi * hz * n / sampleRate);
    }

    return std::abs (sum);
}

// The model's thd_db: the second half, Blackman-windowed, each harmonic the largest bin within 4.
double thdDb (const std::vector<float>& x, double hz)
{
    const auto n = (int) x.size() / 2;
    auto order = 0;

    while ((1 << order) < n)
        ++order;

    REQUIRE ((1 << order) == n);

    std::vector<float> data ((size_t) (2 * n), 0.0f);

    for (int i = 0; i < n; ++i)
    {
        const auto window = 0.42 - 0.5 * std::cos (2.0 * pi * i / (double) (n - 1)) + 0.08 * std::cos (4.0 * pi * i / (double) (n - 1));
        data[(size_t) i] = (float) ((double) x[(size_t) (n + i)] * window);
    }

    juce::dsp::FFT (order).performFrequencyOnlyForwardTransform (data.data(), true);

    const auto peak = [&] (int harmonic)
    {
        const auto k = (int) std::lround (hz * harmonic * (double) n / rate);
        auto best = 0.0;

        for (int j = std::max (k - 4, 0); j <= k + 4; ++j)
            best = std::max (best, (double) data[(size_t) j]);

        return best;
    };

    auto sum = 0.0;

    for (int h = 2; h <= 6; ++h)
        sum += peak (h) * peak (h);

    return 20.0 * std::log10 (std::sqrt (sum) / peak (1) + 1.0e-300);
}

double gainDb (const Stereo& out, const Stereo& in, double hz, double sampleRate = rate)
{
    return 20.0 * std::log10 (binMagnitude (out.left, hz, sampleRate) / binMagnitude (in.left, hz, sampleRate));
}
} // namespace

// 1. Revisions 0 and 1 --------------------------------------------------------------------------

TEST_CASE ("EQ round 2: revisions 0 and 1 render as before round 2, to the bit", "[eq][round2]")
{
    const auto variant = GENERATE (range (0, numVariants));
    const auto numChannels = GENERATE (2, 1);
    const auto changeHalfWay = GENERATE (false, true);
    const auto sweep = GENERATE (false, true);
    const auto revision = GENERATE (0, 1);

    INFO ("variant " << variant << ", " << numChannels << " channel(s)" << (changeHalfWay ? ", settings moved half-way" : "") << (sweep ? ", Freq swept" : "") << ", revision " << revision);
    const auto now = render<EqDsp, EqDsp::Targets> (variant, numChannels, changeHalfWay, sweep, [revision] (EqDsp::Targets& t) { t.dspRevision = revision; });
    const auto old = render<LegacyEqV175Dsp, LegacyEqV175Dsp::Targets> (variant, numChannels, changeHalfWay, sweep, [revision] (LegacyEqV175Dsp::Targets& t) { t.dspRevision = revision; });

    CHECK (now.latency == old.latency);
    CHECK (sameBits (now.audio.left, old.audio.left));
    CHECK (sameBits (now.audio.right, old.audio.right));
}

TEST_CASE ("EQ round 2: revision 1's Linear phase at every old length is as before", "[eq][round2]")
{
    const auto lengthIndex = GENERATE (range (0, 4));
    const auto setup = [lengthIndex] (auto& t) { t.linearPhase = true; t.firLength = lengthIndex; t.dspRevision = 1; };

    const auto now = render<EqDsp, EqDsp::Targets> (0, 2, true, false, setup);
    const auto old = render<LegacyEqV175Dsp, LegacyEqV175Dsp::Targets> (0, 2, true, false, setup);

    INFO ("length index " << lengthIndex);
    CHECK (now.latency == old.latency);
    CHECK (sameBits (now.audio.left, old.audio.left));
    CHECK (sameBits (now.audio.right, old.audio.right));
}

// 2. Revision 2 ---------------------------------------------------------------------------------

TEST_CASE ("EQ round 2: revision 2 renders every variant finite, and Clean static bands as revision 1", "[eq][round2]")
{
    const auto variant = GENERATE (range (0, numVariants));
    const auto numChannels = GENERATE (2, 1);

    const auto two = render<EqDsp, EqDsp::Targets> (variant, numChannels, true, true, [] (EqDsp::Targets& t) { t.dspRevision = 2; });
    const auto one = render<EqDsp, EqDsp::Targets> (variant, numChannels, true, true, [] (EqDsp::Targets& t) { t.dspRevision = 1; });

    INFO ("variant " << variant << ", " << numChannels << " channel(s)");
    CHECK (two.latency == one.latency);
    CHECK (std::all_of (two.audio.left.begin(), two.audio.left.end(), [] (float v) { return std::isfinite (v) && std::abs (v) < 8.0f; }));
    CHECK (std::all_of (two.audio.right.begin(), two.audio.right.end(), [] (float v) { return std::isfinite (v) && std::abs (v) < 8.0f; }));

    // Variants 0, 1, 2 and 5: Clean, static bands, IIR, no Auto gain. Round 2 changes none of it.
    if (variant == 0 || variant == 1 || variant == 2 || variant == 5)
    {
        CHECK (sameBits (two.audio.left, one.audio.left));
        CHECK (sameBits (two.audio.right, one.audio.right));
    }
}

// 3. EQ-S1 --------------------------------------------------------------------------------------

// Model (eqr2_s1, the sound model's character() with split): within 0.0001 dB at both rates.
TEST_CASE ("EQ round 2 S1: Subtle and Warm pass a -40 dBFS sweep flat to 20 kHz", "[eq][round2]")
{
    const auto sampleRate = GENERATE (44100.0, 48000.0);
    const auto character = GENERATE (1, 2);

    EqDsp::Targets t;
    t.character = character;
    t.dspRevision = 2;

    auto worst = 0.0;

    for (const auto hz : { 20.0, 100.0, 1000.0, 5000.0, 10000.0, 15000.0, 20000.0 })
    {
        const auto dsp = makeEngine (t, sampleRate);
        const auto input = sineOf (hz, 0.01, (int) (1.5 * sampleRate), sampleRate);
        auto out = input;
        process (*dsp, out);
        const auto db = gainDb (out, input, hz, sampleRate);
        INFO (hz << " Hz: " << db << " dB");
        worst = std::max (worst, std::abs (db));
    }

    CAPTURE (sampleRate, character, worst);
    CHECK (worst < 0.05);

    // Revision 0 loses cos (w/2) at the top: -2.0 dB at 10 kHz at 48 kHz.
    auto old = t;
    old.dspRevision = 0;
    const auto dsp = makeEngine (old, sampleRate);
    const auto input = sineOf (10000.0, 0.01, (int) (1.5 * sampleRate), sampleRate);
    auto out = input;
    process (*dsp, out);
    CHECK (gainDb (out, input, 10000.0, sampleRate) < -1.5);
}

// Model: THD 0.0246 / 0.0978 / 0.3843 % (Subtle) and 0.108 / 0.4239 / 1.5997 % (Warm) at -18,
// -12 and -6 dBFS, against EqW2Tests' 0.025 / 0.098 / 0.385 and 0.108 / 0.425 / 1.603. The table
// below is the model's: EqW2Tests' figures are rounded to two places, 0.12 dB at 0.025 %.
TEST_CASE ("EQ round 2 S1: THD at 1 kHz stays within 0.1 dB of revision 0's table", "[eq][round2]")
{
    struct Row { int character; double levelDb, thdPercent; };
    const Row table[] { { 1, -18.0, 0.0246 }, { 1, -12.0, 0.0978 }, { 1, -6.0, 0.3843 }, { 2, -18.0, 0.108 }, { 2, -12.0, 0.4239 }, { 2, -6.0, 1.5997 } };

    for (const auto& row : table)
    {
        EqDsp::Targets t;
        t.character = row.character;
        t.dspRevision = 2;
        const auto dsp = makeEngine (t);
        const auto input = sineOf (1000.0, std::pow (10.0, row.levelDb / 20.0), 2 * (int) rate);
        auto out = input;
        process (*dsp, out);

        auto sum = 0.0;

        for (int k = 2; k <= 7; ++k)
            sum += std::pow (binMagnitude (out.left, 1000.0 * k), 2.0);

        const auto fundamental = binMagnitude (out.left, 1000.0);
        const auto thd = 100.0 * std::sqrt (sum) / fundamental;
        const auto levelChange = 20.0 * std::log10 (fundamental / binMagnitude (input.left, 1000.0));

        INFO ("character " << row.character << ", " << row.levelDb << " dBFS: THD " << thd << " %, level " << levelChange << " dB");
        CHECK (std::abs (20.0 * std::log10 (thd / row.thdPercent)) < 0.1);
        CHECK (levelChange > -0.25);
    }
}

TEST_CASE ("EQ round 2 S1: Warm keeps DC out, and Clean is untouched", "[eq][round2]")
{
    EqDsp::Targets t;
    t.character = 2;
    t.dspRevision = 2;

    {
        const auto dsp = makeEngine (t);
        auto s = sineOf (100.0, 0.9, 3 * (int) rate);
        process (*dsp, s);

        auto sum = 0.0;

        for (size_t i = s.left.size() - (size_t) rate; i < s.left.size(); ++i)
            sum += (double) s.left[i];

        const auto dc = std::abs (sum / rate);
        INFO ("DC " << 20.0 * std::log10 (dc + 1.0e-20) << " dBFS");
        CHECK (dc < 1.0e-4);
    }

    // Clean at revision 2 is revision 1's, to the bit.
    t.character = 0;
    t.bands[2] = band (eq::BandType::band, 900.0, 4.0, 1.5);
    auto one = t;
    one.dspRevision = 1;

    const auto input = programme ((int) rate, 4);
    auto a = input, b = input;
    process (*makeEngine (t), a);
    process (*makeEngine (one), b);
    CHECK (sameBits (a.left, b.left));
    CHECK (sameBits (a.right, b.right));
}

// 4. EQ-S2 --------------------------------------------------------------------------------------

namespace
{
EqDsp::Targets dynamicBell (int revision, double hz, bool hardest)
{
    EqDsp::Targets t;
    t.dspRevision = revision;
    t.bands[0] = band (eq::BandType::band, hz, 0.0, 1.0);

    eq::DynamicSpec d;
    d.on = true;
    d.thresholdDb = -24.0;
    d.rangeDb = hardest ? -12.0 : -6.0;
    d.attackMs = hardest ? 0.1 : 5.0;
    d.releaseMs = hardest ? 20.0 : 80.0;
    d.reachDb = hardest ? 3.0 : 12.0;
    t.dynamics[0] = d;
    return t;
}

double dynamicThd (int revision, double hz, bool hardest)
{
    const auto dsp = makeEngine (dynamicBell (revision, hz, hardest));
    auto s = sineOf (hz, std::pow (10.0, (hardest ? -18.0 : -15.0) / 20.0), 1 << 17);
    process (*dsp, s);
    return thdDb (s.left, hz);
}

struct Timing
{
    double onsetMs = 0.0, releaseMs = 0.0, finalDb = 0.0;
};

// A -9 dBFS burst from 0.1 to 0.35 s; the change read every 16 samples. Onset: until it stays
// within 1 dB of its final value for 150 reads; release: until it's under 1 dB.
Timing burstTiming (int revision, double hz)
{
    const auto dsp = makeEngine (dynamicBell (revision, hz, false));
    const auto n = (int) (0.6 * rate);
    auto s = sineOf (hz, std::pow (10.0, -9.0 / 20.0), n);

    for (int i = 0; i < n; ++i)
    {
        const auto t = (double) i / rate;

        if (t <= 0.1 || t >= 0.35)
            s.left[(size_t) i] = s.right[(size_t) i] = 0.0f;
    }

    std::vector<double> change, at;

    for (int start = 0; start < n; start += 16)
    {
        float* channels[] { s.left.data() + start, s.right.data() + start };
        dsp->process (channels, 2, std::min (16, n - start));
        change.push_back ((double) dsp->getDynamicChange (0));
        at.push_back ((double) (start + 16) / rate);
    }

    Timing result;
    auto sum = 0.0;
    auto count = 0;

    for (size_t i = 0; i < change.size(); ++i)
        if (at[i] >= 0.3 && at[i] < 0.35)
        {
            sum += change[i];
            ++count;
        }

    result.finalDb = sum / count;

    size_t begin = 0;

    while (at[begin] <= 0.1)
        ++begin;

    for (auto i = begin; i < change.size(); ++i)
    {
        auto settled = true;

        for (auto j = i; j < std::min (i + 150, change.size()) && settled; ++j)
            settled = std::abs (change[j] - result.finalDb) < 1.0;

        if (settled)
        {
            result.onsetMs = 1000.0 * (at[i] - 0.1);
            break;
        }
    }

    for (auto i = begin; i < change.size(); ++i)
        if (at[i] > 0.35 && std::abs (change[i]) < 1.0)
        {
            result.releaseMs = 1000.0 * (at[i] - 0.35);
            break;
        }

    return result;
}
} // namespace

// Model (eqr2_s2, 2^17 samples): defaults 40-200 Hz -57.9 / -65.4 / -74.4 / -87.3 dB today,
// -119 (40 Hz) to -144 with the hold; the hardest settings -32.2 / -38.4 / -46.8 / -58.0 today.
TEST_CASE ("EQ round 2 S2: a dynamic bell at a bass note's frequency doesn't follow its waveform", "[eq][round2]")
{
    const auto hz = GENERATE (40.0, 60.0, 100.0, 200.0);
    const auto hardest = GENERATE (false, true);

    const auto held = dynamicThd (2, hz, hardest);
    const auto today = dynamicThd (0, hz, hardest);

    CAPTURE (hz, hardest, held, today);
    CHECK (held < -100.0);

    if (hz == 40.0)
        CHECK (today > (hardest ? -45.0 : -70.0));
}

// Model: 100 Hz onset 22.67 ms both, release 155.0 -> 156.0 ms; 1 kHz 14.33 and 151.0 both.
TEST_CASE ("EQ round 2 S2: the hold keeps a burst's timing", "[eq][round2]")
{
    const auto hz = GENERATE (100.0, 1000.0);
    const auto today = burstTiming (0, hz);
    const auto held = burstTiming (2, hz);

    CAPTURE (hz, today.onsetMs, held.onsetMs, today.releaseMs, held.releaseMs, held.finalDb);
    CHECK (std::abs (held.finalDb + 6.0) < 0.2);

    if (hz < 500.0)
    {
        CHECK (std::abs (held.onsetMs - today.onsetMs) <= 1.0);
        CHECK (std::abs (held.releaseMs - today.releaseMs) <= 5.0);
    }
    else
    {
        CHECK (std::abs (held.onsetMs - today.onsetMs) <= 0.5);
        CHECK (std::abs (held.releaseMs - today.releaseMs) <= 0.5);
    }
}

// 5. EQ-S3, the adaptive Auto gain -------------------------------------------------------------

namespace
{
// Noise with power falling dbPerOctave, high-passed (4th order) at highPassHz, -20 dBFS RMS,
// 2^20 samples (21.8 s), made in one inverse FFT.
std::vector<float> slopedNoise (double dbPerOctave, double highPassHz, unsigned seed)
{
    constexpr int order = 20, n = 1 << order;
    std::mt19937 random (seed);
    std::normal_distribution<float> normal (0.0f, 1.0f);
    std::vector<float> data ((size_t) (2 * n), 0.0f);

    for (int k = 1; k < n / 2; ++k)
    {
        const auto hz = (double) k * rate / (double) n;
        const auto amplitude = std::pow (hz, -dbPerOctave / (20.0 * std::log10 (2.0))) / std::sqrt (1.0 + std::pow (highPassHz / hz, 4.0));
        data[(size_t) (2 * k)] = normal (random) * (float) amplitude;
        data[(size_t) (2 * k + 1)] = normal (random) * (float) amplitude;
    }

    juce::dsp::FFT (order).performRealOnlyInverseTransform (data.data());
    data.resize ((size_t) n);

    auto sum = 0.0;

    for (const auto v : data)
        sum += (double) v * (double) v;

    const auto scale = std::pow (10.0, -20.0 / 20.0) / std::sqrt (sum / (double) n);

    for (auto& v : data)
        v = (float) ((double) v * scale);

    return data;
}

// BS.1770's K-weighting (the bilinear form at 48 kHz) and the mean square from sample `from` on, in dB.
double kWeightedDb (const std::vector<float>& x, size_t from)
{
    struct Biquad { double b0, b1, b2, a1, a2, z1 = 0.0, z2 = 0.0; };

    auto k = std::tan (pi * 1681.974450955533 / rate);
    const auto vh = std::pow (10.0, 3.999843853973347 / 20.0), vb = std::pow (vh, 0.4996667741545416);
    auto q = 0.7071752369554196;
    auto a0 = 1.0 + k / q + k * k;
    Biquad shelf { (vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    k = std::tan (pi * 38.13547087602444 / rate);
    q = 0.5003270373238773;
    a0 = 1.0 + k / q + k * k;
    Biquad highPass { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };

    const auto run = [] (Biquad& f, double v)
    {
        const auto y = f.b0 * v + f.z1;
        f.z1 = f.b1 * v - f.a1 * y + f.z2;
        f.z2 = f.b2 * v - f.a2 * y;
        return y;
    };

    auto sum = 0.0;

    for (size_t i = 0; i < x.size(); ++i)
    {
        const auto y = run (highPass, run (shelf, (double) x[i]));

        if (i >= from)
            sum += y * y;
    }

    return 10.0 * std::log10 (sum / (double) (x.size() - from));
}

EqDsp::Targets autoGainCurve (int curve, int revision)
{
    EqDsp::Targets t;
    t.dspRevision = revision;
    t.autoGain = true;

    switch (curve)
    {
        case 0:  t.bands[0] = band (eq::BandType::lowShelf, 100.0, 6.0, 0.7071); break;
        case 1:  t.bands[0] = band (eq::BandType::lowShelf, 100.0, -6.0, 0.7071); break;
        case 2:  t.bands[0] = band (eq::BandType::band, 3000.0, 6.0, 1.0); break;
        case 3:  t.bands[0] = band (eq::BandType::highShelf, 8000.0, 6.0, 0.7071); break;
        case 4:  t.bands[0] = band (eq::BandType::highPass, 100.0, 0.0, 0.7071); break;
        default: t.bands[0] = band (eq::BandType::band, 60.0, 6.0, 1.0); break;
    }

    return t;
}

// The loudness left after the trim, in LU, from 8 s to the end.
double loudnessLeft (const std::vector<float>& input, int curve, int revision)
{
    const auto dsp = makeEngine (autoGainCurve (curve, revision));
    Stereo s { input, input };
    process (*dsp, s, 512);
    const auto from = (size_t) (8.0 * rate);
    return kWeightedDb (s.left, from) - kWeightedDb (input, from);
}
} // namespace

// Model (eqr2_ag, four noise draws): every case within 0.15 LU from 8 s on. Revision 1's pink
// trim leaves -1.46 LU on pink noise with the +6 dB low shelf.
TEST_CASE ("EQ round 2 S3: Auto gain keeps the loudness on pink, mix-like and bright material", "[eq][round2]")
{
    const auto spectrum = GENERATE (0, 1, 2);
    const auto input = spectrum == 0 ? slopedNoise (3.0, 20.0, 11) : spectrum == 1 ? slopedNoise (4.5, 20.0, 12) : slopedNoise (0.0, 3000.0, 13);

    for (int curve = 0; curve < 6; ++curve)
    {
        const auto left = loudnessLeft (input, curve, 2);
        INFO ("spectrum " << spectrum << " (pink, 4.5 dB/oct, white above 3 kHz), curve " << curve << ": " << left << " LU");
        CHECK (std::abs (left) < 0.2);
    }

    if (spectrum == 0)
    {
        const auto old = loudnessLeft (input, 0, 1);
        CAPTURE (old);
        CHECK (old < -1.0);
    }
}

TEST_CASE ("EQ round 2 S3: silence teaches nothing, and Auto gain off and on again finds its trim", "[eq][round2]")
{
    const auto input = slopedNoise (4.5, 20.0, 14);
    auto t = autoGainCurve (0, 2);
    const auto dsp = makeEngine (t);

    Stereo s { input, input };
    process (*dsp, s, 512);

    // The frames that straddle the change to silence still hold the noise: half a second of it
    // lets them pass (an 8192-point frame is 171 ms).
    auto settle = sineOf (1000.0, 1.0e-4, (int) rate / 2);
    process (*dsp, settle, 512);
    const auto learned = dsp->getAutoGainDb();
    CHECK (learned < -1.0f);

    // Five seconds under -70 dBFS: the trim stays to the bit.
    auto quiet = sineOf (1000.0, 1.0e-4, 5 * (int) rate);
    process (*dsp, quiet, 512);
    CHECK (dsp->getAutoGainDb() == learned);

    t.autoGain = false;
    dsp->setTargets (t);
    auto more = sineOf (1000.0, 1.0e-4, (int) rate);
    process (*dsp, more, 512);
    CHECK (dsp->getAutoGainDb() == 0.0f);

    t.autoGain = true;
    dsp->setTargets (t);
    process (*dsp, more, 512);
    CHECK (dsp->getAutoGainDb() == learned);
}

namespace
{
// Processes `input` in 512-sample blocks: the trim in dB after each.
std::vector<float> trimsOver (EqDsp& dsp, const std::vector<float>& input)
{
    constexpr int blockSize = 512;
    Stereo s { input, input };
    std::vector<float> trims;

    for (int start = 0; start + blockSize <= s.size(); start += blockSize)
    {
        float* channels[] { s.left.data() + start, s.right.data() + start };
        dsp.process (channels, 2, blockSize);
        trims.push_back (dsp.getAutoGainDb());
    }

    return trims;
}

// The furthest the trim is from `goal` from this many seconds on.
double worstFrom (const std::vector<float>& trims, double seconds, double goal)
{
    auto worst = 0.0;

    for (auto i = (size_t) (seconds * rate / 512.0); i < trims.size(); ++i)
        worst = std::max (worst, std::abs ((double) trims[i] - goal));

    return worst;
}
} // namespace

// Switched on (user, 17 December 2026: within 3 s, 5 at most). Model, four noise draws: 0.23 dB
// from where the trim ends from 1 s on, 0.17 dB from 3 s on.
TEST_CASE ("EQ round 2 S3: Auto gain settles within 3 seconds", "[eq][round2]")
{
    const auto spectrum = GENERATE (0, 1, 2);
    const auto input = spectrum == 0 ? slopedNoise (3.0, 20.0, 21) : spectrum == 1 ? slopedNoise (4.5, 20.0, 22) : slopedNoise (0.0, 3000.0, 23);

    for (int curve = 0; curve < 6; ++curve)
    {
        const auto dsp = makeEngine (autoGainCurve (curve, 2));
        const auto trims = trimsOver (*dsp, input);
        const auto fromOne = worstFrom (trims, 1.0, (double) trims.back()), fromThree = worstFrom (trims, 3.0, (double) trims.back());
        INFO ("spectrum " << spectrum << ", curve " << curve << ": " << fromOne << " dB from 1 s, " << fromThree << " dB from 3 s");
        CHECK (fromOne < 0.5);
        CHECK (fromThree < 0.3);
    }
}

TEST_CASE ("EQ round 2 S3: nothing is learned while Auto gain is off", "[eq][round2]")
{
    auto t = autoGainCurve (3, 2);
    t.autoGain = false;

    const auto dsp = makeEngine (t), fresh = makeEngine (t);
    const auto trims = trimsOver (*dsp, slopedNoise (0.0, 3000.0, 24));

    CHECK (trims.back() == 0.0f);

    for (int point = 0; point < EqDsp::adaptivePoints; ++point)
        REQUIRE (dsp->getLearnedShare (point) == fresh->getLearnedShare (point));
}

// Back on, it starts where it was, then follows what's playing now. Model, the worst pair of the
// three spectra (from bright to mix-like, the high shelf): 0.47 dB from 3 s on, 0.31 from 5 s on;
// the same material again moves the trim by 0.46 dB at most.
TEST_CASE ("EQ round 2 S3: switched back on, Auto gain starts from what it learned and adapts within 3 seconds", "[eq][round2]")
{
    const auto curve = GENERATE (0, 3);
    auto t = autoGainCurve (curve, 2);

    auto bright = slopedNoise (0.0, 3000.0, 25);
    bright.resize ((size_t) (5.0 * rate));
    const auto mix = slopedNoise (4.5, 20.0, 26);

    const auto goal = (double) trimsOver (*makeEngine (t), mix).back();

    const auto dsp = makeEngine (t);
    const auto learned = trimsOver (*dsp, bright).back();

    t.autoGain = false;
    dsp->setTargets (t);
    auto between = mix;
    between.resize ((size_t) rate);
    CHECK (trimsOver (*dsp, between).back() == 0.0f);

    t.autoGain = true;
    dsp->setTargets (t);
    const auto trims = trimsOver (*dsp, mix);

    CAPTURE (curve, goal, learned, trims.front(), worstFrom (trims, 3.0, goal), worstFrom (trims, 5.0, goal));
    // The last frame of the first stretch was still waiting when the trim was read.
    CHECK (std::abs (trims.front() - learned) < 0.1f);
    CHECK (worstFrom (trims, 3.0, goal) < 0.7);
    CHECK (worstFrom (trims, 5.0, goal) < 0.5);
}

// What learning costs: the default four flat bands, with Auto gain off and on.
TEST_CASE ("eq auto gain cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, runs = 5;
    const auto input = programme ((int) (4.0 * rate), 5);

    const auto measure = [&input] (bool autoGain)
    {
        EqDsp::Targets t;
        t.dspRevision = 2;
        t.autoGain = autoGain;
        t.bands[0] = band (eq::BandType::lowShelf, 80.0, 0.0, 0.7071);
        t.bands[1] = band (eq::BandType::band, 500.0, 0.0, 1.0);
        t.bands[2] = band (eq::BandType::band, 2000.0, 0.0, 1.0);
        t.bands[3] = band (eq::BandType::highShelf, 8000.0, 0.0, 0.7071);

        const auto dsp = makeEngine (t);
        auto s = input;
        const auto begin = std::chrono::steady_clock::now();

        for (int start = 0; start + blockSize <= s.size(); start += blockSize)
        {
            float* channels[] { s.left.data() + start, s.right.data() + start };
            dsp->process (channels, 2, blockSize);
        }

        const std::chrono::duration<double> spent = std::chrono::steady_clock::now() - begin;
        return 100.0 * spent.count() / ((double) s.size() / rate);
    };

    std::vector<double> off, on;

    for (int run = 0; run < runs; ++run)
    {
        off.push_back (measure (false));
        on.push_back (measure (true));
    }

    std::sort (off.begin(), off.end());
    std::sort (on.begin(), on.end());
    std::printf ("EQ flat, four bands (median of %d, 48 kHz, 128 samples, stereo): Auto gain off %.3f %%, on %.3f %%\n",
                 runs, off[runs / 2], on[runs / 2]);
    SUCCEED();
}

// 5b. EQ-S4 -------------------------------------------------------------------------------------

// A sine at 8 kHz, on a bin and half-way between: the 1/6-octave level (21 bins there) is
// calibrated as the 3 bins are, so the band's cut is the same (model: readings within 0.02 dB).
TEST_CASE ("EQ round 2 S4: a sine reads its RMS over 1/6 octave as over three bins", "[eq][round2]")
{
    STATIC_REQUIRE (EqDsp::spectralSixthOctave);

    const auto hz = GENERATE (8015.625, 8039.0625);

    const auto cutAt = [hz] (int revision)
    {
        EqDsp::Targets t;
        t.dspRevision = revision;
        t.bands[0] = band (eq::BandType::band, 8000.0, 0.0, 1.0);
        t.dynamics[0].on = true;
        t.dynamics[0].thresholdDb = -30.0;
        t.dynamics[0].rangeDb = -6.0;
        t.dynamics[0].spectral = true;

        const auto dsp = makeEngine (t);
        // 6 dB past Threshold, in RMS: half the Range.
        const auto input = sineOf (hz, std::sqrt (2.0) * std::pow (10.0, -24.0 / 20.0), 2 * (int) rate);
        auto out = input;
        process (*dsp, out);
        return gainDb (out, input, hz);
    };

    const auto three = cutAt (0), sixth = cutAt (2);
    CAPTURE (hz, three, sixth);
    CHECK (std::abs (sixth - three) < 0.2);
    CHECK (std::abs (sixth + 3.0) < 0.5);
}

// 6. EQ-6 ---------------------------------------------------------------------------------------

TEST_CASE ("EQ round 2: every FIR length, with Hann at revision 2, reports its latency and its bell", "[eq][round2]")
{
    const auto lengthIndex = GENERATE (range (0, 6));
    const auto revision = GENERATE (0, 2);

    EqDsp::Targets t;
    t.dspRevision = revision;
    t.linearPhase = true;
    t.firLength = lengthIndex;
    t.bands[0] = band (eq::BandType::band, 1000.0, 6.0, 1.0);

    const auto dsp = makeEngine (t);
    const auto fir = 2048 << lengthIndex;
    const auto latency = dsp->getLatencySamples();

    // LinearPhase2: L / 2 + L / 16. Revision 0 keeps LinearPhase for the four old lengths.
    CAPTURE (lengthIndex, revision, latency);

    if (revision >= 1 || lengthIndex >= EqDsp::firstNewLength)
        CHECK (latency == fir / 2 + fir / 16);

    const auto input = sineOf (1000.0, 0.25, latency + 2 * (int) rate);
    auto out = input;
    process (*dsp, out, 512);

    const auto expected = 20.0 * std::log10 (std::abs (eq::design (t.bands[0], rate).responseAt (2.0 * pi * 1000.0 / rate)));
    const auto measured = 20.0 * std::log10 (binMagnitude (out.left, 1000.0) / binMagnitude (input.left, 1000.0));
    CAPTURE (expected, measured);
    CHECK (std::abs (measured - expected) < 0.05);
}

// 7. EQ-S5, EQ-S7 and the parameters ------------------------------------------------------------

TEST_CASE ("EQ round 2 S5: Bell shape is appended, Constant by default, and new instances run revision 2", "[eq][round2]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    EqProcessor processor;
    const auto& parameters = processor.getParameters();
    const auto* last = dynamic_cast<juce::AudioProcessorParameterWithID*> (parameters[parameters.size() - 1]);
    REQUIRE (last != nullptr);
    CHECK (last->paramID == "bellShape");
    CHECK (last->getValue() == 0.0f);
    CHECK_FALSE (last->isAutomatable());
    CHECK (processor.getDspRevision() == 2);
    CHECK (EqDsp::latestDspRevision == 2);

    const auto* fir = processor.getApvts().getParameter ("firLength");
    REQUIRE (fir != nullptr);
    CHECK (fir->getNumSteps() == 6);
    CHECK (fir->getAllValueStrings()[4] == "32768");
    CHECK (fir->getAllValueStrings()[5] == "65536");
}

namespace
{
void setValue (EqProcessor& processor, const juce::String& id, float value)
{
    auto* parameter = processor.getApvts().getParameter (id);
    REQUIRE (parameter != nullptr);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}

// The width in octaves where the bell's dB is at least half its peak dB.
double halfPeakOctaves (const eq::BandSpec& spec)
{
    const auto filter = eq::design (spec, rate);
    const auto dbAt = [&] (double hz) { return 20.0 * std::log10 (std::abs (filter.responseAt (2.0 * pi * hz / rate))); };
    const auto half = 0.5 * dbAt (spec.frequencyHz);
    auto lo = spec.frequencyHz, hi = spec.frequencyHz;

    while (std::abs (dbAt (lo)) > std::abs (half) && lo > 5.0)
        lo /= 1.0005;

    while (std::abs (dbAt (hi)) > std::abs (half) && hi < 0.45 * rate)
        hi *= 1.0005;

    return std::log2 (hi / lo);
}
} // namespace

// Model (eq-model.py part 1): Q 1 at 3 dB gives Q_eff 0.50 and 2.54 octaves; 12 dB is Constant's.
TEST_CASE ("EQ round 2 S5: Proportional widens small bells, keeps 12 dB, and moves smoothly through 0 dB", "[eq][round2]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    EqProcessor processor;
    setValue (processor, EqProcessor::id (1, "type"), 2.0f);   // Band
    setValue (processor, EqProcessor::id (1, "freq"), 1000.0f);
    setValue (processor, EqProcessor::id (1, "q"), 1.0f);
    setValue (processor, EqProcessor::id (1, "gain"), 3.0f);

    const auto constant = processor.readBand (1);
    CHECK (constant.q == Catch::Approx (1.0).margin (1.0e-6));

    setValue (processor, "bellShape", 1.0f);
    const auto proportional = processor.readBand (1);
    CHECK (proportional.q == Catch::Approx (0.5).margin (1.0e-4));

    const auto width = halfPeakOctaves (proportional);
    CAPTURE (width, halfPeakOctaves (constant));
    CHECK (std::abs (width - 2.54) < 0.1);

    setValue (processor, EqProcessor::id (1, "gain"), 12.0f);
    CHECK (processor.readBand (1).q == Catch::Approx (1.0).margin (1.0e-4));

    // A shelf keeps its Q.
    setValue (processor, EqProcessor::id (1, "type"), 1.0f);
    setValue (processor, EqProcessor::id (1, "gain"), 3.0f);
    CHECK (processor.readBand (1).q == Catch::Approx (1.0).margin (1.0e-6));
    setValue (processor, EqProcessor::id (1, "type"), 2.0f);

    // From -3 to +3 dB, Q never jumps. Gain moves in 0.1 dB steps, so the 0.05 dB steps below land
    // on every other one; Q's steepest slope, 0.167 per dB at the 0.75 dB floor, gives 0.0167.
    auto previous = -1.0, worstStep = 0.0;

    for (int i = -60; i <= 60; ++i)
    {
        setValue (processor, EqProcessor::id (1, "gain"), 0.05f * (float) i);
        const auto q = processor.readBand (1).q;

        if (previous > 0.0)
            worstStep = std::max (worstStep, std::abs (q - previous));

        previous = q;
    }

    CAPTURE (worstStep);
    CHECK (worstStep < 0.02);
}

TEST_CASE ("EQ round 2 S5: in Proportional, Match lands on the curve it fitted", "[eq][round2]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    EqProcessor processor;
    setValue (processor, "bellShape", 1.0f);

    const auto fitted = band (eq::BandType::band, 2000.0, 3.0, 0.8);
    REQUIRE (processor.applyMatch ({ fitted }) == 1);

    auto found = false;

    for (int b = 0; b < eq::maxBands; ++b)
    {
        const auto spec = processor.readBand (b);

        // The fitted band, not a default band that happens to sit at 2 kHz.
        if (processor.isBandUsed (b) && spec.type == eq::BandType::band && std::abs (spec.frequencyHz - 2000.0) < 1.0
            && std::abs (spec.gainDb - 3.0) < 0.05)
        {
            found = true;
            CHECK (spec.q == Catch::Approx (0.8).margin (0.002));
            CHECK (processor.isMatchBand (b));
        }
    }

    CHECK (found);
}

TEST_CASE ("EQ round 2 S7: the Air 40k preset", "[eq][round2]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    EqProcessor processor;
    const auto index = processor.getPresets().getFactoryNames().indexOf ("Air 40k");
    REQUIRE (index >= 0);
    processor.getPresets().load (index);

    const auto spec = processor.readBand (3);
    CHECK (spec.type == eq::BandType::highShelf);
    CHECK (spec.frequencyHz == Catch::Approx (22250.0).margin (1.0));
    CHECK (spec.gainDb == Catch::Approx (4.0).margin (0.01));
    CHECK (spec.order == 1);
}

// 8. EQ-10 --------------------------------------------------------------------------------------

TEST_CASE ("eq round 2 linear phase callback measurement", "[.measure]")
{
    constexpr int blockSize = 128, seconds = 20;

    for (int lengthIndex = 0; lengthIndex < 6; ++lengthIndex)
    {
        EqDsp::Targets t;
        configure (t, 0);
        t.dspRevision = 2;
        t.linearPhase = true;
        t.firLength = lengthIndex;

        const auto dsp = makeEngine (t);
        auto s = programme (blockSize * 375 * seconds, 6);
        auto total = 0.0, worst = 0.0;
        auto blocks = 0;

        for (int start = 0; start + blockSize <= s.size(); start += blockSize, ++blocks)
        {
            float* channels[] { s.left.data() + start, s.right.data() + start };
            const auto begin = std::chrono::steady_clock::now();
            dsp->process (channels, 2, blockSize);
            const auto us = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - begin).count();
            total += us;
            worst = std::max (worst, us);
        }

        std::printf ("EQ Linear phase %d taps: average %.1f us, worst %.1f us per %d-sample callback (budget %.0f us)\n",
                     2048 << lengthIndex, total / blocks, worst, blockSize, 1.0e6 * blockSize / rate);
    }
}
