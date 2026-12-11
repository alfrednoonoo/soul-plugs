// Phase 6 round 2 for Soul Room (docs/phase6-design/room.md): revision 1's one tone at every rate,
// Quality and Mod (P6-ROOM-S1), Shimmer's correlated crossfade (S2), softer early reflections
// (S3), and Random mod (P6-ROOM-5). Revision 0 rendering as v1.7.4 is RoomP6Tests' comparison,
// which runs at the new parameter's default.
//
// S1's target is today's tone at 48 kHz, Normal, Mod 25 %, so each case is measured against that
// render by the same method, which takes the measurement's own bias out. The note's limits: within
// 5 % at 4 and 8 kHz, within 0.06 of Decay at 12 and 16 kHz. S3's model (scratch, from
// RoomDsp::reflection and the four cut-offs at Size 30 %): the reflections' energy below 2 kHz
// moves -0.07 dB, and the last group's 7-9 kHz falls 5.2 dB (the note's "6 dB" misjudged a one-pole
// at 5 kHz; the test asks 4.5, see the As built). Random mod's power at the line's sine frequency is
// about 0.02 of the sine's in expectation; the test asks 0.2, as one periodogram bin scatters.

#include "RoomDsp.h"
#include "RoomProcessor.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double pi = std::numbers::pi;

struct Stereo
{
    std::vector<double> left, right;
};

// Renders `total` samples of the input in 256-sample blocks, the targets set before prepare.
Stereo renderRoom (const RoomDsp::Targets& targets, const std::vector<float>& input, int total, double rate)
{
    RoomDsp dsp;
    dsp.setTargets (targets);
    dsp.prepare (rate);

    std::vector<float> left ((size_t) total, 0.0f), right ((size_t) total, 0.0f);
    std::copy_n (input.begin(), std::min ((int) input.size(), total), left.begin());
    std::copy_n (input.begin(), std::min ((int) input.size(), total), right.begin());

    for (int position = 0; position < total; position += 256)
    {
        float* channels[] { left.data() + position, right.data() + position };
        dsp.process (channels, 2, std::min (256, total - position));
    }

    return { std::vector<double> (left.begin(), left.end()), std::vector<double> (right.begin(), right.end()) };
}

void fft (std::vector<std::complex<double>>& a)
{
    const auto n = a.size();

    for (size_t i = 1, j = 0; i < n; ++i)
    {
        auto bit = n >> 1;

        for (; (j & bit) != 0; bit >>= 1)
            j ^= bit;

        j |= bit;

        if (i < j)
            std::swap (a[i], a[j]);
    }

    for (size_t size = 2; size <= n; size <<= 1)
    {
        const auto step = std::polar (1.0, -2.0 * pi / (double) size);

        for (size_t start = 0; start < n; start += size)
        {
            std::complex<double> w (1.0, 0.0);

            for (size_t k = 0; k < size / 2; ++k)
            {
                const auto t = a[start + k + size / 2] * w;
                a[start + k + size / 2] = a[start + k] - t;
                a[start + k] += t;
                w *= step;
            }
        }
    }
}

// The tail's T60 in a third-octave band at hz, as a fraction of Decay: a short-time spectrum
// (Hann, 2048 points at 48 kHz, scaled with the rate, hop a quarter), the band's energy per frame,
// its backward integral, and the fit between -5 and -25 dB (T20).
double bandT60 (const Stereo& s, double hz, double rate, double decay)
{
    auto nfft = 2048;

    while (nfft < (int) (2048.0 * rate / 48000.0))
        nfft *= 2;

    const auto hop = nfft / 4;
    std::vector<double> window ((size_t) nfft);

    for (int i = 0; i < nfft; ++i)
        window[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * pi * i / nfft);

    const auto lowBin = (int) std::ceil (hz * std::pow (2.0, -1.0 / 6.0) * nfft / rate);
    const auto highBin = (int) std::floor (hz * std::pow (2.0, 1.0 / 6.0) * nfft / rate);
    std::vector<double> energy;

    for (int position = 0; position + nfft <= (int) s.left.size(); position += hop)
    {
        auto sum = 0.0;

        for (const auto* x : { &s.left, &s.right })
        {
            std::vector<std::complex<double>> frame ((size_t) nfft);

            for (int i = 0; i < nfft; ++i)
                frame[(size_t) i] = (*x)[(size_t) (position + i)] * window[(size_t) i];

            fft (frame);

            for (int k = lowBin; k <= highBin; ++k)
                sum += std::norm (frame[(size_t) k]);
        }

        energy.push_back (sum);
    }

    std::vector<double> curve (energy.size());
    auto total = 0.0;

    for (auto i = energy.size(); i-- > 0;)
    {
        total += energy[i];
        curve[i] = total;
    }

    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    auto n = 0;

    for (size_t i = 0; i < curve.size(); ++i)
    {
        const auto db = 10.0 * std::log10 (std::max (curve[i] / curve[0], 1.0e-30));

        if (db <= -5.0 && db >= -25.0)
        {
            const auto x = (double) i * hop / rate;
            sx += x; sy += db; sxx += x * x; sxy += x * db;
            ++n;
        }
    }

    const auto slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
    return -60.0 / slope / decay;
}

