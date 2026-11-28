#include "HarmonyProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new HarmonyProcessor();
}
