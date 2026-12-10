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

// A setting to compare: its plugin entry and, P6-BENCH-2, its parameter moves (a list, or void).
struct Setting
{
    juce::String name;
    PluginEntry entry;
    juce::var moves;
};

// The settings to compare: "preset" is the entry as written; other names add their params. A
// setting's "moves" key is its list of moves, not a parameter.
std::vector<Setting> settingsFor (const PluginEntry& entry, const juce::var& options)
{
    std::vector<Setting> result;
    const auto list = options["settings"];

    const auto withExtra = [&entry] (const juce::String& name, const juce::var& extra)
    {
        Setting setting { name, entry, extra["moves"] };
        auto* merged = new juce::DynamicObject();

        if (auto* base = entry.params.getDynamicObject())
            for (const auto& property : base->getProperties())
                merged->setProperty (property.name, property.value);

        if (auto* more = extra.getDynamicObject())
            for (const auto& property : more->getProperties())
                if (property.name.toString() != "moves")
                    merged->setProperty (property.name, property.value);

        setting.entry.params = juce::var (merged);
        return setting;
    };

    if (auto* object = list.getDynamicObject())
    {
        for (const auto& property : object->getProperties())
            result.push_back (withExtra (property.name.toString(), property.value));
    }
    else if (auto* array = list.getArray())
    {
        for (const auto& name : *array)
            result.push_back (name.toString() == "preset" ? Setting { "preset", entry, {} }
                                                          : withExtra (name.toString(), options["params"][juce::Identifier (name.toString())]));
    }

    if (result.empty())
        result.push_back ({ "preset", entry, {} });

    return result;
}

// P6-BENCH-2: one parameter move, resolved on an instance.
struct Move
{
    juce::AudioProcessorParameter* parameter = nullptr;
    float from = 0.0f, to = 0.0f;
    bool glide = false;
    double period = 2.0, start = 1.0;
};

constexpr double defaultJumpPeriod = 2.0, defaultGlidePeriod = 4.0, defaultMoveStart = 1.0;

std::vector<Move> resolveMoves (juce::AudioProcessor& plugin, const juce::var& moves)
{
    std::vector<Move> resolved;

    if (auto* list = moves.getArray())
    {
        for (const auto& spec : *list)
        {
            Move move;
            const auto name = spec["param"].toString();
            juce::String error;

            // The host's bypass isn't always in the plugin's own list.
            if (name.trim().equalsIgnoreCase ("Bypass"))
                move.parameter = plugin.getBypassParameter();

            if (move.parameter == nullptr)
                move.parameter = findParameter (plugin, name, error);

            if (move.parameter == nullptr)
                throw std::runtime_error (("move: " + error).toStdString());

            ParamSetting from, to;

            for (auto [setting, text] : { std::pair<ParamSetting*, juce::String> { &from, spec["from"].toString() },
                                          std::pair<ParamSetting*, juce::String> { &to, spec["to"].toString() } })
            {
                const auto result = resolveValue (*move.parameter, text, *setting);

                if (result.failed())
                    throw std::runtime_error (("move of " + name + ": " + result.getErrorMessage()).toStdString());
            }

            move.from = from.normalised;
            move.to = to.normalised;
            move.glide = spec["kind"].toString() == "glide";
            move.period = spec.hasProperty ("period") ? (double) spec["period"] : (move.glide ? defaultGlidePeriod : defaultJumpPeriod);
            move.start = spec.hasProperty ("start") ? (double) spec["start"] : defaultMoveStart;
            resolved.push_back (move);
        }
    }

    return resolved;
}

// A move's normalised value at `seconds` into the clip: `from` until its start; then a jump
// alternates to, from, to... every period, and a glide goes to `to` and back, a period each way.
float moveValue (const Move& move, double seconds)
{
    if (seconds < move.start)
        return move.from;

    const auto periods = (seconds - move.start) / move.period;

    if (! move.glide)
        return (juce::int64) std::floor (periods) % 2 == 0 ? move.to : move.from;

    const auto phase = std::fmod (periods, 2.0);
    const auto along = phase < 1.0 ? phase : 2.0 - phase;
    return move.from + (float) along * (move.to - move.from);
}

juce::String describeMoves (const juce::var& moves)
{
    juce::StringArray parts;

    if (auto* list = moves.getArray())
    {
        for (const auto& spec : *list)
        {
            const auto glide = spec["kind"].toString() == "glide";
            const auto period = spec.hasProperty ("period") ? (double) spec["period"] : (glide ? defaultGlidePeriod : defaultJumpPeriod);
            const auto start = spec.hasProperty ("start") ? (double) spec["start"] : defaultMoveStart;
            parts.add (spec["param"].toString() + (glide ? " glides " : " jumps ") + spec["from"].toString() + " to " + spec["to"].toString()
                       + (glide ? " and back, " : " and back every ") + juce::String (period, 2) + " s" + (glide ? " each way" : "")
                       + ", from " + juce::String (start, 2) + " s");
        }
    }

    return parts.joinIntoString ("; ");
}