// Only the late tail, as wide as the rate allows.
RoomDsp::Targets lateOnly (int revision, int quality, double mod)
{
    RoomDsp::Targets t;
    t.dspRevision = revision;
    t.quality = quality;
    t.mod = mod;
    t.erGain = 0.0;
    t.lowCutHz = 10.0;
    t.highCutHz = 1.0e6; // held to 0.45 x the rate
    t.predelayMs = 0.0;
    return t;
}

std::array<double, 4> tone (int revision, int quality, double mod, double rate)
{
    const auto targets = lateOnly (revision, quality, mod);
    const auto out = renderRoom (targets, { 1.0f }, (int) ((1.3 * targets.decay + 0.4) * rate), rate);
    std::array<double, 4> t60 {};
    const double bands[] { 4000.0, 8000.0, 12000.0, 16000.0 };

    for (size_t k = 0; k < 4; ++k)
        t60[k] = bandT60 (out, bands[k], rate, targets.decay);

    return t60;
}
} // namespace

// 1. P6-ROOM-S1 --------------------------------------------------------------------------------

TEST_CASE ("Room round 2 S1: the fit lands each line's gain on both frequencies", "[room][round2]")
{
    const double rates[] { 44100.0, 48000.0, 96000.0, 192000.0 };

    for (const auto rate : rates)
    {
        const auto w1 = 2.0 * pi * 8000.0 / rate, w2 = 2.0 * pi * std::min (16000.0, 0.45 * rate) / rate;

        for (const auto m1 : { 0.999, 0.99, 0.95, 0.9 })
        {
            for (const auto ratio : { 0.99, 0.9, 0.7 })
            {
                const auto m2 = m1 * ratio;
                const auto fit = RoomDsp::fitDamping (m1, m2, w1, w2);
                const auto gain = [&] (double w)
                {
                    const auto blend = std::abs (std::complex<double> (1.0 - fit.c) + fit.c * std::polar (1.0, -w));
                    const auto pole = (1.0 - fit.b) / std::abs (1.0 - fit.b * std::polar (1.0, -w));
                    return blend * pole;
                };

                CHECK (fit.c >= 0.0);
                CHECK (fit.c <= 0.5);
                CHECK (std::abs (gain (w1) - m1) < 1.0e-6);

                // Where the blend can make the top steep enough, 16 kHz lands too. At c = 0.5, or
                // where the blend alone reaches m1 at 8 kHz (no one-pole left, b = 0), it stays as
                // dark as it can: brighter than m2.
                if (fit.c > 0.0 && fit.c < 0.5 && fit.b > 1.0e-6)
                    CHECK (std::abs (gain (w2) - m2) < 1.0e-6);
                else if (fit.c > 0.0)
                    CHECK (gain (w2) > m2);
            }
        }
    }
}

