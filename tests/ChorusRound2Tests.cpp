// Phase 6 round 2 for Soul Chorus (docs/phase6-design/chorus.md): revision 2's smooth random as a
// Catmull-Rom curve (P6-CHORUS-S1), Age's gentler drive (S2) and Flange's even sweep (S3), the
// Vocal double preset (S4) and Spread's new default (S5). Revisions 0 and 1 rendering as before is
// ChorusP6Tests' (revision 0 against v1.7.4; revision 1 with its filters held).
//
// The limits come from docs/phase6-design/chorus-model.py: |pitch| near the points 0.40 x its rms
// (smoothstep 0.07), the share of |pitch| that repeats each cycle 12.1 % (smoothstep 24.9 %), the
// curve's worst value 1.25. S2: THD through the curve scales as the drive squared, so Age 25 %
// gives (1.1875 / 1.75)^2 = 0.46 of today's. S3 at Delay 7 ms, Depth 100 %: each full octave of the
// notch's travel 12 to 21 % of the time (today 8 to 33 %; scratch model with the plugin's limits).

#include "ChorusDsp.h"
#include "ChorusProcessor.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace
{
constexpr double rate = 48000.0;
constexpr double pi = std::numbers::pi;

struct CurveStats
{
    double atPoints = 0.0, repeating = 0.0, peak = 0.0;
};

// The model's stats(): the slope's magnitude near each point over its rms, and the share of its
// variance that repeats every cycle.
CurveStats curveStats (bool catmull)
{
    constexpr int perCycle = 64, cycles = 4000;
    std::vector<double> curve ((size_t) (perCycle * cycles + 1));

    for (size_t i = 0; i < curve.size(); ++i)
        curve[i] = ChorusDsp::lfoValue (ChorusDsp::smoothRandom, ((double) i + 0.5) / perCycle, 101u, catmull);

    std::vector<double> magnitude (curve.size() - 1);
    auto squares = 0.0, peak = 0.0;

    for (size_t i = 0; i + 1 < curve.size(); ++i)
    {
        const auto slope = (curve[i + 1] - curve[i]) * perCycle;
        magnitude[i] = std::abs (slope);
        squares += slope * slope;
        peak = std::max (peak, std::abs (curve[i]));
    }

    const auto rms = std::sqrt (squares / (double) magnitude.size());
    std::vector<double> profile ((size_t) perCycle, 0.0);
    auto mean = 0.0, variance = 0.0;

    for (size_t i = 0; i < magnitude.size(); ++i)
    {
        profile[i % perCycle] += magnitude[i] / cycles;
        mean += magnitude[i] / (double) magnitude.size();
    }

    for (const auto m : magnitude)
        variance += (m - mean) * (m - mean) / (double) magnitude.size();

    auto profileMean = 0.0, profileVariance = 0.0;

    for (const auto p : profile)
        profileMean += p / perCycle;

    for (const auto p : profile)
        profileVariance += (p - profileMean) * (p - profileMean) / perCycle;

    return { profile[0] / rms, 100.0 * profileVariance / variance, peak };
}

// Renders a mono-tone wet signal: one voice, no modulation, filters off, wet only.
std::vector<float> renderTone (double hz, double db, double ageAmount, int revision, int numSamples)
{
    ChorusDsp::Targets t;
    t.dspRevision = revision;
    t.voices = 1;
    t.depth = 0.0;
    t.age = ageAmount;
    t.lowCutOn = t.highCutOn = t.bassMono = false;
    t.wetGain = 1.0;
    t.dryGain = 0.0;

    ChorusDsp dsp;
    dsp.prepare (rate);
    dsp.snapToTargets (t);

    const auto amplitude = std::pow (10.0, db / 20.0);
    std::vector<float> left ((size_t) numSamples), right ((size_t) numSamples);

    for (int i = 0; i < numSamples; ++i)
        left[(size_t) i] = right[(size_t) i] = (float) (amplitude * std::sin (2.0 * pi * hz * i / rate));

    for (int start = 0; start < numSamples; start += 256)
    {
        float* channels[] { left.data() + start, right.data() + start };
        dsp.process (channels, 2, std::min (256, numSamples - start));
    }

    return left;
}

// THD over the last half second (a whole number of cycles at the tested frequencies).
double thdPercent (const std::vector<float>& x, double hz)
{
    const auto length = (int) (0.5 * rate);
    const auto start = (int) x.size() - length;
    const auto at = [&] (double f)
    {
        std::complex<double> sum;

        for (int i = 0; i < length; ++i)
            sum += (double) x[(size_t) (start + i)] * std::polar (1.0, -2.0 * pi * f * i / rate);

        return std::abs (sum);
    };

    auto harmonics = 0.0;

    for (int k = 2; k < 10 && k * hz < 0.45 * rate; ++k)
        harmonics += std::pow (at (k * hz), 2.0);

    return 100.0 * std::sqrt (harmonics) / at (hz);
}
} // namespace

