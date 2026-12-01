// Phase 6, P6-BENCH-1 (docs/phase6.md, section 5): FancyBench's A/B of a Soul plugin's old and new
// engines on the user's clips. For each setting and clip it writes old.wav, new.wav,
// difference.wav and new-matched.wav (32-bit float, at the clip's rate, aligned for each engine's
// reported latency) and a section of report.md with the levels, the difference against the
// signal, where the difference sits, and the decision rule's step 1 verdict.

#include "Host.h"
#include "Revision.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace bench
{

namespace
{
constexpr int renderBlock = 512;
constexpr double windowSeconds = 0.4, quietSignalDb = -70.0;
constexpr double inaudibleBelowSignalDb = -60.0, inaudibleQuietDb = -90.0;

double rmsDb (const juce::AudioBuffer<float>& audio, int start, int length)
{
    auto sum = 0.0;
    auto count = 0;

    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        const auto* x = audio.getReadPointer (ch);

        for (int i = start; i < start + length; ++i)
            sum += (double) x[i] * (double) x[i];

        count += length;
    }

    return count > 0 ? powerToDb (sum / count) : floorDb;
}

// The level of `audio` in each octave band, 31.5 Hz to 16 kHz: an RBJ band-pass (0 dB peak, one
// octave wide) over the channels' sum, RMS in dBFS.
std::vector<std::pair<double, double>> octaveLevels (const juce::AudioBuffer<float>& audio, double rate)
{
    std::vector<std::pair<double, double>> levels;

    for (auto centre = 31.25; centre <= 16000.0 * 1.01 && centre < 0.45 * rate; centre *= 2.0)
    {
        const auto w = 2.0 * juce::MathConstants<double>::pi * centre / rate;
        const auto alpha = std::sin (w) * std::sinh (std::log (2.0) / 2.0 * 1.0 * w / std::sin (w));
        const auto a0 = 1.0 + alpha;
        const auto b0 = alpha / a0, b2 = -alpha / a0, a1 = -2.0 * std::cos (w) / a0, a2 = (1.0 - alpha) / a0;

        auto z1 = 0.0, z2 = 0.0, sum = 0.0;
        const auto n = audio.getNumSamples();

        for (int i = 0; i < n; ++i)
        {
            auto x = 0.0;

            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
                x += (double) audio.getSample (ch, i);

            x /= (double) audio.getNumChannels();
            const auto y = b0 * x + z1;
            z1 = -a1 * y + z2;
            z2 = b2 * x - a2 * y;
            sum += y * y;
        }

        levels.emplace_back (centre, powerToDb (sum / std::max (1, n)));
    }

    return levels;
}

juce::Result writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double rate)
{
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);

    juce::WavAudioFormat wav;
    const auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}
                                                         .withSampleRate (rate)
                                                         .withNumChannels (audio.getNumChannels())
                                                         .withBitsPerSample (32)
                                                         .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));

    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()))
        return juce::Result::fail ("can't write " + file.getFullPathName());

    return juce::Result::ok();
}

struct Clip
{
    juce::String name;
    juce::AudioBuffer<float> audio;
    double rate = 48000.0;
};

std::vector<Clip> readClips (const juce::File& folder, juce::StringArray& problems)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    std::vector<Clip> clips;
    auto files = folder.findChildFiles (juce::File::findFiles, false, "*.wav;*.aif;*.aiff");
    files.sort();

    for (const auto& file : files)
    {
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

        if (reader == nullptr)
        {
            problems.add (file.getFileName() + ": not a WAV or AIFF FancyBench can read");
            continue;
        }

        const auto seconds = (double) reader->lengthInSamples / reader->sampleRate;

        if (reader->numChannels < 1 || reader->numChannels > 2 || seconds < 1.0 || seconds > 120.0)
        {
            problems.add (file.getFileName() + ": needs to be mono or stereo, 1 to 120 s (5 to 60 s is best)");
            continue;
        }

        Clip clip;
        clip.name = file.getFileNameWithoutExtension();
        clip.rate = reader->sampleRate;
        clip.audio.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&clip.audio, 0, (int) reader->lengthInSamples, 0, true, true);
        clips.push_back (std::move (clip));
    }

    return clips;
}