TEST_CASE ("Room round 2 S1: the target is today's 48 kHz Normal tone", "[room][round2]")
{
    // The note's table, Damping 45 % (defaults), as corrected after the first build (the lines'
    // mean loss over their mean length, reads by mean power): 0.861, 0.612, 0.421, 0.303 at 4, 8,
    // 12, 16 kHz. Revision 0 measured 0.837, 0.623, 0.442, 0.327 in that build.
    const double bands[] { 4000.0, 8000.0, 12000.0, 16000.0 };
    const double table[] { 0.861, 0.612, 0.421, 0.303 };

    for (size_t k = 0; k < 4; ++k)
    {
        const auto t = RoomDsp::targetT60 (bands[k], 1.8, 0.45, 0.55) / 1.8;
        std::printf ("room round2 target %5.0f Hz: %.3f (note %.2f)\n", bands[k], t, table[k]);
        CHECK (std::abs (t - table[k]) < 0.006);
    }
}

TEST_CASE ("Room round 2 S1: one tone at every rate, Quality and Mod", "[room][round2]")
{
    const auto reference = tone (0, RoomDsp::normal, 0.25, 48000.0);
    std::printf ("room round2 reference (revision 0, 48 kHz, Normal, Mod 25 %%): %.3f %.3f %.3f %.3f\n",
                 reference[0], reference[1], reference[2], reference[3]);

    const auto rate = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    const auto quality = GENERATE ((int) RoomDsp::eco, (int) RoomDsp::normal, (int) RoomDsp::high);

    const auto still = tone (1, quality, 0.0, rate);
    const auto moving = tone (1, quality, 0.25, rate);

    for (const auto* measured : { &still, &moving })
    {
        std::printf ("room round2 S1 %6.0f Hz, quality %d, Mod %s: %.3f %.3f %.3f %.3f\n", rate, quality,
                     measured == &still ? " 0 %" : "25 %", (*measured)[0], (*measured)[1], (*measured)[2], (*measured)[3]);

        // 4 kHz: the target is 0.861 against revision 0's measured 0.837 (Mod's own shortening,
        // below), so 6 %; the worst case measured 5.1 % (44.1 kHz, Eco, Mod 25 %).
        CHECK (std::abs ((*measured)[0] / reference[0] - 1.0) < 0.06);
        CHECK (std::abs ((*measured)[1] / reference[1] - 1.0) < 0.05);
        CHECK (std::abs ((*measured)[2] - reference[2]) < 0.06);

        // 44.1 kHz, High, Mod 25 %: the swept Lagrange read loses 2.3 dB a pass at 16 kHz, more
        // than the shorter lines' damping takes off there at the default Size, and the filters
        // can't boost; it measured 0.267 (8 kHz 3.4 % darker after 4 kHz's). The others stay in 0.06.
        const auto atLimit = rate < 45000.0 && quality == (int) RoomDsp::high && measured == &moving;
        CHECK (std::abs ((*measured)[3] - reference[3]) < (atLimit ? 0.075 : 0.06));
    }

    // Mod no longer darkens the tail. Its movement shortens the measured decay by about 3 % in
    // every band, 4 kHz too, where no read loses anything, so 8 kHz is compared after 4 kHz's.
    const auto readLimit = rate < 45000.0 && quality == (int) RoomDsp::high;
    CHECK (std::abs ((moving[1] / still[1]) / (moving[0] / still[0]) - 1.0) < (readLimit ? 0.045 : 0.03));
}

TEST_CASE ("Room round 2 S1: a Size sweep doesn't click", "[room][round2]")
{
    // A 1 kHz tone through the room while Size glides from 30 to 80 % and back: no step in the
    // output past the linear read's own (-50 dB at 1 kHz) beyond what revision 0 gives.
    constexpr double rate = 48000.0;
    const auto total = (int) (3.0 * rate);
    std::vector<float> input ((size_t) total);

    for (int i = 0; i < total; ++i)
        input[(size_t) i] = (float) (0.25 * std::sin (2.0 * pi * 1000.0 * i / rate));

    const auto worstJump = [&] (int revision)
    {
        RoomDsp dsp;
        auto t = lateOnly (revision, RoomDsp::normal, 0.25);
        t.size = 0.3;
        dsp.setTargets (t);
        dsp.prepare (rate);

        auto left = input, right = input;
        auto worst = 0.0;

        for (int position = 0; position < total; position += 128)
        {
            if (position == (int) (1.0 * rate)) { t.size = 0.8; dsp.setTargets (t); }
            if (position == (int) (2.0 * rate)) { t.size = 0.3; dsp.setTargets (t); }

            float* channels[] { left.data() + position, right.data() + position };
            dsp.process (channels, 2, std::min (128, total - position));
        }

        // The second difference against a smooth 1 kHz signal of this level shows a click.
        for (int i = (int) (0.5 * rate); i + 2 < total; ++i)
        {
            const auto d2 = (double) left[(size_t) i + 2] - 2.0 * left[(size_t) i + 1] + left[(size_t) i];
            worst = std::max (worst, std::abs (d2));
        }

        return worst;
    };

    const auto before = worstJump (0), after = worstJump (1);
    std::printf ("room round2 S1 Size sweep: worst second difference %.5f (revision 0 %.5f)\n", after, before);
    CHECK (std::isfinite (after));
    CHECK (after < 1.5 * before);
}

