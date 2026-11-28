# Fancy Harmony, three harmony voices from one lead vocal (docs/harmony.md).
fancy_add_plugin(FancyHarmony
    PRODUCT_NAME "Fancy Harmony"
    PLUGIN_CODE FHar
    BUNDLE_ID com.fancyplugs.harmony
    SCREEN_MACRO FANCY_HAS_HARMONY
    ACCEPTS_MIDI
    AU_MUSIC_EFFECT
    SOURCES
        src/HarmonyDsp.cpp
        src/HarmonyProcessor.cpp
        src/HarmonyEditor.cpp
    ENTRY src/PluginEntry.cpp)
