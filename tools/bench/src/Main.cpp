// FancyBench: measures any VST3 the same way, so ours can be compared with the plugins the user
// owns or trials (Phase 3 item Q1, docs/phase3-Q1.md; how-to in docs/bench.md).
//
//   FancyBench params <plugin.vst3>
//   FancyBench run <test.json> [--out <folder>] [--quick]
//   FancyBench smoke <dist> <measurements.txt> <out> <examples>     (CI)
//
// Each plugin is measured in a child process (FancyBench --one ...), so one that crashes or hangs
// can't lose the rest of the session.

#include "Analysis.h"
#include "Host.h"
#include "Platform.h"
#include "Report.h"
#include "TestFile.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>

namespace
{

using namespace bench;

constexpr int hangSeconds = 120;

void print (const juce::String& line)
{
    std::cout << line.toStdString() << std::endl;
}

juce::String slug (const juce::String& text)
{
    juce::String result;
    const auto lower = text.toLowerCase();

    for (int i = 0; i < lower.length(); ++i)
        result << (juce::CharacterFunctions::isLetterOrDigit (lower[i]) ? juce::String::charToString (lower[i]) : juce::String ("-"));

    while (result.contains ("--"))
        result = result.replace ("--", "-");

    return result.trimCharactersAtStart ("-").trimCharactersAtEnd ("-").substring (0, 60);
}

juce::File argumentFile (const juce::String& path)
{
    return juce::File::getCurrentWorkingDirectory().getChildFile (expandPath (path));
}

juce::File fancyCompBundle()
{
    return juce::File (expandPath ("%FANCY_VST3%\\Soul Comp.vst3"));
}

juce::var resultObject (const juce::String& label, const juce::String& path, const juce::String& status, const juce::String& reason)
{
    auto* object = new juce::DynamicObject();
    object->setProperty ("label", label);
    object->setProperty ("path", path);
    object->setProperty ("status", status);
    object->setProperty ("reason", reason);
    return juce::var (object);
}

int usage()
{
    print ("FancyBench: measures VST3 plugins the same way, for head-to-head comparisons.\n\n"
           "  FancyBench params <plugin.vst3>                List a plugin's parameters, for a test file\n"
           "  FancyBench run <test.json> [--out <folder>]    Run a test file and write a report\n\n"
           "Example test files are beside FancyBench.exe, in examples\\. The how-to is docs/bench.md.");
    return 2;
}

// FancyBench params ------------------------------------------------------------------------

int listParams (const juce::String& path)
{
    Rig rig (48000.0, 120.0, false);
    const auto opened = rig.open (argumentFile (path), {}, 512);

    if (opened.failed())
    {
        print ("error: " + opened.getErrorMessage());
        return 2;
    }

    auto& plugin = rig.plugin();
    const auto description = plugin.getPluginDescription();
    print (description.name + " " + description.version + " by " + description.manufacturerName + ": "
           + juce::String (plugin.getParameters().size()) + " parameters\n");
    print ("Use the name in quotes, or #index, in a test file's \"params\". Values are text in the plugin's own units.\n");

    for (auto* parameter : plugin.getParameters())
    {
        const auto label = parameter->getLabel().trim();
        print (juce::String ("#") + juce::String (parameter->getParameterIndex()).paddedLeft (' ', 4) + "  "
               + parameter->getName (512).trim().quoted().paddedRight (' ', 40) + "  " + parameter->getText (parameter->getValue(), 64).trim()
               + (label.isNotEmpty() ? "   [" + label + "]" : juce::String()));
    }

    return 0;
}

// FancyBench --one (the child process) ---------------------------------------------------------

int measureOne (const juce::StringArray& args)
{
    // --one <test.json> <index|reference> <result.json> <log.txt> <quick|full>
    if (args.size() < 6)
        return 2;

    bench::platform::suppressCrashDialogs();
    const bench::platform::ScopedTimerResolution timerResolution;

    const juce::File testFile (args[1]), resultFile (args[3]), logFile (args[4]);
    RunOptions options;
    options.quick = args[5] == "quick";

    const Log log = [logFile] (const juce::String& line)
    {
        juce::FileOutputStream out (logFile);

        if (out.openedOk())
        {
            out << line << "\n";
            out.flush();
        }
    };

    TestSpec spec;
    const auto loaded = loadTestFile (testFile, spec);
    juce::var result;

    if (loaded.failed())
        result = resultObject ("?", {}, "failed", loaded.getErrorMessage());
    else if (args[2] == "reference")
        result = measureReference (spec, fancyCompBundle(), options, log);
    else if (juce::isPositiveAndBelow (args[2].getIntValue(), (int) spec.plugins.size()))
        result = measurePlugin (spec, spec.plugins[(size_t) args[2].getIntValue()], options, log);
    else
        result = resultObject ("?", {}, "failed", "no plugin " + args[2]);

    resultFile.replaceWithText (juce::JSON::toString (result));
    log ("done");
    return 0;
}

// FancyBench run --------------------------------------------------------------------------------

juce::var runChild (const juce::File& testFile, const juce::String& which, const juce::String& label, const juce::File& logs, bool quick)
{
    const auto tag = slug (label).isNotEmpty() ? slug (label) : which;
    const auto resultFile = logs.getChildFile (tag + ".json");
    const auto logFile = logs.getChildFile (tag + ".log");
    resultFile.deleteFile();
    logFile.replaceWithText ({});

    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    juce::ChildProcess child;

    if (! child.start (juce::StringArray { exe.getFullPathName(), "--one", testFile.getFullPathName(), which, resultFile.getFullPathName(),
                                           logFile.getFullPathName(), quick ? "quick" : "full" },
                       0))
        return resultObject (label, {}, "failed", "couldn't start a measuring process");

    juce::int64 offset = 0;
    juce::String pending;
    auto lastActivity = juce::Time::getMillisecondCounter();
    auto hung = false;

    const auto readLog = [&]
    {
        const auto size = logFile.getSize();

        if (size <= offset)
            return false;

        juce::FileInputStream in (logFile);

        if (! in.openedOk())
            return false;

        in.setPosition (offset);
        juce::MemoryBlock data;
        in.readIntoMemoryBlock (data);
        offset += (juce::int64) data.getSize();
        pending << data.toString();

        while (pending.containsChar ('\n'))
        {
            const auto end = pending.indexOfChar ('\n');
            print ("  " + label + ": " + pending.substring (0, end).trimEnd());
            pending = pending.substring (end + 1);
        }

        return true;
    };

    while (child.isRunning())
    {
        juce::Thread::sleep (200);

        if (readLog())
            lastActivity = juce::Time::getMillisecondCounter();
        else if (juce::Time::getMillisecondCounter() - lastActivity > (juce::uint32) hangSeconds * 1000u)
        {
            child.kill();
            hung = true;
            break;
        }
    }

    readLog();

    if (hung)
        return resultObject (label, {}, "failed", "stopped responding for " + juce::String (hangSeconds) + " s; see logs/" + logFile.getFileName());

    juce::var result;

    if (resultFile.existsAsFile() && juce::JSON::parse (resultFile.loadFileAsString(), result).wasOk() && result.isObject())
        return result;

    return resultObject (label, {}, "failed", "the measuring process crashed (exit code " + juce::String ((int) child.getExitCode())
                                                  + "); see logs/" + logFile.getFileName());
}

int runFile (const juce::File& testFile, juce::File folder, bool quick, std::vector<juce::var>* resultsOut = nullptr)
{
    TestSpec spec;
    const auto loaded = loadTestFile (testFile, spec);

    if (loaded.failed())
    {
        print ("error in " + testFile.getFileName() + ": " + loaded.getErrorMessage());
        return 2;
    }

    if (folder == juce::File())
        folder = juce::File::getCurrentWorkingDirectory().getChildFile ("bench-results")
                     .getChildFile (juce::Time::getCurrentTime().formatted ("%Y-%m-%d-%H%M%S") + "-" + slug (spec.name));

    const auto logs = folder.getChildFile ("logs");
    logs.createDirectory();

    print ("FancyBench: " + spec.name + ", " + juce::String ((int) spec.plugins.size()) + " plugins, into " + folder.getFullPathName());

    juce::var reference;

    if (spec.has ("cpu"))
    {
        if (fancyCompBundle().exists())
        {
            print ("Soul Comp at its defaults, as the CPU reference");
            reference = runChild (testFile, "reference", "Soul Comp reference", logs, quick);
        }
        else
        {
            print ("note: Soul Comp isn't installed at " + fancyCompBundle().getFullPathName() + ", so CPU figures have no reference ratio");
        }
    }

    std::vector<juce::var> results;
    auto failures = 0;

    for (size_t i = 0; i < spec.plugins.size(); ++i)
    {
        const auto& entry = spec.plugins[i];
        const juce::File bundle (expandPath (entry.path));

        if (! bundle.exists())
        {
            print (entry.label + ": skipped, not installed at " + bundle.getFullPathName());
            results.push_back (resultObject (entry.label, bundle.getFullPathName(), "skipped",
                                             "not installed at " + bundle.getFullPathName() + (entry.todo.isNotEmpty() ? " (" + entry.todo + ")" : juce::String())));
            continue;
        }

        print (entry.label + ": measuring");
        auto result = runChild (testFile, juce::String ((int) i), entry.label, logs, quick);
        const auto status = result["status"].toString();

        if (status == "failed")
            ++failures;

        print (entry.label + ": " + (status == "ok" ? juce::String ("done") : status + ", " + result["reason"].toString()));
        results.push_back (result);
    }

    writeReport (folder, spec, results, reference, thisMachine());
    print ("Report: " + folder.getChildFile ("report.md").getFullPathName());

    if (resultsOut != nullptr)
        *resultsOut = results;

    return failures == 0 ? 0 : 1;
}

// FancyBench smoke (CI) ---------------------------------------------------------------------------

struct Smoke
{
    int failures = 0;
    juce::StringArray lines;