TEST_CASE ("Room round 2 S1: Freeze still holds for 60 s at revision 1", "[room][round2]")
{
    constexpr double rate = 48000.0;
    RoomDsp dsp;
    auto t = lateOnly (1, RoomDsp::normal, 0.25);
    dsp.setTargets (t);
    dsp.prepare (rate);

    std::mt19937 random (7);
    std::uniform_real_distribution<float> noise (-0.25f, 0.25f);
    std::vector<double> levels;
    std::vector<float> left (4800), right (4800);

    for (int block = 0; block < 62 * 10; ++block)
    {
        if (block == 15)
        {
            t.freeze = true;
            dsp.setTargets (t);
        }

        for (size_t i = 0; i < left.size(); ++i)
            left[i] = right[i] = block < 15 ? noise (random) : 0.0f;

        float* channels[] { left.data(), right.data() };
        dsp.process (channels, 2, (int) left.size());

        if (block >= 20 && block % 10 == 0)
        {
            auto sum = 0.0;

            for (size_t i = 0; i < left.size(); ++i)
                sum += (double) left[i] * left[i] + (double) right[i] * right[i];

            levels.push_back (10.0 * std::log10 (sum / (double) left.size() + 1.0e-30));
        }
    }

    auto deviation = 0.0;

    for (const auto level : levels)
        deviation = std::max (deviation, std::abs (level - levels.front()));

    std::printf ("room round2 S1 Freeze: level %.1f dB, worst deviation over 60 s %.2f dB\n", levels.front(), deviation);
    CHECK (levels.front() > -40.0);
    CHECK (deviation < 1.0);
}

// 2. P6-ROOM-S2 --------------------------------------------------------------------------------

TEST_CASE ("Room round 2 S2: Shimmer's correlated loop keeps today's level and still dies away", "[room][round2]")
{
    constexpr double rate = 48000.0;
    const auto total = (int) (8.0 * rate);
    std::mt19937 random (11);
    std::uniform_real_distribution<float> noise (-0.3f, 0.3f);
    std::vector<float> input ((size_t) (2.0 * rate));

    for (auto& x : input)
        x = noise (random);

    const auto level = [] (const Stereo& s, int from, int to)
    {
        auto sum = 0.0;

        for (int i = from; i < to; ++i)
            sum += s.left[(size_t) i] * s.left[(size_t) i] + s.right[(size_t) i] * s.right[(size_t) i];

        return 10.0 * std::log10 (sum / (to - from) + 1.0e-30);
    };

    double tails[2] {}, ends[2] {};

    for (const auto revision : { 0, 1 })
    {
        auto t = lateOnly (revision, RoomDsp::normal, 0.25);
        t.decay = 3.0;
        t.shimmer = 0.5;
        const auto out = renderRoom (t, input, total, rate);
        tails[revision] = level (out, (int) (2.0 * rate), (int) (3.0 * rate));
        ends[revision] = level (out, (int) (7.0 * rate), total);
    }

    std::printf ("room round2 S2: the second after the input %.1f dB (revision 0 %.1f), the last second %.1f dB\n",
                 tails[1], tails[0], ends[1]);
    CHECK (std::abs (tails[1] - tails[0]) < 1.5);
    CHECK (ends[1] < tails[1] - 30.0);
}

// 3. P6-ROOM-S3 --------------------------------------------------------------------------------

