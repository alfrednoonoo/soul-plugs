// Phase 6 for Soul EQ (docs/research/phase6/eq.md, section 6): P6-EQ-1, 2, 3 and 11, the same sound
// for every project, P6-EQ-4 (the graph's linear-phase total from the realised FIR, model
// docs/research/phase6/eq-model.py) and P6-EQ-8's measurement. LegacyEqV174Dsp is EqDsp as
// released in v1.7.4. Phase 6 step 4 (P6-EQ-5, docs/phase6-design/core.md): revision 1's Linear
// phase on LinearPhase2, against revision 0's LinearPhase.
#include "AllocationCount.h"
#include "EqDsp.h"
#include "LegacyEqV174Dsp.h"
#include "LinearPhase2.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <chrono>
#include <cmath>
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

// The worst sample difference against the reference's peak, in dB.
double differenceDb (const Stereo& a, const Stereo& reference)
{
    auto worst = 0.0, peak = 0.0;

    for (int channel = 0; channel < 2; ++channel)
    {
        const auto& x = channel == 0 ? a.left : a.right;
        const auto& r = channel == 0 ? reference.left : reference.right;

        for (size_t i = 0; i < r.size(); ++i)
        {
            worst = std::max (worst, std::abs ((double) x[i] - (double) r[i]));
            peak = std::max (peak, std::abs ((double) r[i]));
        }
    }

    return worst > 0.0 ? 20.0 * std::log10 (worst / peak) : -400.0;
}

// The four ways LinearPhase connects the channels: same (every band Stereo), leftRight, midSide
// and matrix (both kinds).
void setRouting (EqDsp::Targets& t, int routing)
{
    switch (routing)
    {
        case 1: t.bands[4].channel = eq::Channel::left; t.bands[5].channel = eq::Channel::right; break;
        case 2: t.bands[2].channel = eq::Channel::mid; t.bands[5].channel = eq::Channel::side; break;
        case 3:
            t.bands[2].channel = eq::Channel::mid;
            t.bands[3].channel = eq::Channel::side;
            t.bands[4].channel = eq::Channel::left;
            t.bands[5].channel = eq::Channel::right;
            break;
        default: break;
    }
}
} // namespace

TEST_CASE ("EQ P6: every project renders as v1.7.4, to the bit", "[eq][p6]")
{
    const auto variant = GENERATE (range (0, numVariants));
    const auto numChannels = GENERATE (2, 1);
    const auto changeHalfWay = GENERATE (false, true);
    const auto sweep = GENERATE (false, true);

    // Revision 1 changes only Linear phase (variant 7), which the next test compares.
    const auto revision = GENERATE (0, 1);

    if (revision == 1 && variant == 7)
        return;

    INFO ("variant " << variant << ", " << numChannels << " channel(s)" << (changeHalfWay ? ", settings moved half-way" : "") << (sweep ? ", Freq swept" : "") << ", revision " << revision);
    const auto now = render<EqDsp, EqDsp::Targets> (variant, numChannels, changeHalfWay, sweep, [revision] (EqDsp::Targets& t) { t.dspRevision = revision; });
    const auto old = render<LegacyEqV174Dsp, LegacyEqV174Dsp::Targets> (variant, numChannels, changeHalfWay, sweep);

    CHECK (now.latency == old.latency);
    CHECK (sameBits (now.audio.left, old.audio.left));
    CHECK (sameBits (now.audio.right, old.audio.right));
}

// Step 4 (P6-EQ-5): revision 1's Linear phase runs on UniformConvolver with distributed sums, and
// sounds as revision 0's to -120 dB: every length, every routing, mono and stereo, still, with
// the settings moved half-way (a crossfade, and a routing change for some) and with Freq swept
// (a new design every block, blocks of 1 to 1024 samples). Model: core-step4-model.py.
TEST_CASE ("EQ P6 step 4: revision 1's Linear phase is revision 0's to -120 dB", "[eq][p6]")
{
    const auto lengthIndex = GENERATE (range (0, 4));
    const auto routing = GENERATE (range (0, 4));
    const auto numChannels = GENERATE (2, 1);
    const auto mode = GENERATE (0, 1, 2); // still, moved half-way, swept

    const auto setup = [&] (int revision)
    {
        return [=] (EqDsp::Targets& t)
        {
            t.linearPhase = true;
            t.firLength = lengthIndex;
            t.dspRevision = revision;
            setRouting (t, routing);
        };
    };

    const auto before = render<EqDsp, EqDsp::Targets> (0, numChannels, mode == 1, mode == 2, setup (0));
    const auto after = render<EqDsp, EqDsp::Targets> (0, numChannels, mode == 1, mode == 2, setup (1));
    const auto db = differenceDb (after.audio, before.audio);

    INFO ("length index " << lengthIndex << ", routing " << routing << ", " << numChannels << " channel(s), mode " << mode << ": " << db << " dB");
    CHECK (after.latency == before.latency);
    CHECK (db < -120.0);
}