    void report (const juce::String& check, bool passed, const juce::String& detail)
    {
        const auto line = juce::String (passed ? "PASS  " : "FAIL  ") + check + (detail.isNotEmpty() ? " (" + detail + ")" : juce::String());
        print (line);
        lines.add (line);

        if (! passed)
            ++failures;
    }
};

PluginEntry entryFor (const juce::File& bundle, std::initializer_list<std::pair<const char*, const char*>> params = {})
{
    PluginEntry entry;
    entry.label = bundle.getFileNameWithoutExtension();
    entry.path = bundle.getFullPathName();

    auto* object = new juce::DynamicObject();

    for (const auto& [name, value] : params)
        object->setProperty (name, value);

    entry.params = juce::var (object);
    return entry;
}

std::unique_ptr<Rig> smokeRig (const PluginEntry& entry, bool realtime, juce::String& error)
{
    auto rig = std::make_unique<Rig> (48000.0, 120.0, realtime);
    std::vector<ParamSetting> settings;
    auto result = rig->open (juce::File (entry.path), {}, 512);

    if (result.wasOk())
        result = rig->apply (entry, settings);

    if (result.failed())
    {
        error = result.getErrorMessage();
        return {};
    }

    rig->prepare();
    return rig;
}

int smoke (const juce::StringArray& args)
{
    // smoke <dist> <measurements.txt> <out> <examples>
    if (args.size() < 5)
        return usage();

    const bench::platform::ScopedTimerResolution timerResolution;

    const auto dist = argumentFile (args[1]);
    const auto measurements = argumentFile (args[2]);
    const auto out = argumentFile (args[3]);
    const auto examples = argumentFile (args[4]);
    out.createDirectory();

    // The examples' %FANCY_VST3% paths, and the CPU reference, point at the built bundles.
    bench::platform::setEnvironment ("FANCY_VST3", dist.getFullPathName());

    Smoke checks;
    const auto bundle = [&dist] (const char* name) { return dist.getChildFile (juce::String (name) + ".vst3"); };

    // 1. Every plugin's reported latency matches its measured delay.
    for (const auto& file : dist.findChildFiles (juce::File::findDirectories, false, "*.vst3"))
    {
        std::vector<PluginEntry> configurations { entryFor (file) };

        if (file.getFileNameWithoutExtension() == "Soul FIR")
            configurations.push_back (entryFor (file, { { "FFT size", "1024" } }));

        for (const auto& entry : configurations)
        {
            juce::String error;
            auto rig = smokeRig (entry, false, error);
            const auto name = entry.label + (entry.params.getDynamicObject()->getProperties().isEmpty() ? juce::String (" at defaults") : juce::String (" at FFT 1024"));

            if (rig == nullptr)
            {
                checks.report (name + ": latency", false, error);
                continue;
            }

            int reported = 0;
            const auto measured = measureLatency (*rig, 128, reported);
            const auto difference = measured - reported;
            checks.report (name + ": reported latency matches the measured delay", measured >= -64 && difference >= 0 && difference <= 3,
                          "reported " + juce::String (reported) + ", measured " + (measured < -64 ? juce::String ("no output") : juce::String (measured)));
        }
    }

    const auto text = measurements.loadFileAsString();
    const auto lines = juce::StringArray::fromLines (text);

    // 2. Soul EQ's bell, against its own design's response from the Catch2 measurements.
    {
        std::vector<std::pair<double, double>> reference;

        for (const auto& line : lines)
        {
            if (! line.startsWith ("bench eq-bell reference:"))
                continue;

            for (const auto& pair : juce::StringArray::fromTokens (line.fromFirstOccurrenceOf (":", false, false), " ", ""))
                if (pair.containsChar (':'))
                    reference.emplace_back (pair.upToFirstOccurrenceOf (":", false, false).getDoubleValue(),
                                            pair.fromFirstOccurrenceOf (":", false, false).getDoubleValue());
        }

        juce::String error;
        auto rig = smokeRig (entryFor (bundle ("Soul EQ"), { { "Band 2 Freq", "1000" }, { "Band 2 Gain", "6" }, { "Band 2 Q", "1" } }), false, error);

        if (reference.empty() || rig == nullptr)
        {
            checks.report ("Soul EQ bell: response against its design", false, reference.empty() ? "no reference in " + measurements.getFileName() : error);
        }
        else
        {
            const auto measured = measureResponse (*rig, 128, -20.0, 10.0);
            auto worst = 0.0, worstHz = 0.0;
            auto compared = 0;

            for (const auto& [hz, db] : reference)
            {
                for (const auto& point : measured)
                {
                    if (std::abs (point.hz / hz - 1.0) < 1.0e-3)
                    {
                        ++compared;

                        if (std::abs (point.db - db) > worst)
                        {
                            worst = std::abs (point.db - db);
                            worstHz = hz;
                        }
                    }
                }
            }

            checks.report ("Soul EQ bell, +6 dB at 1 kHz, Q 1: measured response within 0.1 dB of its design", compared > 200 && worst <= 0.1,
                          juce::String (compared) + " points, worst " + juce::String (worst, 4) + " dB at " + juce::String (worstHz, 1) + " Hz");
        }
    }

    // 3. Neutral settings null.
    for (const auto& entry : { entryFor (bundle ("Soul EQ")), entryFor (bundle ("Soul Comp"), { { "Wet", "=0" }, { "Dry", "0" } }) })
    {
        juce::String error;
        auto rig = smokeRig (entry, false, error);

        if (rig == nullptr)
        {
            checks.report (entry.label + ": null", false, error);
            continue;
        }

        const auto result = measureNull (*rig, 128, true);
        checks.report (entry.label + (entry.label == "Soul EQ" ? " at defaults" : " with Wet off and Dry at 0 dB") + ": nulls against its input",
                      result.rmsDbfs < -120.0, juce::String (result.rmsDbfs, 1) + " dBFS RMS");
    }

    // 4. CPU ratios to Soul Comp agree with the Catch2 measurements' ratios in the same run.
    {
        std::map<juce::String, double> testRatios;

        for (const auto& line : lines)
        {
            if (! line.startsWith ("workflow cpu: "))
                continue;

            auto name = line.fromFirstOccurrenceOf ("workflow cpu: ", false, false).upToFirstOccurrenceOf (" default", false, false).trim();

            const auto ratio = line.fromFirstOccurrenceOf ("% (", false, false).upToFirstOccurrenceOf (" x Comp", false, false).getDoubleValue();

            if (ratio > 0.0)
                testRatios[name] = ratio;
        }

        // The median of three timings: one timing flaked on Mac runners (docs/mac.md, runs
        // 43777506992 and 44850888836: Delay 0.66 to 0.74 x Comp against 0.39 to 0.42 x).
        const auto timeCpu = [&] (const PluginEntry& entry, juce::String& error) -> double
        {
            auto rig = smokeRig (entry, true, error);

            if (rig == nullptr)
                return 0.0;

            double means[3];

            for (auto& mean : means)
                mean = measureCpu (*rig, 128, 5.0, 5, false, true, {}).mean;

            std::sort (std::begin (means), std::end (means));
            return means[1];
        };

        juce::String error;
        const auto reference = timeCpu (entryFor (bundle ("Soul Comp")), error);

        for (const auto* name : { "Soul Comp", "Soul EQ", "Soul MultiComp", "Soul Delay" })
        {
            const auto mean = timeCpu (entryFor (bundle (name)), error);
            const auto found = testRatios.find (name);

            if (reference <= 0.0 || mean <= 0.0 || found == testRatios.end())
            {
                checks.report (juce::String (name) + ": CPU ratio to Soul Comp", false,
                              found == testRatios.end() ? "no Catch2 figure in " + measurements.getFileName() : error);
                continue;
            }

            const auto ratio = mean / reference;
            const auto agreement = ratio / found->second;
            checks.report (juce::String (name) + ": CPU ratio to Soul Comp within 50 % of the Catch2 figure", std::abs (agreement - 1.0) <= 0.5,
                          "bench " + juce::String (ratio, 2) + " x (" + juce::String (mean, 3) + " %), Catch2 " + juce::String (found->second, 2) + " x");
        }
    }

    // 6. Phase 6 (P6-BENCH-1): the old engine, by its state. Soul Gate's revision 1 holds its
    // level on a bass note (P6-GATE-2), so a 40 Hz tone swelling through Threshold sounds different
    // at revisions 0 and 1. P6-BENCH-3: Soul EQ loaded at its own newest revision (the test's
    // "old") renders as a fresh instance, to the bit (EQ has had a sound-changing revision since
    // round 2, so revision 0 no longer nulls).
    {
        constexpr double rate = 48000.0;
        juce::AudioBuffer<float> clip (2, (int) (3.0 * rate));

        for (int i = 0; i < clip.getNumSamples(); ++i)
        {
            const auto t = (double) i / rate;
            const auto level = std::pow (10.0, (-40.0 + 8.0 * std::sin (2.0 * juce::MathConstants<double>::pi * 0.7 * t)) / 20.0);
            const auto x = (float) (level * std::sin (2.0 * juce::MathConstants<double>::pi * 40.0 * t));
            clip.setSample (0, i, x);
            clip.setSample (1, i, 0.8f * x);
        }

        TestSpec spec;
        spec.sampleRate = rate;
        spec.settle = 0.5;

        for (const auto* name : { "Soul Gate", "Soul EQ" })
        {
            const auto differ = juce::String (name) == "Soul Gate";

            try
            {
                const auto entry = entryFor (bundle (name));
                int latencyOld = 0, latencyNew = 0, revisionOld = -1, revisionNew = -1;
                const auto newAudio = renderEngine (spec, entry, clip, rate, false, latencyNew, revisionNew);
                const auto oldAudio = renderEngine (spec, entry, clip, rate, true, latencyOld, revisionOld, {}, nullptr, differ ? 0 : revisionNew);

                auto peak = 0.0;

                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < clip.getNumSamples(); ++i)
                        peak = std::max (peak, std::abs ((double) newAudio.getSample (ch, i) - (double) oldAudio.getSample (ch, i)));

                const auto passed = differ ? revisionOld == 0 && revisionNew >= 1 && peak > 1.0e-4 : revisionOld == revisionNew && revisionNew >= 1 && peak == 0.0;
                checks.report (juce::String (name) + (differ ? ": A/B of revision 0 against the newest differs" : ": A/B of the newest revision, loaded, against a fresh instance nulls exactly"), passed,
                              "revisions " + juce::String (revisionOld) + " and " + juce::String (revisionNew) + ", largest difference "
                                  + juce::String (peak, 7));
            }
            catch (const std::exception& error)
            {
                checks.report (juce::String (name) + ": A/B of revision 0 against the newest", false, error.what());
            }
        }
    }