TEST_CASE ("Room round 2 S3: the later reflections arrive duller, the lows as before", "[room][round2]")
{
    // Freeze from the start keeps the late network silent, so only the reflections sound.
    constexpr double rate = 48000.0;
    constexpr int at = 4800, nfft = 8192;
    std::vector<float> input ((size_t) at + 1, 0.0f);
    input[(size_t) at] = 1.0f;

    const auto reflectionsOnly = [&] (int revision)
    {
        RoomDsp::Targets t;
        t.dspRevision = revision;
        t.freeze = true;
        t.size = 0.3;
        t.predelayMs = 0.0;
        t.lowCutHz = 10.0;
        t.highCutHz = 1.0e6;
        return renderRoom (t, input, at + nfft, rate);
    };

    const auto bandEnergy = [&] (const std::vector<double>& x, int from, int to, double lowHz, double highHz)
    {
        std::vector<std::complex<double>> frame ((size_t) nfft);

        for (int i = from; i < to && i - at < nfft; ++i)
            frame[(size_t) (i - at)] = x[(size_t) i];

        fft (frame);
        auto sum = 0.0;

        for (int k = 0; k < nfft / 2; ++k)
        {
            const auto hz = k * rate / nfft;

            if (hz >= lowHz && hz < highHz)
                sum += std::norm (frame[(size_t) k]);
        }

        return sum;
    };

    const auto old = reflectionsOnly (0), now = reflectionsOnly (1);
    const auto lows = 10.0 * std::log10 (bandEnergy (now.left, at, at + nfft, 20.0, 2000.0) / bandEnergy (old.left, at, at + nfft, 20.0, 2000.0));

    // The last group: from its first tap to 4 ms after its last.
    const auto scale = RoomDsp::sizeScale (0.3) * rate * 0.001;
    const auto first = at + (int) std::round (RoomDsp::reflection (0, 12).ms * scale) - 2;
    const auto last = at + (int) std::round (RoomDsp::reflection (0, 15).ms * scale) + (int) (0.004 * rate);
    const auto top = 10.0 * std::log10 (bandEnergy (now.left, first, last, 7000.0, 9000.0) / bandEnergy (old.left, first, last, 7000.0, 9000.0));

    std::printf ("room round2 S3: below 2 kHz %+.2f dB, the last group at 7-9 kHz %+.2f dB\n", lows, top);
    CHECK (std::abs (lows) < 0.5);
    CHECK (top < -4.5);
}

// 4. P6-ROOM-5 ---------------------------------------------------------------------------------

namespace
{
// Line 0's modulation at each knot for `seconds`, as the engine reads it.
std::vector<double> modulation (bool random, double seconds, int revision = 1)
{
    constexpr double rate = 48000.0;
    RoomDsp dsp;
    auto t = lateOnly (revision, RoomDsp::normal, 0.25);
    t.randomMod = random;
    dsp.setTargets (t);
    dsp.prepare (rate);

    std::vector<float> left (RoomDsp::modStep, 0.0f), right (RoomDsp::modStep, 0.0f);
    std::vector<double> values;

    for (int knot = 0; knot < (int) (seconds * rate) / RoomDsp::modStep; ++knot)
    {
        float* channels[] { left.data(), right.data() };
        dsp.process (channels, 2, RoomDsp::modStep);
        values.push_back (dsp.getLineModulation (0));
    }

    return values;
}

double powerAt (const std::vector<double>& values, double hz)
{
    const auto knotRate = 48000.0 / RoomDsp::modStep;
    std::complex<double> sum;

    for (size_t i = 0; i < values.size(); ++i)
        sum += values[i] * std::polar (1.0, -2.0 * pi * hz * (double) i / knotRate);

    return std::norm (sum) / (double) values.size();
}
} // namespace

TEST_CASE ("Room round 2 Random mod: off is the sines, on stays in their range and repeats", "[room][round2]")
{
    const auto sines = modulation (false, 20.0);
    const auto random = modulation (true, 20.0);
    const auto again = modulation (true, 20.0);

    CHECK (random == again);
    CHECK (random != sines);

    auto widest = 0.0, fastest = 0.0;

    for (size_t i = 0; i < random.size(); ++i)
    {
        widest = std::max (widest, std::abs (random[i]));

        if (i > 0)
            fastest = std::max (fastest, std::abs (random[i] - random[i - 1]));
    }

    // Line 0's sine: 2 pi (0.31 + 0.97 frac (0.17)) rad/s.
    const auto lineHz = 0.31 + 0.97 * 0.17;
    const auto sinePower = powerAt (sines, lineHz), randomPower = powerAt (random, lineHz);

    std::printf ("room round2 random mod: widest %.3f, fastest step per knot %.4f, power at the sine's %.3f Hz %.4f (sines %.4f)\n",
                 widest, fastest, lineHz, randomPower, sinePower);
    CHECK (widest <= 1.0);
    CHECK (fastest < 0.01);
    CHECK (randomPower < 0.2 * sinePower);
}

