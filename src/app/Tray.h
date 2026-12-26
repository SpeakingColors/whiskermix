// The system tray icon and the start at login. Both are off until switched on in Settings, Preferences, Operation. Nothing here touches the network.
#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "BinaryData.h"

namespace wmui {
// On Linux WhiskerMix is what connects the computer to the interface, so it keeps running and comes back at login unless you switch that off.
#if JUCE_LINUX && !defined(WM_JUCE_AUDIO)
constexpr float kStayOn = 1.0f;
#else
constexpr float kStayOn = 0.0f;
#endif
class Tray : public juce::SystemTrayIconComponent {
public:
    std::function<void()> onShow, onQuit;
    Tray() { const auto i = juce::ImageFileFormat::loadFrom(BinaryData::whiskermixicon256_png, size_t(BinaryData::whiskermixicon256_pngSize)); setIconImage(i, i); setIconTooltip("WhiskerMix"); }
    void mouseDown(const juce::MouseEvent& e) override {
#if JUCE_MAC
        juce::ignoreUnused(e);   // on macOS a click on a menu bar icon opens its menu
#else
        if (!e.mods.isPopupMenu()) { if (onShow) onShow(); return; }
#endif
        juce::Component::SafePointer<Tray> safe(this); juce::PopupMenu m; m.addItem(1, "Open WhiskerMix"); m.addSeparator(); m.addItem(2, "Quit");
        m.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [safe](int r) { if (!safe) return; if (r == 1 && safe->onShow) safe->onShow(); if (r == 2 && safe->onQuit) safe->onQuit(); });
    }
};

// 0 = do not start at login, 1 = start with the window, 2 = start hidden in the tray. Only for the user who is logged in, no administrator rights.
inline void setAutoStart(int mode) {
    const auto exe = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
#if JUCE_WINDOWS
    const juce::String key = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run\\WhiskerMix";
    if (mode > 0) juce::WindowsRegistry::setValue(key, "\"" + exe + "\"" + (mode == 2 ? " --tray" : "")); else juce::WindowsRegistry::deleteValue(key);
#elif JUCE_MAC
    const auto f = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/LaunchAgents/io.github.speakingcolors.whiskermix.plist");
    if (mode == 0) { f.deleteFile(); return; }
    f.getParentDirectory().createDirectory();
    f.replaceWithText("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n<plist version=\"1.0\"><dict><key>Label</key><string>io.github.speakingcolors.whiskermix</string>"
        "<key>ProgramArguments</key><array><string>" + exe.replace("&", "&amp;").replace("<", "&lt;") + "</string>" + (mode == 2 ? "<string>--tray</string>" : "") + "</array><key>RunAtLoad</key><true/></dict></plist>\n", false, false, "\n");
#else
    const auto f = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".config/autostart/whiskermix.desktop");
    if (mode == 0) { f.deleteFile(); return; }
    f.getParentDirectory().createDirectory();
    // Inside a Flatpak the program's own path means nothing to the desktop: it has to be started through Flatpak.
    const auto id = juce::SystemStats::getEnvironmentVariable("FLATPAK_ID", {});
    f.replaceWithText("[Desktop Entry]\nType=Application\nName=WhiskerMix\nIcon=" + (id.isEmpty() ? juce::String("whiskermix") : id) + "\nExec=" + (id.isEmpty() ? "\"" + exe + "\"" : "flatpak run " + id) + (mode == 2 ? " --tray" : "") + "\n", false, false, "\n");   // plain line ends: with Windows ones the desktop may not start it
#endif
}
}  // namespace wmui