TEST_CASE ("EQ P6 step 4: LinearPhase2 doesn't allocate while it runs", "[eq][p6]")
{
    const auto routing = GENERATE (range (0, 4));

    EqDsp::Targets t;
    configure (t, 0);
    setRouting (t, routing);

    const auto engine = std::make_unique<eq::LinearPhase2>();
    auto& linear = *engine;
    linear.prepare (rate);
    linear.setLength (1);
    linear.design (t.bands, 1);

    auto s = programme (24000, 5);
    constexpr int sizes[] { 1, 333, 64, 2048, 7 };

    auto allocations = 0;

    for (int start = 0, turn = 0; start < s.size(); ++turn)
    {
        const auto count = std::min (sizes[turn % 5], s.size() - start);
        float* channels[] { s.left.data() + start, s.right.data() + start };

        fancy::test::beginAllocationCount();
        linear.process (channels, 2, count);
        allocations += fancy::test::endAllocationCount();
        start += count;

        // A hand-over and a crossfade now and then; design is the design thread's work, not counted.
        if (start > 12000 && turn % 7 == 0)
            linear.design (t.bands, 1);
    }

    CHECK (allocations == 0);
    CHECK (linear.hasFilter());
}

// P6-EQ-4, from docs/research/phase6/eq-model.py: a 60 Hz Q 2 +6 dB bell in a 2048-tap FIR gets
// +3.02 dB at 60 Hz (shortfall -2.98 dB), and at 8192 taps +5.42 dB (-0.58 dB); a flat EQ none.
// The curve plus the ideal bell must match a sine rendered through the EQ.
TEST_CASE ("EQ P6-EQ-4: the linear-phase correction curve is what the FIR does", "[eq][p6]")
{
    const auto lengthIndex = GENERATE (0, 2);
    const auto revision = GENERATE (0, 1);
    INFO ("revision " << revision);

    EqDsp::Targets t;
    t.linearPhase = true;
    t.firLength = lengthIndex;
    t.dspRevision = revision;
    t.bands[0] = band (eq::BandType::band, 60.0, 6.0, 2.0);

    const auto engine = std::make_unique<EqDsp>();
    auto& dsp = *engine;
    dsp.setSynchronousDesign (true);
    dsp.prepare (rate, 2);
    dsp.snapToTargets (t);
    dsp.setTargets (t);

    // The curve point nearest 60 Hz.
    auto point = 0;

    for (int p = 0; p < eq::LinearPhase::curvePoints; ++p)
        if (std::abs (std::log (eq::LinearPhase::curveHz (p) / 60.0)) < std::abs (std::log (eq::LinearPhase::curveHz (point) / 60.0)))
            point = p;

    const auto hz = eq::LinearPhase::curveHz (point);
    const auto correction = (double) dsp.getLinearCorrectionDb (eq::LinearPhase::pathMid, point);
    const auto ideal = 20.0 * std::log10 (std::abs (eq::design (t.bands[0], rate).responseAt (2.0 * pi * hz / rate)));

    // A sine at the point's frequency, measured after the latency has passed.
    const auto n = (int) (2.0 * rate);
    Stereo s { std::vector<float> ((size_t) n), std::vector<float> ((size_t) n) };

    for (int i = 0; i < n; ++i)
        s.left[(size_t) i] = s.right[(size_t) i] = (float) (0.1 * std::sin (2.0 * pi * hz * i / rate));

    for (int start = 0; start < n; start += 256)
    {
        float* channels[] { s.left.data() + start, s.right.data() + start };
        dsp.setTargets (t);
        dsp.process (channels, 2, std::min (256, n - start));
    }

    auto sum = 0.0;

    for (int i = n / 2; i < n; ++i)
        sum += (double) s.left[(size_t) i] * s.left[(size_t) i];

    const auto measured = 20.0 * std::log10 (std::sqrt (2.0 * sum / (double) (n - n / 2)) / 0.1);

    INFO ("length index " << lengthIndex << ", " << hz << " Hz: ideal " << ideal << " dB, correction " << correction << " dB, measured " << measured << " dB");
    CHECK (std::abs (ideal + correction - measured) < 0.1);
    CHECK (std::abs (correction - (lengthIndex == 0 ? -2.98 : -0.58)) < 0.3);

    // Every band off: the FIR is a delta, so no correction anywhere, on every path.
    EqDsp::Targets flat;
    flat.linearPhase = true;
    flat.firLength = lengthIndex;
    flat.dspRevision = revision;

    const auto flatEngine = std::make_unique<EqDsp>();
    auto& none = *flatEngine;
    none.setSynchronousDesign (true);
    none.prepare (rate, 2);
    none.snapToTargets (flat);

    for (int path = 0; path < eq::LinearPhase::numPaths; ++path)
        for (int p = 0; p < eq::LinearPhase::curvePoints; ++p)
            REQUIRE (std::abs (none.getLinearCorrectionDb (path, p)) < 0.01f);
}

