// Writes Fancy Sature's auto-gain table (docs/sature.md, Decision 6). CMake builds and runs this
// before the plugin compiles, so the table always matches the curves in
// fancy/dsp/Saturation.h.
//
// For every Type, Drive (0-36 dB, 1 dB steps) and Character (-100 to +100 %, steps of 10), it
// renders fixed-seed pink noise at -18 dBFS RMS through the curve and Tape's loss and stores the gain that brings its BS.1770 loudness back to the
// input's. Tone gets its own small table, measured on the same noise.
//
// Diode and Fold (Phase 4 Wave 2, item 36) are measured at 4x instead, through a windowed-sinc
// up- and down-sampler: at high Drive they fill the spectrum, and at 1x their aliases would count
// towards the loudness (Fold at Drive 36 would read 5.9 LU louder than the plugin plays it at 4x;
// docs/research/sature-w2b-build-check.py). The first four Types are measured as they always were,
// so their values don't change.
//
// Phase 6 round 2 (docs/phase6-design/sature.md): the same measurement through the emphasis E
// before the curve and its inverse after it, as the plugin runs them: Tape with its IEC emphasis
// and no HF loss (revision 1), and every Type at Response -1, -0.5, +0.5 and +1 (Response 0 is the
// main table, which is measured exactly as before). These run on worker threads.
//
// Usage: sature-gaintable <output header>

#include <fancy/dsp/LoudnessMeter.h>
#include <fancy/dsp/Saturation.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace sat = fancy::dsp::saturation;

namespace
{
constexpr double rate = sat::tableRate;
constexpr int seconds = 2;
constexpr int length = seconds * (int) rate;

std::vector<float> pinkNoise()
{
    std::mt19937 random (18);
    std::uniform_real_distribution<double> uniform (-1.0, 1.0);

    // Paul Kellet's pink filter, with half a second of warm-up dropped.
    const auto warmUp = (int) (0.5 * rate);
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    std::vector<double> pink;

    for (int i = 0; i < length + warmUp; ++i)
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

        if (i >= warmUp)
            pink.push_back (value);
    }

    auto mean = 0.0;
    for (auto v : pink) mean += v;
    mean /= (double) pink.size();

    auto power = 0.0;
    for (auto& v : pink) { v -= mean; power += v * v; }

    const auto scale = sat::tableNoiseRms / std::sqrt (power / (double) pink.size());

    std::vector<float> out (pink.size());
    for (size_t i = 0; i < pink.size(); ++i)
        out[i] = (float) (pink[i] * scale);

    return out;
}

// A 4x windowed-sinc low-pass (Blackman, 96 taps, cut at 22 kHz), for Diode and Fold.
constexpr int factor = 4, taps = 96;

std::vector<double> lowPass()
{
    std::vector<double> h (taps);
    const auto cutoff = 22000.0 / (rate * factor);
    auto sum = 0.0;

    for (int k = 0; k < taps; ++k)
    {
        const auto m = k - 0.5 * (taps - 1);
        const auto x = 2.0 * 3.14159265358979323846 * cutoff * m;
        const auto sinc = x == 0.0 ? 1.0 : std::sin (x) / x;
        const auto phase = 2.0 * 3.14159265358979323846 * k / (taps - 1);
        h[(size_t) k] = sinc * (0.42 - 0.5 * std::cos (phase) + 0.08 * std::cos (2.0 * phase));
        sum += h[(size_t) k];
    }

    for (auto& v : h)
        v /= sum;

    return h;
}

std::vector<double> upsample (const std::vector<float>& x, const std::vector<double>& h)
{
    std::vector<double> y (x.size() * factor, 0.0);

    for (size_t j = 0; j < y.size(); ++j)
    {
        auto sum = 0.0;

        // Only every factor-th stuffed sample is non-zero.
        for (int k = (int) (j % factor); k < taps && (int) j - k >= 0; k += factor)
            sum += h[(size_t) k] * (double) x[(j - (size_t) k) / factor];

        y[j] = factor * sum;
    }

    return y;
}