// 1. P6-CHORUS-S1 ------------------------------------------------------------------------------

TEST_CASE ("Chorus round 2 S1: smooth random keeps moving through its points", "[chorus][round2]")
{
    const auto today = curveStats (false), now = curveStats (true);

    std::printf ("chorus round2 S1: |pitch| at the points / rms %.2f (today %.2f), repeating %.1f %% (today %.1f %%), peak %.3f\n",
                 now.atPoints, today.atPoints, now.repeating, today.repeating, now.peak);
    CHECK (today.atPoints < 0.3);
    CHECK (now.atPoints > 0.3);
    CHECK (now.repeating < 15.0);
    CHECK (now.peak <= ChorusDsp::catmullOvershoot);
}

TEST_CASE ("Chorus round 2 S1: the sweep stays inside the delay at every Delay and Depth", "[chorus][round2]")
{
    for (const auto mode : { (int) ChorusDsp::classic, (int) ChorusDsp::doubler, (int) ChorusDsp::dimension, (int) ChorusDsp::flange })
    {
        for (auto delayMs = ChorusDsp::minDelayMs; delayMs <= ChorusDsp::maxDelayMs; delayMs *= 1.1)
        {
            for (const auto depth : { 0.25, 0.5, 1.0 })
            {
                const auto centre = ChorusDsp::centreDelayMs (mode, delayMs);
                const auto sweep = ChorusDsp::sweepMs (mode, delayMs, depth, true);
                CHECK (centre - ChorusDsp::catmullOvershoot * sweep >= 0.05 * centre - 1.0e-12);
                CHECK (sweep <= ChorusDsp::sweepMs (mode, delayMs, depth));
            }
        }
    }
}

TEST_CASE ("Chorus round 2 S1: Doubler at revision 2 never reads past the delay's start", "[chorus][round2]")
{
    // The display's columns are the voices' left delays as the DSP reads them.
    const auto delayMs = GENERATE (1.0, 3.0, 7.0);

    ChorusDsp::Targets t;
    t.dspRevision = 2;
    t.mode = ChorusDsp::doubler;
    t.delayMs = delayMs;
    t.depth = 1.0;
    t.rateHz = 3.0;
    t.voices = 6;

    ChorusDsp dsp;
    dsp.prepare (rate);
    dsp.snapToTargets (t);

    std::vector<float> left (256, 0.0f), right (256, 0.0f);
    std::vector<ChorusDsp::HistoryColumn> columns (4096);
    auto shortest = 1.0e9;

    for (int block = 0; block < (int) (10.0 * rate) / 256; ++block)
    {
        float* channels[] { left.data(), right.data() };
        dsp.process (channels, 2, 256);

        const auto count = dsp.popHistory (columns.data(), (int) columns.size());

        for (int c = 0; c < count; ++c)
            for (int v = 0; v < columns[(size_t) c].voices; ++v)
                shortest = std::min (shortest, (double) columns[(size_t) c].delayMs[(size_t) v]);
    }

    std::printf ("chorus round2 S1 Doubler, Delay %.0f ms, Depth 100 %%: shortest delay read %.3f ms\n", delayMs, shortest);
    CHECK (shortest >= 0.05 * delayMs - 1.0e-6);
}

// 2. P6-CHORUS-S2 ------------------------------------------------------------------------------

TEST_CASE ("Chorus round 2 S2: Age 25 % distorts half as much, Age 100 % as before", "[chorus][round2]")
{
    CHECK (ChorusDsp::ageDrive (1.0, 2) == ChorusDsp::ageDrive (1.0, 1));
    CHECK (ChorusDsp::ageDrive (0.25, 1) == 1.75);

    if (! ChorusDsp::ageSquaredInRevision2)
        return;

    CHECK (ChorusDsp::ageDrive (0.25, 2) == 1.1875);

    for (const auto hz : { 200.0, 1000.0, 3000.0 })
    {
        const auto today = thdPercent (renderTone (hz, -12.0, 0.25, 1, (int) rate), hz);
        const auto now = thdPercent (renderTone (hz, -12.0, 0.25, 2, (int) rate), hz);
        std::printf ("chorus round2 S2: %4.0f Hz at -12 dBFS, Age 25 %%: THD %.3f %% (today %.3f %%, ratio %.2f)\n", hz, now, today, now / today);
        CHECK (now <= 0.5 * today);
    }
}