// P6-EQ-8: does a dynamic bell with a very fast attack click? A 100 Hz sine stepping 18 dB up and
// down every 100 ms, a bell at 100 Hz, Range -24 dB, against the same with a 10 ms attack. The
// input has nothing above 200 Hz, so what the output has above 1 kHz comes from the moving
// coefficients. Recorded for the topology decision, not a pass/fail.
TEST_CASE ("eq p6 dynamic modulation measurement", "[.measure]")
{
    for (const auto attackMs : { 0.01, 0.1, 1.0, 10.0 })
    {
        EqDsp::Targets t;
        t.bands[0] = band (eq::BandType::band, 100.0, 0.0, 1.0);
        t.dynamics[0] = dynamics (-30.0, -24.0, attackMs);

        const auto engine = std::make_unique<EqDsp>();
        auto& dsp = *engine;
        dsp.prepare (rate, 2);
        dsp.snapToTargets (t);
        dsp.setTargets (t);

        const auto n = (int) (2.0 * rate);
        Stereo s { std::vector<float> ((size_t) n), std::vector<float> ((size_t) n) };

        for (int i = 0; i < n; ++i)
        {
            const auto loud = (i / 4800) % 2 == 1;
            s.left[(size_t) i] = s.right[(size_t) i] = (float) ((loud ? 0.5 : 0.0625) * std::sin (2.0 * pi * 100.0 * i / rate));
        }

        const auto input = s.left;

        for (int start = 0; start < n; start += 128)
        {
            float* channels[] { s.left.data() + start, s.right.data() + start };
            dsp.process (channels, 2, std::min (128, n - start));
        }

        // Above 1 kHz against the whole output, after the first 0.2 s, by FFT.
        constexpr int order = 15, size = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> spectrum ((size_t) (2 * size), 0.0f), drySpectrum ((size_t) (2 * size), 0.0f);

        for (int i = 0; i < size; ++i)
        {
            const auto w = (float) (0.5 - 0.5 * std::cos (2.0 * pi * i / (size - 1)));
            spectrum[(size_t) i] = s.left[(size_t) (n - size + i)] * w;
            drySpectrum[(size_t) i] = input[(size_t) (n - size + i)] * w;
        }

        fft.performFrequencyOnlyForwardTransform (spectrum.data());
        fft.performFrequencyOnlyForwardTransform (drySpectrum.data());

        auto high = 0.0, total = 0.0, dryHigh = 0.0;

        for (int k = 1; k <= size / 2; ++k)
        {
            const auto power = (double) spectrum[(size_t) k] * spectrum[(size_t) k];
            total += power;

            if ((double) k * rate / size > 1000.0)
            {
                high += power;
                dryHigh += (double) drySpectrum[(size_t) k] * drySpectrum[(size_t) k];
            }
        }

        std::printf ("eq p6 dynamic modulation, attack %.2f ms: output above 1 kHz %.1f dB against the whole (input's own %.1f dB)\n",
                     attackMs, 10.0 * std::log10 (high / total + 1.0e-30), 10.0 * std::log10 (dryHigh / total + 1.0e-30));
    }

    SUCCEED();
}

