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

// A second copy of the mix, the settings and the snapshots, so an update, a new install or a damaged file never costs a mix. In a Flatpak it lies
// in the real ~/.config/WhiskerMix-safe-copy (never ~/.config/WhiskerMix: with a permission for that name Flatpak puts it over the app's own
// WhiskerMix folder, and the mix that was there is out of sight), outside the app's own folder: removing the app with its data does not take it along.
struct SafeCopy {
    static juce::File folder() {
#if JUCE_LINUX
        if (std::getenv("FLATPAK_ID") != nullptr) return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("WhiskerMix-safe-copy");
#endif
        return dataFolder().getChildFile("safe-copy");
    }
    // At the start, before anything is read or written: what is missing comes back from the second copy. Says what it did.
    static juce::String restoreMissing() {
        const auto d = dataFolder(), s = folder(); juce::StringArray back; d.createDirectory();
        for (const char* n : {"settings.json", "midi.json", "autosave.wmix"}) if (!d.getChildFile(n).existsAsFile() && s.getChildFile(n).existsAsFile() && s.getChildFile(n).copyFileTo(d.getChildFile(n))) back.add(n);
        if (!d.getChildFile("snapshots").isDirectory() && s.getChildFile("snapshots").isDirectory() && s.getChildFile("snapshots").copyDirectoryTo(d.getChildFile("snapshots"))) back.add("snapshots");
        return back.joinIntoString(", ");
    }
    static bool write(const char* name, const juce::String& text) { const auto s = folder(); s.createDirectory(); return s.getChildFile(name).replaceWithText(text); }
    static void snapshots() { const auto from = dataFolder().getChildFile("snapshots"), to = folder().getChildFile("snapshots"); if (!from.isDirectory()) return; to.deleteRecursively(); to.getParentDirectory().createDirectory(); from.copyDirectoryTo(to); }
};
// A few lines about each start (version, what was found and read), for when something looks lost. Nothing leaves the computer.
inline void startNote(const juce::String& line) {
    const auto f = dataFolder().getChildFile("start.log"); auto l = juce::StringArray::fromLines(f.loadFileAsString()); l.removeEmptyStrings(); while (l.size() > 60) l.remove(0);
    l.add(juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M:%S ") + line); f.replaceWithText(l.joinIntoString("\n") + "\n");
}

}  // namespace wmui