// 3. P6-CHORUS-S3 ------------------------------------------------------------------------------

TEST_CASE ("Chorus round 2 S3: Flange's notch spends even time in each octave", "[chorus][round2]")
{
    if (! ChorusDsp::evenFlangeInRevision2)
        return;

    const auto shares = [] (int revision)
    {
        ChorusDsp::Targets t;
        t.dspRevision = revision;
        t.mode = ChorusDsp::flange;
        t.delayMs = 7.0;
        t.depth = 1.0;
        t.rateHz = 1.0;
        t.voices = 1;

        ChorusDsp dsp;
        dsp.prepare (rate);
        dsp.snapToTargets (t);

        std::vector<float> left (240, 0.0f), right (240, 0.0f);
        std::vector<ChorusDsp::HistoryColumn> columns (4096);
        std::vector<double> notches;

        for (int block = 0; block < (int) (20.0 * rate) / 240; ++block)
        {
            float* channels[] { left.data(), right.data() };
            dsp.process (channels, 2, 240);

            const auto count = dsp.popHistory (columns.data(), (int) columns.size());

            for (int c = 0; c < count; ++c)
                notches.push_back (1.0 / (2.0 * 0.001 * (double) columns[(size_t) c].delayMs[0]));
        }

        // Octaves on powers of two, as the model's histogram; only the octaves the notch crosses
        // whole are judged.
        const auto [low, high] = std::minmax_element (notches.begin(), notches.end());
        std::vector<double> result;

        for (auto edge = std::exp2 (std::ceil (std::log2 (*low))); 2.0 * edge <= *high; edge *= 2.0)
        {
            const auto inside = std::count_if (notches.begin(), notches.end(), [edge] (double n) { return n >= edge && n < 2.0 * edge; });
            result.push_back (100.0 * (double) inside / (double) notches.size());
        }

        return result;
    };

    const auto today = shares (1), now = shares (2);
    auto line = std::string(), lineToday = std::string();

    for (const auto s : now)
        line += " " + std::to_string ((int) std::round (s));

    for (const auto s : today)
        lineToday += " " + std::to_string ((int) std::round (s));

    std::printf ("chorus round2 S3: whole octaves' shares, %%:%s (today%s)\n", line.c_str(), lineToday.c_str());
    REQUIRE (now.size() >= 4);

    for (const auto s : now)
    {
        CHECK (s >= 10.0);
        CHECK (s <= 25.0);
    }

    CHECK (*std::max_element (today.begin(), today.end()) > 25.0);
}

TEST_CASE ("Chorus round 2 S3: the even sweep keeps today's limits", "[chorus][round2]")
{
    // Depth 100 %, sine: the delay read reaches 0.05 and 1.95 x the centre at both revisions.
    const auto extremes = [] (int revision)
    {
        ChorusDsp::Targets t;
        t.dspRevision = revision;
        t.mode = ChorusDsp::flange;
        t.delayMs = 7.0;
        t.depth = 1.0;
        t.rateHz = 2.0;
        t.voices = 1;

        ChorusDsp dsp;
        dsp.prepare (rate);
        dsp.snapToTargets (t);

        std::vector<float> left (16, 0.0f), right (16, 0.0f);
        std::vector<ChorusDsp::HistoryColumn> columns (4096);
        auto lowest = 1.0e9, highest = 0.0;

        for (int block = 0; block < (int) (4.0 * rate) / 16; ++block)
        {
            float* channels[] { left.data(), right.data() };
            dsp.process (channels, 2, 16);

            const auto count = dsp.popHistory (columns.data(), (int) columns.size());

            for (int c = 0; c < count; ++c)
            {
                lowest = std::min (lowest, (double) columns[(size_t) c].delayMs[0]);
                highest = std::max (highest, (double) columns[(size_t) c].delayMs[0]);
            }
        }

        return std::pair { lowest, highest };
    };

    const auto centre = ChorusDsp::centreDelayMs (ChorusDsp::flange, 7.0);
    const auto [lowToday, highToday] = extremes (1);
    const auto [lowNow, highNow] = extremes (2);

    std::printf ("chorus round2 S3 limits: %.3f to %.3f ms (today %.3f to %.3f; 0.05 and 1.95 x the centre %.3f and %.3f)\n",
                 lowNow, highNow, lowToday, highToday, 0.05 * centre, 1.95 * centre);
    CHECK (std::abs (lowNow / lowToday - 1.0) < 0.1);
    CHECK (std::abs (highNow / highToday - 1.0) < 0.02);
    CHECK (lowNow >= 0.05 * centre * 0.999);
    CHECK (highNow <= 1.95 * centre * 1.001);
}