// CPU before and after, in the same run: v1.7.4's engine against today's on pink-ish noise, 8
// static bands, 24 static bands, 24 Brickwall cuts, and 8 dynamic bells.
TEST_CASE ("eq p6 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, runs = 5;
    static const auto input = programme ((int) (4.0 * rate), 5);

    const auto measure = [] (auto& dsp, const auto& targets)
    {
        dsp.prepare (rate, 2);
        dsp.snapToTargets (targets);
        auto s = input;
        std::chrono::duration<double> spent {};

        for (int start = 0; start + blockSize <= s.size(); start += blockSize)
        {
            float* channels[] { s.left.data() + start, s.right.data() + start };
            const auto begin = std::chrono::steady_clock::now();
            dsp.setTargets (targets);
            dsp.process (channels, 2, blockSize);
            spent += std::chrono::steady_clock::now() - begin;
        }

        return 100.0 * spent.count() / ((double) s.size() / rate);
    };

    const auto set = [] (auto& t, int row)
    {
        const auto count = row == 0 || row == 3 ? 8 : 24;

        for (int b = 0; b < count; ++b)
        {
            const auto hz = 40.0 * std::pow (2.0, (double) b * (row == 0 || row == 3 ? 1.2 : 0.4));

            if (row == 2)
                t.bands[(size_t) b] = band (b % 2 == 0 ? eq::BandType::highPass : eq::BandType::lowPass, b % 2 == 0 ? 30.0 + b : 16000.0 - 100.0 * b, 0.0, 0.7071, 16);
            else
                t.bands[(size_t) b] = band (eq::BandType::band, hz, b % 2 == 0 ? 3.0 : -3.0, 1.0);

            if (row == 3)
                t.dynamics[(size_t) b] = dynamics (-30.0, -6.0, 5.0);
        }
    };

    const char* names[] { "8 bells", "24 bells", "24 Brickwall cuts", "8 dynamic bells" };

    for (int row = 0; row < 4; ++row)
    {
        std::vector<double> old, now;

        for (int run = 0; run < runs; ++run)
        {
            LegacyEqV174Dsp::Targets o;
            EqDsp::Targets n;
            set (o, row);
            set (n, row);

            const auto a = std::make_unique<LegacyEqV174Dsp>();
            const auto b = std::make_unique<EqDsp>();
            old.push_back (measure (*a, o));
            now.push_back (measure (*b, n));
        }

        std::sort (old.begin(), old.end());
        std::sort (now.begin(), now.end());

        const auto o = old[runs / 2], n = now[runs / 2];
        std::printf ("eq p6 cpu (median of %d, 48 kHz, 128 samples, stereo), %s: v1.7.4 %.3f %%; today %.3f %% (%+.0f %%)\n",
                     runs, names[row], o, n, 100.0 * (n / o - 1.0));
    }

    SUCCEED();
}

// Phase 6 step 4, CPU (docs/phase6-design/core.md, section 6): Linear phase at each FIR length,
// revision 0 (LinearPhase) against revision 1 (LinearPhase2), in turns within each run, with the
// worst 128-sample block. Routing 3 (four FIRs) at 8192 as well.
TEST_CASE ("eq step4 cpu measurement", "[.measure]")
{
    constexpr int blockSize = 128, runs = 5;
    static const auto input = programme ((int) (4.0 * rate), 5);

    struct Timing
    {
        double percent = 0.0, worstMicroseconds = 0.0;
    };

    const auto measure = [] (int lengthIndex, int routing, int revision)
    {
        EqDsp::Targets t;
        configure (t, 0);
        t.linearPhase = true;
        t.firLength = lengthIndex;
        t.dspRevision = revision;
        setRouting (t, routing);

        const auto engine = std::make_unique<EqDsp>();
        auto& dsp = *engine;
        dsp.setSynchronousDesign (true);
        dsp.prepare (rate, 2);
        dsp.snapToTargets (t);
        dsp.setTargets (t);

        auto s = input;
        std::chrono::duration<double> spent {}, worst {};

        for (int start = 0; start + blockSize <= s.size(); start += blockSize)
        {
            float* channels[] { s.left.data() + start, s.right.data() + start };
            const auto begin = std::chrono::steady_clock::now();
            dsp.setTargets (t);
            dsp.process (channels, 2, blockSize);
            const auto took = std::chrono::steady_clock::now() - begin;
            spent += took;
            worst = std::max (worst, std::chrono::duration<double> (took));
        }

        return Timing { 100.0 * spent.count() / ((double) s.size() / rate), 1.0e6 * worst.count() };
    };

    const char* lengths[] { "2048", "4096", "8192", "16384" };

    for (const auto& [lengthIndex, routing] : { std::pair { 0, 0 }, std::pair { 1, 0 }, std::pair { 2, 0 }, std::pair { 3, 0 }, std::pair { 2, 3 } })
    {
        std::vector<double> old, now, oldWorst, nowWorst;

        for (int run = 0; run < runs; ++run)
        {
            const auto a = measure (lengthIndex, routing, 0);
            const auto b = measure (lengthIndex, routing, 1);
            old.push_back (a.percent);
            now.push_back (b.percent);
            oldWorst.push_back (a.worstMicroseconds);
            nowWorst.push_back (b.worstMicroseconds);
        }

        for (auto* v : { &old, &now, &oldWorst, &nowWorst })
            std::sort (v->begin(), v->end());

        const auto o = old[runs / 2], n = now[runs / 2];
        std::printf ("eq step4 cpu (median of %d, 48 kHz, 128 samples, stereo), Linear %s%s: revision 0 %.3f %%; revision 1 %.3f %% (%+.0f %%); "
                     "worst block %.0f us against %.0f us\n",
                     runs, lengths[lengthIndex], routing == 3 ? ", four FIRs" : "", o, n, 100.0 * (n / o - 1.0), oldWorst[runs / 2], nowWorst[runs / 2]);
    }

    SUCCEED();
}
