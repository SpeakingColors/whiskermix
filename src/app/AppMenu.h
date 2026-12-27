// The File, Edit, View, Mixer and Help menus. KDE Plasma shows them in its top bar (GlobalMenu.h), macOS in its own menu bar.
// The window itself does not change: everything in here also has its place there. The Studio 87 apps share the order and the names.
#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "AppView.h"
#include "../mixer/MonitorControl.h"

namespace wmui {
class AppMenu : public juce::MenuBarModel {
public:
    struct Hooks { std::function<int()> page, percent; std::function<void(int)> setPercent; std::function<void()> closeWindow; };
    AppMenu(AppView& a, wm::mixer::Mixer& m, Hooks h) : app(a), mx(m), hk(std::move(h)) {}
    juce::StringArray getMenuBarNames() override { return {"File", "Edit", "View", "Mixer", "Help"}; }
    void menuItemSelected(int, int) override {}   // every item carries its own action
    juce::PopupMenu getMenuForIndex(int top, const juce::String&) override {
        juce::PopupMenu m; auto& s = wm::mixer::settings(); auto on = [&s](const char* k, float d = 0) { return s.getOpt(k, d) > 0.5f; };
        const juce::String dots(juce::CharPointer_UTF8("\xE2\x80\xA6"));
        if (top == 0) {
            add(m, "Open Workspace" + dots, "Ctrl+O", [this] { app.doLoad(); }); add(m, "Save Workspace" + dots, "Ctrl+S", [this] { app.doSave(); }); m.addSeparator();
            add(m, "Settings" + dots, "Ctrl+6", [this] { go(5); }); m.addSeparator();
            add(m, "Close Window", {}, [this] { if (hk.closeWindow) hk.closeWindow(); }); add(m, "Quit", "Ctrl+Q", [] { juce::JUCEApplicationBase::getInstance()->systemRequestedQuit(); });
        } else if (top == 1) {
            add(m, "Undo", "Ctrl+Z", [this] { app.doUndo(); }, app.canUndo()); add(m, "Redo", "Ctrl+Shift+Z", [this] { app.doRedo(); }, app.canRedo()); m.addSeparator();
            juce::PopupMenu r; const auto names = mx.snapshotNames(); for (const auto& n : names) add(r, juce::String(n), {}, [this, n] { app.menuRecall(n); }, true, juce::String(n) == app.workspaceName());
            add(m, "Store Snapshot", {}, [this] { app.menuStore(); }); m.addSubMenu("Recall Snapshot", r, !names.empty()); m.addSeparator();
            juce::PopupMenu z; app.fillResetMenu(z, [this](int i) { return [this, i] { app.resetMix(i); }; }); m.addSubMenu("Reset Mix", z);
        } else if (top == 2) {
            static const char* pages[] = {"Mixer", "Routing", "MIDI hub", "Pulse 16", "FX", "Settings"};
            for (int i = 0; i < 6; ++i) add(m, pages[i], "Ctrl+" + juce::String(i + 1), [this, i] { go(i); }, true, hk.page && hk.page() == i);
            m.addSeparator(); add(m, "Bigger", "Ctrl++", [this] { if (app.onZoom) app.onZoom(1); }); add(m, "Smaller", "Ctrl+-", [this] { if (app.onZoom) app.onZoom(-1); });
            juce::PopupMenu z; for (int p : {60, 75, 90, 100, 110, 125, 150, 175, 200}) add(z, juce::String(p) + "%", p == 100 ? "Ctrl+0" : "", [this, p] { if (hk.setPercent) hk.setPercent(p); }, true, hk.percent && hk.percent() == p);
            z.addSeparator(); add(z, "Fit the Screen", {}, [this] { if (hk.setPercent) hk.setPercent(0); }); m.addSubMenu("Window Size", z);
            m.addSeparator(); add(m, "Stay on Top", {}, [this] { app.setAlwaysTop(wm::mixer::settings().getOpt("alwaysTop", 0) < 0.5f); }, true, on("alwaysTop"));
        } else if (top == 3) {
            const auto& st = mx.state(); const auto mons = wm::mixer::monitorBuses(st); const int sel = mons.empty() ? -1 : wm::mixer::monitorSelected(st);
            for (int i = 0; i < int(mons.size()) && i < 4; ++i) add(m, "Speakers " + juce::String::charToString(juce::juce_wchar('A' + i)) + ": " + juce::String(st.buses[size_t(mons[size_t(i)])].name), i < 3 ? "F" + juce::String(10 + i) : juce::String(), [this, i] { app.monitorCommand(i == 0 ? "a" : i == 1 ? "b" : i == 2 ? "c" : "d"); }, true, i == sel);
            if (sel >= 0) { const auto& b = st.buses[size_t(mons[size_t(sel)])]; m.addSeparator(); add(m, "Dim", {}, [this] { app.monitorCommand("dim"); }, true, b.dim); add(m, "Mute", {}, [this] { app.monitorCommand("mute"); }, true, b.mute); }
            m.addSeparator(); for (auto& x : {std::pair<const char*, const char*>{"Lock the Mixer", "lockUi"}, {"MIDI Control", "rcMidi"}, {"OSC Control", "rcOsc"}}) add(m, x.first, {}, [this, k = x.second] { app.toggleOption(k); }, true, on(x.second));
            m.addSeparator(); add(m, "Operational Mode" + dots, {}, [this] { app.operationalMode(); });
        } else if (top == 4) {
            auto web = [](const char* u) { return [u] { juce::URL(u).launchInDefaultBrowser(); }; };
            add(m, "Manual", {}, web("https://github.com/SpeakingColors/whiskermix/blob/main/docs/MANUAL.md")); add(m, "Keyboard Shortcuts", {}, [this] { app.showKeys(); }); m.addSeparator();
            add(m, "Report a Problem", {}, web("https://github.com/SpeakingColors/whiskermix/issues")); add(m, "Support on Ko-fi", {}, web("https://ko-fi.com/studio87")); m.addSeparator();
            add(m, "About WhiskerMix", {}, [this] { app.showAbout(); });
        }
        return m;
    }
private:
    static void add(juce::PopupMenu& m, const juce::String& t, const juce::String& keys, std::function<void()> f, bool enabled = true, bool ticked = false) { juce::PopupMenu::Item i(t); i.itemID = m.getNumItems() + 1; i.isEnabled = enabled; i.isTicked = ticked; i.shortcutKeyDescription = keys; i.action = std::move(f); m.addItem(std::move(i)); }
    void go(int p) { if (app.openPage) app.openPage(p); }
    AppView& app; wm::mixer::Mixer& mx; Hooks hk;
};
}  // namespace wmui