// The settings to compare: "preset" is the entry as written; other names add their params.
std::vector<std::pair<juce::String, PluginEntry>> settingsFor (const PluginEntry& entry, const juce::var& options)
{
    std::vector<std::pair<juce::String, PluginEntry>> result;
    const auto list = options["settings"];

    const auto withExtra = [&entry] (const juce::var& extra)
    {
        auto setting = entry;
        auto* merged = new juce::DynamicObject();

        if (auto* base = entry.params.getDynamicObject())
            for (const auto& property : base->getProperties())
                merged->setProperty (property.name, property.value);

        if (auto* more = extra.getDynamicObject())
            for (const auto& property : more->getProperties())
                merged->setProperty (property.name, property.value);

        setting.params = juce::var (merged);
        return setting;
    };

    if (auto* object = list.getDynamicObject())
    {
        for (const auto& property : object->getProperties())
            result.emplace_back (property.name.toString(), withExtra (property.value));
    }
    else if (auto* array = list.getArray())
    {
        for (const auto& name : *array)
            result.emplace_back (name.toString(), name.toString() == "preset" ? entry : withExtra (options["params"][juce::Identifier (name.toString())]));
    }

    if (result.empty())
        result.emplace_back ("preset", entry);

    return result;
}

juce::String fixed (double value, int places = 1)
{
    return value <= floorDb + 1.0 ? juce::String ("-inf") : juce::String (value, places);
}
} // namespace

juce::AudioBuffer<float> renderEngine (const TestSpec& spec, const PluginEntry& setting, const juce::AudioBuffer<float>& clip, double rate,
                                       bool oldEngine, int& latency, int& revision)
{
    Rig rig (rate, spec.tempo, false);
    auto result = rig.open (juce::File (expandPath (setting.path)), setting.name, renderBlock);
    std::vector<ParamSetting> settings;

    if (result.wasOk())
        result = rig.apply (setting, settings);

    if (result.wasOk() && oldEngine)
        result = loadAsRevisionZero (rig.plugin());

    if (result.failed())
        throw std::runtime_error (result.getErrorMessage().toStdString());

    revision = hostedDspRevision (rig.plugin());

    if (revision < 0)
        throw std::runtime_error ("not a Soul plugin: its state has no DSP revision");

    rig.prepare();
    rig.settle (spec.settle);
    latency = rig.latency();

    // The clip, then the latency's worth of silence, so the aligned output is the whole clip.
    const auto length = clip.getNumSamples();
    juce::AudioBuffer<float> input (2, length + latency);
    input.clear();

    for (int ch = 0; ch < 2; ++ch)
        input.copyFrom (ch, 0, clip, std::min (ch, clip.getNumChannels() - 1), 0, length);

    const auto output = rig.renderStereo (input, renderBlock);
    juce::AudioBuffer<float> aligned (clip.getNumChannels(), length);

    for (int ch = 0; ch < aligned.getNumChannels(); ++ch)
        aligned.copyFrom (ch, 0, output, ch, latency, length);

    return aligned;
}

