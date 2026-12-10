#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_data_structures/juce_data_structures.h>

#include <array>
#include <memory>
#include <optional>
#include <vector>

// The module chain: what each module type is, and how a chain is stored in plugin state.
// The ValueTree is the saved form, and ChainSpec is the checked copy the IR build works from.
namespace verb
{

// Modulate (Phase 3 Q2.8), EQ (Phase 4 Wave 1) and Decay (Phase 4 Wave 2) are appended, so
// stored types keep their meaning.
enum class ModuleType { file, lpHp, echo, normalize, trim, reverse, reverb, modulate, eq, decay };

inline constexpr std::array<ModuleType, 10> allModuleTypes {
    ModuleType::file, ModuleType::lpHp, ModuleType::echo, ModuleType::normalize,
    ModuleType::trim, ModuleType::reverse, ModuleType::reverb, ModuleType::modulate, ModuleType::eq,
    ModuleType::decay
};

inline constexpr int maxModules = 16;
inline constexpr int maxSettings = 13;
inline constexpr int numGainModes = 8;

struct Setting
{
    enum class Kind { knob, choice, toggle };

    const char* id;
    const char* label;
    float low, high, defaultValue, interval, skew;
    int decimals;
    const char* unit;
    bool logarithmic = false;
    Kind kind = Kind::knob;
};

// The Reverb generator's Early choice (Phase 3 Q2.8).
enum class EarlyType { off, room, hall, plate };
const juce::StringArray& earlyTypeNames();

const std::vector<Setting>& settingsOf (ModuleType type);

juce::String storedName (ModuleType type);    // in saved state; never change these
juce::String titleOf (ModuleType type);       // card header
juce::String chipOf (ModuleType type);        // chain strip
juce::String menuNameOf (ModuleType type);    // add menu
std::optional<ModuleType> typeFromStoredName (const juce::String& name);

juce::String gainModeName (int mode);
double gainModeTrimDb (int mode) noexcept;
bool gainModeUsesSrc (int mode) noexcept;

namespace ids
{
inline const juce::Identifier chain ("CHAIN"), module ("MODULE"), type ("type"), on ("on"), uid ("uid"),
    seed ("seed"), path ("path"), hash ("hash"), flac ("flac"), rate ("rate"), mono ("mono"),
    gainMode ("gainMode"), trimStart ("trimStart"), trimEnd ("trimEnd"),
    // Phase 3 Q2.8: true stereo. "ts" is set only when a file is chosen in a version that
    // knows about it, so a project that used a four-channel file before keeps its first two.
    trueStereo ("ts"), pairPath ("pairPath"), pairHash ("pairHash"), pairFlac ("pairFlac"), pairRate ("pairRate"),
    // A library IR, as "Category/Name" (Phase 3 Q2.8).
    factory ("factory"),
    // Phase 4 Wave 1: Equal loudness, on the chain. Absent or false keeps the wet level as it was.
    equalLoudness ("eqLoud"),
    // Phase 6 round 2 (P6-VERB-S1): a File module's Air, 0 or 100, written when a library IR is
    // chosen. Absent reads 0: the IR as it was.
    air ("air");
}

struct IrAudio
{
    juce::AudioBuffer<float> audio;
    double sampleRate = 48000.0;
};

struct ModuleSpec
{
    ModuleType type = ModuleType::lpHp;
    bool on = true;
    int uid = 0;
    int seed = 1;
    std::array<float, maxSettings> values {};

    // File modules only.
    bool mono = true;
    int gainMode = 3;
    juce::String path, hash, flac;
    double flacRate = 0.0;
    std::shared_ptr<const IrAudio> file;

    // Phase 3 Q2.8. With trueStereo, a four-channel file is LL, LR, RL, RR, or a pair is the
    // left input's file (LL, LR) and the right input's (RL, RR).
    bool trueStereo = false;
    juce::String pairPath, pairHash, pairFlac;
    double pairFlacRate = 0.0;
    std::shared_ptr<const IrAudio> pairFile;

    bool hasPair() const noexcept { return pairPath.isNotEmpty() || pairFlac.isNotEmpty(); }

    // A library IR, as "Category/Name"; it takes the place of path, hash and the embedded copy.
    juce::String factory;

    // Phase 6 round 2 (P6-VERB-S1): a library IR's Air, 0 to 100. A user's own file never takes it.
    float air = 0.0f;
};

struct ChainSpec
{
    std::vector<ModuleSpec> modules;
    double trimStart = 0.0; // seconds from the start of the built IR
    double trimEnd = 0.0;   // seconds from the start; 0 keeps everything

    // Phase 4 Wave 1 (docs/verb.md): the finished IR is scaled to the reference loudness.
    bool equalLoudness = false;

    // Phase 6 (P6-CORE-1): the instance's DSP revision, set by the processor for its build. 2 makes
    // the Reverb generator's early reflections softer (P6-VERB-S4). The library and readChain()
    // leave it at 0.
    int revision = 0;
};

// Phase 6 round 2 (P6-VERB-S1): the Reverb generator's Air setting, its thirteenth. A module saved
// without it reads 0 (no air); a new one is made at 100.
inline constexpr size_t reverbAirIndex = 12;
inline constexpr float newModuleAir = 100.0f;

juce::ValueTree makeModule (ModuleType type, int uid);

// A chain tree with no modules and no trim.
juce::ValueTree makeChain();

// Removes what can't be used, so a damaged state can't reach the build.
void sanitiseChain (juce::ValueTree& chain);

ChainSpec readChain (const juce::ValueTree& chain);

} // namespace verb