juce::String fixed (double value, int places = 1)
{
    return value <= floorDb + 1.0 ? juce::String ("-inf") : juce::String (value, places);
}
} // namespace

juce::AudioBuffer<float> renderEngine (const TestSpec& spec, const PluginEntry& setting, const juce::AudioBuffer<float>& clip, double rate,
                                       bool oldEngine, int& latency, int& revision, const juce::var& moves, int* endLatency,
                                       int oldRevision)
{
    Rig rig (rate, spec.tempo, false);
    auto result = rig.open (juce::File (expandPath (setting.path)), setting.name, renderBlock);
    std::vector<ParamSetting> settings;

    if (result.wasOk())
        result = rig.apply (setting, settings);

    if (result.wasOk() && oldEngine)
        result = loadAsRevision (rig.plugin(), oldRevision);

    if (result.failed())
        throw std::runtime_error (result.getErrorMessage().toStdString());

    revision = hostedDspRevision (rig.plugin());

    if (revision < 0)
        throw std::runtime_error ("not a Soul plugin: its state has no DSP revision");

    // P6-BENCH-2: each moving parameter starts at its "from", so both engines settle there.
    const auto resolved = resolveMoves (rig.plugin(), moves);

    for (const auto& move : resolved)
        move.parameter->setValue (move.from);

    rig.prepare();
    rig.settle (spec.settle);
    latency = rig.latency();

    // The clip, then the latency's worth of silence, so the aligned output is the whole clip.
    const auto length = clip.getNumSamples();
    juce::AudioBuffer<float> input (2, length + latency);
    input.clear();

    for (int ch = 0; ch < 2; ++ch)
        input.copyFrom (ch, 0, clip, std::min (ch, clip.getNumChannels() - 1), 0, length);

    // The moves, at the start of each block as a host's automation arrives (P6-BENCH-2).
    std::vector<float> current;

    for (const auto& move : resolved)
        current.push_back (move.from);

    const auto output = rig.renderStereo (input, renderBlock, [&] (int position)
    {
        for (size_t m = 0; m < resolved.size(); ++m)
        {
            const auto value = moveValue (resolved[m], (double) position / rate);

            if (value != current[m])
            {
                resolved[m].parameter->setValue (value);
                current[m] = value;
            }
        }
    });

    if (endLatency != nullptr)
        *endLatency = rig.latency();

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

    // "old": the revision to compare the newest against, 0 (a project saved before Phase 6) unless
    // given; 1 compares a step 4 revision 2 with what v1.7.5 saves, for example.
    const auto oldRevision = options.hasProperty ("old") ? (int) options["old"] : 0;
    const auto outputOption = options["output"].toString();
    const auto output = outputOption.isNotEmpty() ? juce::File (expandPath (outputOption))
                                                  : clipsFolder.getChildFile ("renders").getChildFile (juce::File::createLegalFileName (entry.label));
    output.createDirectory();

    juce::StringArray report;
    report.add ("# " + spec.name + ": " + entry.label + ", old engine against new");
    report.add ({});
    report.add ("The old engine is revision " + juce::String (oldRevision)
                + (oldRevision == 0 ? ", as a project saved before Phase 6 runs it" : ", as a project saved when it was the newest runs it")
                + "; the new one is what a fresh instance runs. "
                "The difference is new minus old, each aligned for its own reported latency. Step 1 of the decision rule "
                "(docs/phase6.md, section 5): inaudible if the difference is at least 60 dB under the signal in every 400 ms window, "
                "and under -90 dBFS wherever the signal is under -70 dBFS.");

    for (const auto& problem : problems)
        report.add ("- Skipped: " + problem);

    juce::Array<juce::var> rows;
    auto allInaudible = true;

    for (const auto& [settingName, setting, moves] : settingsFor (entry, options))
    {
        report.add ({});
        report.add ("## Setting: " + settingName);

        if (moves.isArray() && ! moves.getArray()->isEmpty())
        {
            report.add ({});
            report.add ("Moves, the same on both engines, at the start of each 512-sample block: " + describeMoves (moves) + ".");
        }

        for (const auto& clip : clips)
        {
            log ("revisions: " + settingName + ", " + clip.name);

            int latencyOld = 0, latencyNew = 0, revisionOld = -1, revisionNew = -1, endOld = 0, endNew = 0;
            const auto oldAudio = renderEngine (spec, setting, clip.audio, clip.rate, true, latencyOld, revisionOld, moves, &endOld, oldRevision);
            const auto newAudio = renderEngine (spec, setting, clip.audio, clip.rate, false, latencyNew, revisionNew, moves, &endNew);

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

            if (endOld != latencyOld || endNew != latencyNew)
                report.add ("- The moves changed the latency: old " + juce::String (latencyOld) + " to " + juce::String (endOld) + ", new "
                            + juce::String (latencyNew) + " to " + juce::String (endNew)
                            + " samples. The files are aligned for the starting latency, so the moves shift both renders alike.");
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