// 4. P6-CHORUS-S4 and S5 -----------------------------------------------------------------------

TEST_CASE ("Chorus round 2 S4 and S5: Vocal double doubles, and Spread defaults to 100 %", "[chorus][round2]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    ChorusProcessor processor;
    auto& apvts = processor.getApvts();

    CHECK (processor.getDspRevision() == 2);
    CHECK (apvts.getRawParameterValue ("spread")->load() == 100.0f);
    CHECK (processor.valueForMissingParameter ("spread", 100.0f) == 60.0f);
    CHECK (processor.valueForMissingParameter ("depth", 45.0f) == 45.0f);

    const auto names = processor.getPresets().getFactoryNames();
    const auto index = names.indexOf ("Vocal double");
    REQUIRE (index >= 0);
    processor.getPresets().load (index);

    CHECK (processor.read ("delay") == 20.0f);
    CHECK (processor.read ("depth") == 30.0f);
    CHECK (processor.read ("spread") == 100.0f);
    CHECK (processor.readTargets().mode == ChorusDsp::doubler);

    // S5: at Spread 100 % the voices' sines cancel in a mono sum, 2 to 6 voices.
    for (int voices = 2; voices <= ChorusDsp::maxVoices; ++voices)
    {
        std::complex<double> sum;

        for (int v = 0; v < voices; ++v)
            sum += std::polar (1.0, 2.0 * pi * ChorusDsp::offsetFor (1.0, v, voices));

        CHECK (std::abs (sum) / voices < 1.0e-9);
    }
}

// CHORUS-5 (design note, section 6): Age's aliasing, measured once. Age 100 %, a -6 dBFS 5 kHz
// tone, the wet's largest component that isn't the tone or one of its harmonics, against full
// scale. Closed if under -80 dBFS; the figure goes in the As built.
TEST_CASE ("Chorus round 2 CHORUS-5: Age 100 %'s aliasing", "[chorus][round2]")
{
    constexpr int n = 32768;
    const auto wet = renderTone (5000.0, -6.0, 1.0, 2, n + (int) rate);

    std::vector<std::complex<double>> spectrum ((size_t) n);
    auto windowSum = 0.0;

    for (int i = 0; i < n; ++i)
    {
        const auto w = 0.5 - 0.5 * std::cos (2.0 * pi * i / n);
        spectrum[(size_t) i] = (double) wet[wet.size() - (size_t) n + (size_t) i] * w;
        windowSum += w;
    }

    // A plain DFT by FFT (radix 2, in place).
    for (size_t i = 1, j = 0; i < (size_t) n; ++i)
    {
        auto bit = (size_t) n >> 1;

        for (; (j & bit) != 0; bit >>= 1)
            j ^= bit;

        j |= bit;

        if (i < j)
            std::swap (spectrum[i], spectrum[j]);
    }

    for (size_t size = 2; size <= (size_t) n; size <<= 1)
    {
        const auto step = std::polar (1.0, -2.0 * pi / (double) size);

        for (size_t start = 0; start < (size_t) n; start += size)
        {
            std::complex<double> w (1.0, 0.0);

            for (size_t k = 0; k < size / 2; ++k)
            {
                const auto t = spectrum[start + k + size / 2] * w;
                spectrum[start + k + size / 2] = spectrum[start + k] - t;
                spectrum[start + k] += t;
                w *= step;
            }
        }
    }

    auto worst = 0.0, worstHz = 0.0;

    for (int k = 1; k < n / 2; ++k)
    {
        const auto hz = k * rate / n;
        const auto nearest = std::round (hz / 5000.0) * 5000.0;

        if (hz < 50.0 || (nearest > 0.0 && std::abs (hz - nearest) < 30.0))
            continue;

        const auto level = 2.0 * std::abs (spectrum[(size_t) k]) / windowSum;

        if (level > worst)
        {
            worst = level;
            worstHz = hz;
        }
    }

    std::printf ("chorus round2 CHORUS-5: Age 100 %%, -6 dBFS 5 kHz: largest other component %.1f dBFS at %.0f Hz\n",
                 20.0 * std::log10 (worst + 1.0e-30), worstHz);
    SUCCEED();
}