std::vector<double> upsample (const std::vector<double>& x, const std::vector<double>& h)
{
    std::vector<double> y (x.size() * factor, 0.0);

    for (size_t j = 0; j < y.size(); ++j)
    {
        auto sum = 0.0;

        for (int k = (int) (j % factor); k < taps && (int) j - k >= 0; k += factor)
            sum += h[(size_t) k] * x[(j - (size_t) k) / factor];

        y[j] = factor * sum;
    }

    return y;
}

double loudness (const std::vector<float>& signal)
{
    fancy::dsp::LoudnessMeter meter;
    meter.prepare (rate);
    meter.process (signal.data(), signal.data(), (int) signal.size());
    return meter.getIntegrated();
}

std::string number (double value)
{
    char text[32];
    std::snprintf (text, sizeof (text), "%.4ff", value);
    return text;
}

// Phase 6 round 2: the emphasis E of one setting, Response's tilt then Tape's shelf, and its inverse.
struct Emphasis
{
    sat::TiltCoefficients tilt, tape;

    Emphasis (double response, bool tapeEmphasis)
    {
        tilt.set (sat::responseTotalDb * response, rate);
        tape = sat::tapeEmphasis (tapeEmphasis ? 1.0 : 0.0, rate);
    }

    std::vector<double> apply (const std::vector<float>& x) const
    {
        sat::Tilt a, b;
        std::vector<double> y (x.size());

        for (size_t i = 0; i < x.size(); ++i)
            y[i] = b.process (tape, a.process (tilt, (double) x[i]));

        return y;
    }

    void undo (std::vector<double>& y) const
    {
        const auto tapeBack = sat::inverse (tape), tiltBack = sat::inverse (tilt);
        sat::Tilt a, b;

        for (auto& v : y)
            v = b.process (tiltBack, a.process (tapeBack, v));
    }
};

// One Type's rows (Drive by Character) through an emphasis: E on the noise, the curve (Tape's
// HF loss only where the plugin still has it), then E's inverse, at 4x for Diode and Fold.
std::vector<float> measureRows (int type, double response, bool tapeEmphasis, const std::vector<float>& noise, double inputLufs,
                                const std::vector<double>& h)
{
    const Emphasis emphasis (response, tapeEmphasis);
    const auto driven = emphasis.apply (noise);
    const auto driven4 = type >= sat::diode ? upsample (driven, h) : std::vector<double> {};
    const auto tapeCoefficient = sat::TapeLoss::coefficientFor (rate);

    std::vector<double> shaped4 (driven4.size()), heard (noise.size());
    std::vector<float> heardFloat (noise.size());
    std::vector<float> rows;

    for (int drive = 0; drive < sat::tableDrives; ++drive)
    {
        const auto driveGain = std::pow (10.0, (double) drive / 20.0);
        const auto tapeAmount = tapeEmphasis ? 0.0 : sat::TapeLoss::amountFor ((double) drive, type == sat::tape ? 1.0 : 0.0);

        for (int step = 0; step < sat::tableCharacters; ++step)
        {
            const auto curve = sat::makeCurve (type, (double) (step - 10) / 10.0);
            const auto dc = curve.shape (curve.bias);
            sat::TapeLoss loss;

            if (type >= sat::diode)
            {
                for (size_t j = 0; j < driven4.size(); ++j)
                    shaped4[j] = curve.shape (driveGain * driven4[j] + curve.bias) - dc;

                for (size_t i = 0; i < heard.size(); ++i)
                {
                    auto sum = 0.0;
                    const auto j = i * factor;

                    for (int k = 0; k < taps && (int) j - k >= 0; ++k)
                        sum += h[(size_t) k] * shaped4[j - (size_t) k];

                    heard[i] = sum;
                }
            }
            else
            {
                for (size_t i = 0; i < heard.size(); ++i)
                    heard[i] = loss.process (curve.shape (driveGain * driven[i] + curve.bias) - dc, tapeCoefficient, tapeAmount);
            }

            emphasis.undo (heard);

            for (size_t i = 0; i < heard.size(); ++i)
                heardFloat[i] = (float) heard[i];

            rows.push_back ((float) (inputLufs - loudness (heardFloat)));
        }
    }

    return rows;
}