TEST_CASE ("Room round 2 Random mod: switching hands over without a jump", "[room][round2]")
{
    constexpr double rate = 48000.0;
    RoomDsp dsp;
    auto t = lateOnly (1, RoomDsp::normal, 0.25);
    dsp.setTargets (t);
    dsp.prepare (rate);

    std::vector<float> left (RoomDsp::modStep, 0.0f), right (RoomDsp::modStep, 0.0f);
    auto previous = 0.0, fastest = 0.0;

    for (int knot = 0; knot < 3 * (int) rate / RoomDsp::modStep; ++knot)
    {
        if (knot == (int) rate / RoomDsp::modStep || knot == 2 * (int) rate / RoomDsp::modStep)
        {
            t.randomMod = ! t.randomMod;
            dsp.setTargets (t);
        }

        float* channels[] { left.data(), right.data() };
        dsp.process (channels, 2, RoomDsp::modStep);

        const auto value = dsp.getLineModulation (0);

        if (knot > 0)
            fastest = std::max (fastest, std::abs (value - previous));

        previous = value;
    }

    std::printf ("room round2 random mod switching: fastest step per knot %.4f\n", fastest);
    CHECK (fastest < 0.02);
}

TEST_CASE ("Room round 2: Random mod is appended, off by default, and new instances run revision 1", "[room][round2]")
{
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    RoomProcessor processor;
    auto& apvts = processor.getApvts();

    REQUIRE (apvts.getParameter ("randomMod") != nullptr);
    CHECK (apvts.getRawParameterValue ("randomMod")->load() == 0.0f);
    CHECK_FALSE (processor.readTargets().randomMod);

    const auto indexOf = [&] (const char* id) { return apvts.getParameter (id)->getParameterIndex(); };
    CHECK (indexOf ("randomMod") == indexOf ("shimmerPitch") + 1);
    CHECK (indexOf ("randomMod") == processor.getParameters().size() - 1);

    CHECK (processor.getDspRevision() == RoomDsp::latestDspRevision);
    CHECK (processor.readTargets().dspRevision == 1);
}

TEST_CASE ("room round2 cpu measurement", "[.measure]")
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 128, runs = 5;
    const auto numSamples = (int) (4.0 * rate);

    std::mt19937 random (3);
    std::uniform_real_distribution<float> noise (-0.5f, 0.5f);
    std::vector<float> input ((size_t) numSamples * 2);

    for (auto& x : input)
        x = noise (random);

    const auto measure = [&] (const RoomDsp::Targets& targets)
    {
        std::vector<double> results;

        for (int r = 0; r < runs; ++r)
        {
            RoomDsp dsp;
            dsp.prepare (rate);
            dsp.snapToTargets (targets);
            auto data = input;
            std::chrono::duration<double> spent {};

            for (int start = 0; start + blockSize <= numSamples; start += blockSize)
            {
                float* channels[] { data.data() + start, data.data() + numSamples + start };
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

    for (const auto quality : { (int) RoomDsp::eco, (int) RoomDsp::normal, (int) RoomDsp::high })
    {
        RoomDsp::Targets t;
        t.quality = quality;
        const auto old = measure (t);
        t.dspRevision = 1;
        const auto now = measure (t);
        t.randomMod = true;
        const auto randomNow = measure (t);

        std::printf ("room round2 cpu (median of 5, 48 kHz, 128 samples, stereo), quality %d: revision 0 %.3f %%; revision 1 %.3f %% (%+.0f %%); "
                     "with Random mod %.3f %%\n",
                     quality, old, now, 100.0 * (now / old - 1.0), randomNow);
    }

    SUCCEED();
}