    // 7. Phase 6 (P6-BENCH-2): moves in the A/B. Soul Exciter at Harmonics 0 renders the same at
    // revisions 0 and 1, and differs once Harmonics jumps (P6-EXCITER-1 starts its top band from
    // rest), so the moves reach both renders; Soul EQ's Gain gliding nulls exactly, so both renders
    // get the same moves.
    {
        constexpr double rate = 48000.0;
        juce::AudioBuffer<float> clip (2, (int) (3.0 * rate));

        for (int i = 0; i < clip.getNumSamples(); ++i)
        {
            const auto t = (double) i / rate;
            const auto x = (float) (0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * 3000.0 * t)
                                    + 0.12 * std::sin (2.0 * juce::MathConstants<double>::pi * 200.0 * t));
            clip.setSample (0, i, x);
            clip.setSample (1, i, 0.8f * x);
        }

        TestSpec spec;
        spec.sampleRate = rate;
        spec.settle = 0.5;

        const auto movesOf = [] (const juce::String& json) { return juce::JSON::parse (json); };

        const auto largestDifference = [&] (const PluginEntry& entry, const juce::var& moves, int& revisionOld, int& revisionNew)
        {
            int latencyOld = 0, latencyNew = 0;
            const auto oldAudio = renderEngine (spec, entry, clip, rate, true, latencyOld, revisionOld, moves);
            const auto newAudio = renderEngine (spec, entry, clip, rate, false, latencyNew, revisionNew, moves);
            auto peak = 0.0;

            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < clip.getNumSamples(); ++i)
                    peak = std::max (peak, std::abs ((double) newAudio.getSample (ch, i) - (double) oldAudio.getSample (ch, i)));

