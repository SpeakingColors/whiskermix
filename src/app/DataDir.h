// Where WhiskerMix keeps its own files (settings.json, midi.json, autosave.wmix, snapshots).
#pragma once
#include <cstdlib>
#include <juce_core/juce_core.h>

namespace wmui {

// In a Flatpak ~/.config is a temporary folder that is gone when the app quits; the folder that stays is named by XDG_CONFIG_HOME, which JUCE
// does not read. Outside a Flatpak nothing changes, so a mix that was saved before is found again.
inline juce::File dataFolder() {
#if JUCE_LINUX
    if (std::getenv("FLATPAK_ID") != nullptr) if (const char* x = std::getenv("XDG_CONFIG_HOME")) if (*x == '/') return juce::File(juce::CharPointer_UTF8(x)).getChildFile("WhiskerMix");
#endif
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("WhiskerMix");
}

}  // namespace wmui