juce::var revisionsTest (const TestSpec& spec, const PluginEntry& entry, const Log& log)
{
    const auto options = spec.options ("revisions");
    const juce::File clipsFolder (expandPath (options["clips"].toString()));

    if (! clipsFolder.isDirectory())
        throw std::runtime_error (("no clips folder at " + clipsFolder.getFullPathName()).toStdString());

    juce::StringArray problems;
    const auto clips = readClips (clipsFolder, problems);

    if (clips.empty())
        throw std::runtime_error (("no usable clips in " + clipsFolder.getFullPathName() + (problems.isEmpty() ? juce::String() : ": " + problems.joinIntoString ("; "))).toStdString());

    const auto outputOption = options["output"].toString();
    const auto output = outputOption.isNotEmpty() ? juce::File (expandPath (outputOption))
                                                  : clipsFolder.getChildFile ("renders").getChildFile (juce::File::createLegalFileName (entry.label));
    output.createDirectory();

    juce::StringArray report;
    report.add ("# " + spec.name + ": " + entry.label + ", old engine against new");
    report.add ({});
    report.add ("The old engine is revision 0, as a project saved before Phase 6 runs it; the new one is what a fresh instance runs. "
                "The difference is new minus old, each aligned for its own reported latency. Step 1 of the decision rule "
                "(docs/phase6.md, section 5): inaudible if the difference is at least 60 dB under the signal in every 400 ms window, "
                "and under -90 dBFS wherever the signal is under -70 dBFS.");

    for (const auto& problem : problems)
        report.add ("- Skipped: " + problem);

    juce::Array<juce::var> rows;
    auto allInaudible = true;

    for (const auto& [settingName, setting] : settingsFor (entry, options))
    {
        report.add ({});
        report.add ("## Setting: " + settingName);

        for (const auto& clip : clips)
        {
            log ("revisions: " + settingName + ", " + clip.name);

            int latencyOld = 0, latencyNew = 0, revisionOld = -1, revisionNew = -1;
            const auto oldAudio = renderEngine (spec, setting, clip.audio, clip.rate, true, latencyOld, revisionOld);
            const auto newAudio = renderEngine (spec, setting, clip.audio, clip.rate, false, latencyNew, revisionNew);

            const auto length = clip.audio.getNumSamples();
            juce::AudioBuffer<float> difference (oldAudio.getNumChannels(), length);

            for (int ch = 0; ch < difference.getNumChannels(); ++ch)
                for (int i = 0; i < length; ++i)
                    difference.setSample (ch, i, newAudio.getSample (ch, i) - oldAudio.getSample (ch, i));

            const auto oldDb = rmsDb (oldAudio, 0, length), newDb = rmsDb (newAudio, 0, length), differenceDb = rmsDb (difference, 0, length);
            const auto matchGainDb = oldDb - newDb;

            juce::AudioBuffer<float> matched (newAudio);

            if (std::isfinite (matchGainDb) && newDb > floorDb + 1.0)
                matched.applyGain ((float) std::pow (10.0, matchGainDb / 20.0));

            // The 400 ms windows, half overlapping.
            const auto window = std::max (1, (int) (windowSeconds * clip.rate));
            auto worstRelative = floorDb, worstQuiet = floorDb;
            auto inaudible = true;

            for (int start = 0; start + window <= length; start += window / 2)
            {
                const auto signal = rmsDb (oldAudio, start, window);
                const auto changed = rmsDb (difference, start, window);

                if (signal > quietSignalDb)
                {
                    worstRelative = std::max (worstRelative, changed - signal);
                    inaudible = inaudible && changed - signal <= inaudibleBelowSignalDb;
                }
                else
                {
                    worstQuiet = std::max (worstQuiet, changed);
                    inaudible = inaudible && changed <= inaudibleQuietDb;
                }
            }

            allInaudible = allInaudible && inaudible;

            const auto folder = output.getChildFile (juce::File::createLegalFileName (settingName)).getChildFile (juce::File::createLegalFileName (clip.name));
            folder.createDirectory();

            const std::pair<const char*, const juce::AudioBuffer<float>*> files[] { { "old.wav", &oldAudio }, { "new.wav", &newAudio },
                                                                                   { "difference.wav", &difference }, { "new-matched.wav", &matched } };

            for (const auto& [name, audio] : files)
            {
                const auto written = writeWav (folder.getChildFile (name), *audio, clip.rate);

                if (written.failed())
                    throw std::runtime_error (written.getErrorMessage().toStdString());
            }

            report.add ({});
            report.add ("### " + clip.name + " (" + juce::String (clip.audio.getNumChannels()) + " ch, " + juce::String (clip.rate, 0) + " Hz, "
                        + juce::String ((double) length / clip.rate, 1) + " s)");
            report.add ({});
            report.add ("- Revisions: old " + juce::String (revisionOld) + ", new " + juce::String (revisionNew) + "; latency old "
                        + juce::String (latencyOld) + ", new " + juce::String (latencyNew) + " samples");
            report.add ("- Level (RMS): old " + fixed (oldDb, 2) + " dBFS, new " + fixed (newDb, 2) + " dBFS; new-matched.wav is new "
                        + (std::isfinite (matchGainDb) ? juce::String (matchGainDb, 3) : juce::String ("0")) + " dB");
            report.add ("- Difference (RMS over the clip): " + fixed (differenceDb) + " dBFS, " + fixed (differenceDb - oldDb) + " dB against the signal");
            report.add ("- Worst 400 ms window: " + fixed (worstRelative) + " dB against the signal; where the signal is under -70 dBFS, at most "
                        + fixed (worstQuiet) + " dBFS");

            juce::StringArray bands;

            for (const auto& [hz, db] : octaveLevels (difference, clip.rate))
                bands.add ((hz < 1000.0 ? juce::String (hz, 0) + " Hz" : juce::String (hz / 1000.0, 0) + " kHz") + " " + fixed (db));

            report.add ("- Difference per octave (dBFS RMS): " + bands.joinIntoString (", "));
            report.add ("- Step 1: " + juce::String (inaudible ? "**inaudible**: the measured improvement ships." : "**may be heard**: listen to difference.wav, then ABX old.wav against new-matched.wav (steps 2 and 3)."));

            auto row = new juce::DynamicObject();
            row->setProperty ("setting", settingName);
            row->setProperty ("clip", clip.name);
            row->setProperty ("revisionOld", revisionOld);
            row->setProperty ("revisionNew", revisionNew);
            row->setProperty ("differenceDb", std::isfinite (differenceDb - oldDb) ? differenceDb - oldDb : floorDb);
            row->setProperty ("worstWindowDb", worstRelative);
            row->setProperty ("inaudible", inaudible);
            rows.add (juce::var (row));
        }
    }

    output.getChildFile ("report.md").replaceWithText (report.joinIntoString ("\n") + "\n");

    auto result = new juce::DynamicObject();
    result->setProperty ("folder", output.getFullPathName());
    result->setProperty ("clips", rows);
    result->setProperty ("inaudible", allInaudible);
    return juce::var (result);
}

} // namespace bench