            return peak;
        };

        try
        {
            const auto entry = entryFor (bundle ("Soul Exciter"));
            int revisionOld = -1, revisionNew = -1;
            const auto still = largestDifference (entry, {}, revisionOld, revisionNew);
            const auto moving = largestDifference (entry, movesOf (R"([ { "param": "Harmonics", "kind": "jump", "from": "0", "to": "60", "period": 0.5, "start": 0.5 } ])"),
                                                   revisionOld, revisionNew);
            checks.report ("Soul Exciter: A/B with Harmonics jumping differs, and still nulls", still == 0.0 && moving > 1.0e-5 && revisionNew >= 1,
                          "revisions " + juce::String (revisionOld) + " and " + juce::String (revisionNew) + ", largest difference still "
                              + juce::String (still, 7) + ", moving " + juce::String (moving, 7));
        }
        catch (const std::exception& error)
        {
            checks.report ("Soul Exciter: A/B with Harmonics jumping", false, error.what());
        }

        try
        {
            int revisionOld = -1, revisionNew = -1;
            const auto moving = largestDifference (entryFor (bundle ("Soul EQ")),
                                                   movesOf (R"([ { "param": "Gain", "kind": "glide", "from": "-6", "to": "6", "period": 1, "start": 0.5 } ])"),
                                                   revisionOld, revisionNew);
            checks.report ("Soul EQ: A/B with Gain gliding nulls exactly", moving == 0.0 && revisionOld == 0,
                          "revisions " + juce::String (revisionOld) + " and " + juce::String (revisionNew) + ", largest difference "
                              + juce::String (moving, 7));
        }
        catch (const std::exception& error)
        {
            checks.report ("Soul EQ: A/B with Gain gliding", false, error.what());
        }
    }

    // 5. The example files run against our plugins, with competitors skipped. Our plugin may be
    // skipped too when its entry has a "todo" the user does on their PC, such as reverb.json's Verb
    // preset exported from REAPER: the file still has to load, and every other entry has to run.
    for (const auto& file : examples.findChildFiles (juce::File::findFiles, false, "*.json"))
    {
        std::vector<juce::var> results;
        const auto code = runFile (file, out.getChildFile ("examples").getChildFile (file.getFileNameWithoutExtension()), true, &results);
        const auto oursStatus = results.empty() ? juce::String() : results.front()["status"].toString();
        const auto oursReason = results.empty() ? juce::String() : results.front()["reason"].toString();
        const auto oursOk = oursStatus == "ok" || (oursStatus == "skipped" && ! oursReason.startsWith ("not installed"));
        checks.report ("example " + file.getFileName() + " runs", code == 0 && oursOk,
                      results.empty() ? "no results" : results.front()["label"].toString() + ": " + results.front()["status"].toString() + " "
                                                        + results.front()["reason"].toString());
    }

    out.getChildFile ("smoke.txt").replaceWithText (checks.lines.joinIntoString ("\n") + "\n");
    print (checks.failures == 0 ? "All bench checks passed" : juce::String (checks.failures) + " bench checks failed");
    return checks.failures == 0 ? 0 : 1;
}

} // namespace

int main (int argc, char* argv[])
{
    bench::platform::prepareConsole();

    auto args = bench::platform::arguments (argc, argv);

    if (args.isEmpty())
        return usage();

    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    if (args[0] == "--one")
        return measureOne (args);

    if (args[0] == "params" && args.size() >= 2)
        return listParams (args[1]);

    if (args[0] == "run" && args.size() >= 2)
    {
        juce::File folder;
        auto quick = false;

        for (int i = 2; i < args.size(); ++i)
        {
            if (args[i] == "--out" && i + 1 < args.size())
                folder = argumentFile (args[++i]);
            else if (args[i] == "--quick")
                quick = true;
        }

        return runFile (argumentFile (args[1]), folder, quick);
    }

    if (args[0] == "smoke")
        return smoke (args);

    return usage();
}