void appendRows (std::string& text, const std::vector<float>& rows, const char* indent)
{
    for (int drive = 0; drive < sat::tableDrives; ++drive)
    {
        text += indent;
        text += "{ ";

        for (int step = 0; step < sat::tableCharacters; ++step)
        {
            text += number ((double) rows[(size_t) (drive * sat::tableCharacters + step)]);
            text += step + 1 < sat::tableCharacters ? ", " : " ";
        }

        text += drive + 1 < sat::tableDrives ? "},\n" : "}\n";
    }
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf (stderr, "usage: sature-gaintable <output header>\n");
        return 1;
    }

    const auto noise = pinkNoise();
    const auto inputLufs = loudness (noise);
    const auto h = lowPass();
    const auto noise4 = upsample (noise, h);
    std::vector<double> shaped4 (noise4.size());
    const auto tapeCoefficient = sat::TapeLoss::coefficientFor (rate);
    std::vector<float> shaped (noise.size());

    std::string text;
    text += "// Generated by tools/sature-gaintable during the build. Do not edit: change the curves in\n";
    text += "// fancy-core/include/fancy/dsp/Saturation.h and rebuild.\n\n";
    text += "#pragma once\n\nnamespace fancy::sature\n{\n\n";
    text += "// Auto gain in dB, by [Type][Drive in dB][(Character + 100) / 10].\n";
    text += "inline constexpr float autoGainDb[" + std::to_string ((int) sat::numTypes) + "][" + std::to_string (sat::tableDrives) + "]["
          + std::to_string (sat::tableCharacters) + "] = {\n";

    for (int type = 0; type < sat::numTypes; ++type)
    {
        text += "    {\n";

        for (int drive = 0; drive < sat::tableDrives; ++drive)
        {
            text += "        { ";
            const auto driveGain = std::pow (10.0, (double) drive / 20.0);
            const auto tapeAmount = sat::TapeLoss::amountFor ((double) drive, type == sat::tape ? 1.0 : 0.0);

            for (int step = 0; step < sat::tableCharacters; ++step)
            {
                const auto curve = sat::makeCurve (type, (double) (step - 10) / 10.0);
                const auto dc = curve.shape (curve.bias);
                sat::TapeLoss loss;

                if (type >= sat::diode)
                {
                    // At 4x, then filtered and decimated (neither has Tape's loss).
                    for (size_t j = 0; j < noise4.size(); ++j)
                        shaped4[j] = curve.shape (driveGain * noise4[j] + curve.bias) - dc;

                    for (size_t i = 0; i < noise.size(); ++i)
                    {
                        auto sum = 0.0;
                        const auto j = i * factor;

                        for (int k = 0; k < taps && (int) j - k >= 0; ++k)
                            sum += h[(size_t) k] * shaped4[j - (size_t) k];

                        shaped[i] = (float) sum;
                    }
                }
                else
                {
                    // The bare curve, without ADAA: at 48 kHz its two-sample average would take about
                    // 1 dB off pink noise's top end, which the plugin's subtraction never hears.
                    for (size_t i = 0; i < noise.size(); ++i)
                    {
                        const auto y = curve.shape (driveGain * (double) noise[i] + curve.bias) - dc;
                        shaped[i] = (float) loss.process (y, tapeCoefficient, tapeAmount);
                    }
                }

                text += number (inputLufs - loudness (shaped));
                text += step + 1 < sat::tableCharacters ? ", " : " ";
            }

            text += drive + 1 < sat::tableDrives ? "},\n" : "}\n";
        }

        text += type + 1 < sat::numTypes ? "    },\n" : "    }\n";
    }

    text += "};\n\n// Tone's level change in dB, by Tone + 6.\ninline constexpr float toneGainDb[" + std::to_string (sat::tableTones) + "] = { ";

    for (int tone = 0; tone < sat::tableTones; ++tone)
    {
        sat::TiltCoefficients coefficients;
        coefficients.set ((double) (tone - 6), rate);
        sat::Tilt tilt;

        for (size_t i = 0; i < noise.size(); ++i)
            shaped[i] = (float) tilt.process (coefficients, (double) noise[i]);

        text += number (inputLufs - loudness (shaped));
        text += tone + 1 < sat::tableTones ? ", " : " ";
    }

    text += "};\n\n";

    // Phase 6 round 2: the emphasised tables, measured on worker threads. Task t < 4 * numTypes is
    // Response value t / numTypes for Type t % numTypes; the last five are Tape with its emphasis,
    // at Response 0 and then the four values.
    struct Task
    {
        int type;
        double response;
        bool tapeEmphasis;
        std::vector<float> rows;
    };

    std::vector<Task> tasks;

    for (int r = 0; r < sat::tableResponses; ++r)
        for (int type = 0; type < sat::numTypes; ++type)
            tasks.push_back ({ type, sat::tableResponseValues[r], false, {} });

    tasks.push_back ({ sat::tape, 0.0, true, {} });

    for (int r = 0; r < sat::tableResponses; ++r)
        tasks.push_back ({ sat::tape, sat::tableResponseValues[r], true, {} });

    std::atomic<size_t> next { 0 };
    std::vector<std::thread> workers;
    const auto numWorkers = std::max (1u, std::min (std::thread::hardware_concurrency(), (unsigned) tasks.size()));

    for (unsigned w = 0; w < numWorkers; ++w)
        workers.emplace_back ([&]
                              {
                                  for (auto t = next++; t < tasks.size(); t = next++)
                                      tasks[t].rows = measureRows (tasks[t].type, tasks[t].response, tasks[t].tapeEmphasis, noise, inputLufs, h);
                              });

    for (auto& worker : workers)
        worker.join();

    const auto drives = std::to_string (sat::tableDrives), characters = std::to_string (sat::tableCharacters);
    const auto responses = std::to_string (sat::tableResponses), types = std::to_string ((int) sat::numTypes);

    text += "// Phase 6, P6-SATURE-S1 (revision 1): Tape with its emphasis and no HF loss, by [Drive][Character].\n";
    text += "inline constexpr float tapeEmphasisGainDb[" + drives + "][" + characters + "] = {\n";
    appendRows (text, tasks[(size_t) (sat::tableResponses * sat::numTypes)].rows, "    ");
    text += "};\n\n";

    text += "// Phase 6, P6-SATURE-S2: by [Response -1, -0.5, +0.5, +1][Type][Drive][Character], Tape with its HF loss.\n";
    text += "inline constexpr float responseGainDb[" + responses + "][" + types + "][" + drives + "][" + characters + "] = {\n";

    for (int r = 0; r < sat::tableResponses; ++r)
    {
        text += "    {\n";

        for (int type = 0; type < sat::numTypes; ++type)
        {
            text += "        {\n";
            appendRows (text, tasks[(size_t) (r * sat::numTypes + type)].rows, "            ");
            text += type + 1 < sat::numTypes ? "        },\n" : "        }\n";
        }

        text += r + 1 < sat::tableResponses ? "    },\n" : "    }\n";
    }

    text += "};\n\n";

    text += "// Phase 6: Tape with its emphasis (revision 1), by [Response -1, -0.5, +0.5, +1][Drive][Character].\n";
    text += "inline constexpr float tapeEmphasisResponseGainDb[" + responses + "][" + drives + "][" + characters + "] = {\n";

    for (int r = 0; r < sat::tableResponses; ++r)
    {
        text += "    {\n";
        appendRows (text, tasks[(size_t) (sat::tableResponses * sat::numTypes + 1 + r)].rows, "        ");
        text += r + 1 < sat::tableResponses ? "    },\n" : "    }\n";
    }

    text += "};\n\n} // namespace fancy::sature\n";

    std::ofstream file (argv[1], std::ios::binary);
    file << text;

    if (! file.good())
    {
        std::fprintf (stderr, "sature-gaintable: couldn't write %s\n", argv[1]);
        return 1;
    }

    std::printf ("sature-gaintable: wrote %s (input %.2f LUFS)\n", argv[1], inputLufs);
    return 0;
}
