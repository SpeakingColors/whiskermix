// Top-level view: toolbar (undo, redo, snapshots, save, load) + tabs (Mixer, EQ/Comp, Routing).
// Undo is automatic: when the state changes and no mouse drag is in progress, the previous state is pushed.
#pragma once
#include "StayOnTop.h"
#include "DataDir.h"
#include "CatHead.h"
#include <algorithm>
#include <fstream>
#include <sstream>
#include "MixerView.h"
#include "MockMixer.h"
#include "MockRouting.h"
#include "FxView.h"
#include "RoutingView.h"
#include "ReverbView.h"
#include "MidiView.h"
#include "PulseView.h"
#include "SettingsView.h"
#include "Look.h"
#include "../mixer/MidiHub.h"
#include "../mixer/Settings.h"
#include "../mixer/UndoStack.h"
#include "../mixer/MonitorControl.h"
#include "ControlFifo.h"
#include "KeyListener.h"
#include "VolumePopup.h"
#include "RemoteMidiIn.h"
#include "RemoteOscIn.h"
#include "../mixer/RemoteMidi.h"
#include "../mixer/Mackie.h"
#include "DigifaceAlsa.h"
#include "WebRemoteServer.h"
#include "RefLoader.h"
#include "../mixer/GlobalOsc.h"
#include "../mixer/StateJson.h"

namespace wmui {

// Holds the Pulse page (it fits the window; the wheel still scrolls it if the frame were ever shorter).
class PulseHost : public juce::Component {
public:
    PulseHost(PulseView& p, juce::Viewport& v) : pulse(p), vp(v) {}
    void resized() override { vp.setBounds(getLocalBounds()); pulse.setSize(juce::jmax(900, getWidth()), juce::jmax(getHeight(), pulse.neededHeight())); }
private:
    PulseView& pulse; juce::Viewport& vp;
};

class AppView : public juce::Component, private juce::Timer {
public:
    // Settings, "F-keys A / B / C speakers": F10, F11, F12 select monitor A, B, C while the window has the focus.
    bool keyPressed(const juce::KeyPress& k) override {
        const auto mods = k.getModifiers();
        if (mods.isCommandDown() && !mods.isAltDown()) {
            const int c = juce::CharacterFunctions::toLowerCase(juce::juce_wchar(k.getKeyCode())); const bool sh = mods.isShiftDown();
            if (c == 'z') { if (sh) doRedo(); else doUndo(); return true; }
            if (c == 'y' && !sh) { doRedo(); return true; }
            if (c == 's' && !sh) { doSave(); return true; }
            if (c == 'q' && !sh) { juce::JUCEApplicationBase::getInstance()->systemRequestedQuit(); return true; }
            if (c == 'o' && !sh) { doLoad(); return true; }
            if (c == '0' && !sh) { if (onZoom) onZoom(0); return true; }
            if (c == '+' || c == '=' || k.getKeyCode() == juce::KeyPress::numberPadAdd) { if (onZoom) onZoom(1); return true; }
            if (c == '-' || k.getKeyCode() == juce::KeyPress::numberPadSubtract) { if (onZoom) onZoom(-1); return true; }
            if (c >= '1' && c <= '6' && !sh) { if (openPage) openPage(c - '1'); return true; }
            return false;
        }
        if (wm::mixer::settings().getOpt("rcFkeys", 1) < 0.5f) return false;
        const int code = k.getKeyCode(), n = code == juce::KeyPress::F10Key ? 0 : code == juce::KeyPress::F11Key ? 1 : code == juce::KeyPress::F12Key ? 2 : -1;
        if (n < 0 || k.getModifiers().isAnyModifierKeyDown()) return false;
        if (wm::mixer::selectMonitor(mx.state(), n)) { eng.sync(); mixerView.refreshValues(); }
        return true;
    }
public:
    AppView(wm::mixer::Mixer& m, wm::mixer::RoutingMatrix& r, wm::engine::AudioEngine& e)
        : mx(m), rt(r), mixerView(m, r, e), routing(m, r), reverb(m, [this] { eng.sync(); }), eng(e), midi(hub), settingsView(m, r) {
        loadPrefs(); setWantsKeyboardFocus(true);
        tabs.addTab("Mixer", col::panel, &mixerView, false);
        tabs.addTab("EQ / Comp", col::panel, &fxPage, false);
        tabs.addTab("Routing", col::panel, &routing, false);
        tabs.addTab("Reverb / Delay", col::panel, &reverb, false);
        tabs.addTab("MIDI hub", col::panel, &midi, false);
        pulseVp.setViewedComponent(&pulse, false); pulseVp.setScrollBarsShown(false, false); pulseHost.addAndMakeVisible(pulseVp);
        tabs.addTab("Pulse 16", col::panel, &pulseHost, false);
        tabs.addTab("Settings", col::panel, &settingsView, false);
        tabs.setTabBarDepth(40); tabs.setOutline(0);
        midi.page.onChanged = [this] { saveHub(); };
        settingsView.onChanged = [this] { mixerView.refreshAll(); routing.repaint(); };
        settingsView.audioStatus = [this] { return audioStatus ? audioStatus() : juce::String(); };
        settingsView.saveStatus = [this] { return savedNote; };
        settingsView.screenStatus = [this] { return screenStatus ? screenStatus() : juce::String(); };
        settingsView.screenList = [this] { return screenList ? screenList() : std::vector<std::pair<std::string, std::string>>(); };
        settingsView.soundReport = [this] { return soundReport ? soundReport() : juce::String(); };
        settingsView.gapStatus = [this] { return gapStatus ? gapStatus() : juce::String(); };
        settingsView.computerSound = [this] { return computerSound ? computerSound() : juce::String(); };
        settingsView.hwStatus = [this] { if (mixerStatus) return mixerStatus(); const juce::String t = digifaceStatus ? juce::String(digifaceStatus()) : juce::String("not in this build"); return t.contains(": ") ? t.fromFirstOccurrenceOf(": ", false, false) : t; };
        settingsView.loopStatus = [this] { return loopStatus ? loopStatus() : juce::String(); };
        settingsView.loopList = [this] { return loopList ? loopList() : juce::StringArray{"Windows default output"}; };
        settingsView.deviceList = [this] { return deviceList ? deviceList() : juce::StringArray{"Digiface USB"}; };
        settingsView.onSettingsChanged = [this] { if (applyAudio) applyAudio(); applyClock(); applyPrefs(); mixerView.refreshAll(); savePrefs(); if (onStartup) onStartup(); if (onTheme) { autosave(); onTheme(int(wm::mixer::settings().getOpt("theme", 0) + 0.5f) + 10 * int(wm::mixer::settings().getOpt("textSize", 1) + 0.5f)); } };
        settingsView.onDevice = [this](int i) { if (onDevice) onDevice(i); };
        settingsView.clockStatus = [this] { if (const auto w = clockWarning(); w.isNotEmpty()) return w; const juce::String now = juce::String(wmalsa::digifaceClockState(settingsView.isShowing())); return clockNote.isEmpty() ? now : now.isEmpty() ? clockNote : now + " | " + clockNote; };
        mixerView.onOpenFx = [this] { fxSub = 0; if (openPage) openPage(4); else tabs.setCurrentTabIndex(1); };
        routing.onPrefs = [this] { savePrefs(); }; routing.devices = [this] { return audioDevices ? audioDevices() : std::vector<MockRoutingView::Dev>{}; };
        routing.onBeforeEdit = [this] { undo.push(current()); }; routing.onEdited = [this] { eng.sync(); mixerView.refreshValues(); };
        portsIn = int(mx.state().channels.size()); portsBus = int(mx.state().buses.size());   // the audio ports that exist at start
        mixerView.addOutputPair = [this](int hw) { return addOutputPair(hw); };
        mixerView.surroundLive = [this] { return eng.surroundOut(); };
        mixerView.addSurroundOutput = [this] { return addSurroundOutput(); };
        mixerView.onStoreSnap = [this] { snapBox.setText("", juce::dontSendNotification); int k = 1; auto has = [this](const juce::String& n) { for (auto& s : mx.snapshotNames()) if (juce::String(s) == n) return true; return false; }; while (has("Mix " + juce::String(k))) ++k; const auto n = "Mix " + juce::String(k); writeSnap(n); refreshSnaps(n); };
        mixerView.onSnapEdit = [this](int w, const std::string& n, const std::string& to) { editSnap(w, n, to); };
        mixerView.onPrefs = [this] { savePrefs(); };
        mixerView.onStructure = [this] { settingsView.rebuild(); routing.repaint(); };
        mixerView.onRecallSnap = [this](const std::string& n) { recallSnap(n); };
        mixerView.onControlRoom = [this] { eng.sync(); };
        mixerView.onBeforeEdit = [this] { undo.push(current()); };
        mixerView.onTestNoise = [this](bool on) { eng.setTestNoise(on); };
        mixerView.testNoiseOn = [this] { return eng.testNoiseOn(); };
        mixerView.onUndo = [this] { doUndo(); }; mixerView.onRedo = [this] { doRedo(); }; mixerView.onOpenRouting = [this] { if (openPage) openPage(1); else tabs.setCurrentTabIndex(2); }; mixerView.onOpenReverb = [this] { fxSub = 1; if (openPage) openPage(4); else tabs.setCurrentTabIndex(3); };
        mixerView.deviceStatus = [this] { if (const auto w = clockWarning(); w.isNotEmpty()) return std::string("Two clocks: see Settings, Devices"); return linkOn() ? "TotalMix: " + linkText().toStdString() : digifaceStatus ? digifaceStatus() : std::string("Digiface USB"); };
        addAndMakeVisible(tabs);
        auto btn = [this](juce::TextButton& b, const char* t, std::function<void()> f) { b.setButtonText(t); b.onClick = std::move(f); addAndMakeVisible(b); };
        btn(undoB, "Undo", [this] { if (undo.canUndo()) apply(undo.undo(current())); });
        btn(redoB, "Redo", [this] { if (undo.canRedo()) apply(undo.redo(current())); });
        btn(addB, "+ Channel", [this] { addChannel(); });
        btn(storeB, "Store", [this] { storeSnap(); });
        btn(recallB, "Recall", [this] { recallSnap(snapBox.getText().toStdString()); });
        snapBox.setEditableText(true); snapBox.setTextWhenNothingSelected("snapshot name");
        snapBox.onChange = [this] { if (snapBox.getSelectedId() > 0) recallSnap(snapBox.getText().toStdString()); };
        addAndMakeVisible(snapBox);
        dfLabel.setJustificationType(juce::Justification::centredRight); dfLabel.setFont(mock::font(mock::fs(12.0f))); dfLabel.setColour(juce::Label::textColourId, col::text.withAlpha(0.8f));
        dfLabel.setTooltip("Digiface USB hardware mixer. Dry run: the same writes are made but nothing is sent (no device, no permission, or a test build)."); addAndMakeVisible(dfLabel);
        btn(saveB, "Save", [this] { save(); });
        btn(loadB, "Load", [this] { load(); });
        undoB.setTooltip("Undo the last change"); redoB.setTooltip("Redo"); addB.setTooltip("Add an input channel"); storeB.setTooltip("Store the whole mixer under the name in the snapshot box"); snapBox.setTooltip("Type a name and press Store; pick a name to recall it");
        recallB.setTooltip("Go back to the snapshot in the box"); saveB.setTooltip("Save the workspace to a .wmix file"); loadB.setTooltip("Open a .wmix workspace file");
        fxPage.eq.params = [this] { return &fxShown(); }; fxPage.comp.params = [this] { return &fx(); };
        fxPage.target.setTooltip("Edit the selected channel, or the room EQ of an output. Each monitor has its own room EQ, so it follows the A / B / C switch. Room EQ works on sound that passes through the computer, not on what the Digiface mixes by itself");
        fxPage.target.onChange = [this] { fxPage.room = fxPage.target.getSelectedId() - 2; syncFx(); fxPage.resized(); fxPage.repaint(); };
        fxPage.presets.setTooltip("EQ start points"); fxPage.presets.onClick = [this] { showEqPresets(); };
        fxPage.comp.grDb = [this] { return eng.gainReductionDb(mixerView.selectedChannel); };
        for (auto* b : {&fxPage.eqOn, &fxPage.compOn}) { b->setClickingTogglesState(true); addAndMakeVisible(b); fxPage.addAndMakeVisible(b); }
        fxPage.eqOn.setButtonText("EQ"); fxPage.compOn.setButtonText("COMP");
        fxPage.eqOn.onClick = [this] { fxShown().eqOn = fxPage.eqOn.getToggleState(); if (auto* b = roomBus()) b->roomEqOn = b->room.eqOn; fxPage.repaint(); };
        fxPage.compOn.onClick = [this] { fx().compOn = fxPage.compOn.getToggleState(); fxPage.repaint(); };
        mixerView.onSelect = [this](int) { syncFx(); fxPage.repaint(); };
        mixerView.hwMeter = [this](bool b, int i, float* p, float* r) { return linkOn() ? linkMeter(b, i, p, r) : hwMeter && hwMeter(b, i, p, r); };
        mixerView.tmLinked = [this] { return linkOn(); };
        mixerView.tmSnapNow = [this] { return peer.state() == wm::mixer::TotalMixPeer::State_::Linked || peer.state() == wm::mixer::TotalMixPeer::State_::Reading ? peer.info().snapshot : -1; };
        mixerView.onTmSnap = [this](int n) { undo.push(current()); peer.loadSnapshot(n); };
        mixerView.onRef = [this](bool menu) { refClick(menu); };
        settingsView.tmStatus = [this] { return linkText(); };
        settingsView.webStatus = [this] {
            if (!web.isOpen()) return juce::String(wm::mixer::settings().getOpt("webOn", 0) > 0.5f ? "the port is taken, pick another one" : "off");
            return "http://" + juce::IPAddress::getLocalAddress().toString() + ":" + juce::String(webPort()) + "   code " + juce::String(webCode()); };
        last = sig();
        applyPrefs(); loadSnaps(); syncFx();
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<AppView>(this)] { if (safe != nullptr) { safe->midi.rescan(); safe->loadAutosave(); safe->loaded = true; } });
        startTimerHz(30);
    }
    ~AppView() override { stopTimer(); saveIfChanged(); }   // closing never loses a change
    // Used by MockFrame (the mockup's frame): the old toolbar and tab bar are hidden, the frame drives them instead.
    void setChromeless(bool c) {
        chromeless = c; tabs.setTabBarDepth(c ? 0 : 40);
        for (auto* b : {&undoB, &redoB, &addB, &storeB, &recallB, &saveB, &loadB}) b->setVisible(!c);
        snapBox.setVisible(!c); dfLabel.setVisible(!c); resized(); repaint();
    }
    // Frame tabs: 0 Mixer, 1 Routing, 2 MIDI hub, 3 Pulse 16, 4 FX, 5 Settings. The FX tab has two parts: channel FX (EQ, dynamics, effect chain) and the FX bus (reverb, echo).
    void showPage(int i) { syncFx(); static const int idx[6] = {0, 2, 4, 5, 1, 6}; i = juce::jlimit(0, 5, i); tabs.setCurrentTabIndex(i == 4 ? (fxSub == 1 ? 3 : 1) : idx[i]); }
    void showFxSub(int k) { syncFx(); fxSub = juce::jlimit(0, 1, k); tabs.setCurrentTabIndex(fxSub == 1 ? 3 : 1); }
    int fxSubPage() const { return fxSub; }
    void showEqPresets() {
        juce::PopupMenu m; int id = 1; for (auto& e : eqPresets()) m.addItem(id++, e.name);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&fxPage.presets), [this, safe = juce::Component::SafePointer<AppView>(this)](int r) { if (safe && r > 0) { applyEqPreset(fxShown(), eqPresets()[size_t(r - 1)]); fxPage.repaint(); } });
    }
    void doUndo() { if (undo.canUndo()) apply(undo.undo(current())); }
    void doRedo() { if (undo.canRedo()) apply(undo.redo(current())); }
    bool canUndo() const { return undo.canUndo(); }
    bool canRedo() const { return undo.canRedo(); }
    void doSave() { save(); }
    void doLoad() { load(); }
    std::function<void(int)> openPage;          // set by the frame: switch to a page (0 Mixer .. 4 Settings)
    std::function<void(bool)> onAlwaysOnTop;    // set by the app window
    // Options menu (the gear), like TotalMix FX: toggles, jumps to the settings sections, Reset Mix and Operational Mode.
    void keepPrefs() { savePrefs(); }
    void setAlwaysTop(bool v) { wm::mixer::settings().setOpt("alwaysTop", v); if (onAlwaysOnTop) onAlwaysOnTop(v); savePrefs(); }
    void showOptionsMenu(juce::Component* anchor) {
        auto& st = wm::mixer::settings(); juce::PopupMenu m, reset;
        m.addItem(1, "Deactivate screensaver", true, st.getOpt("noSaver", 0) > 0.5f);
        m.addItem(2, "Stay on top", true, st.getOpt("alwaysTop", 0) > 0.5f);
        m.addItem(5, "Lock the mixer", true, st.getOpt("lockUi", 0) > 0.5f);
        m.addSeparator();
        m.addItem(3, "Enable MIDI control", true, st.getOpt("rcMidi", 0) > 0.5f);
        // up to four MIDI remotes, each with its own input and output port and its own block of faders (TotalMix 19.7.2)
        const auto ports = RemoteMidiIn::ports(), outs = RemoteMidiIn::outPorts();
        for (int k = 0; k < kRemotes; ++k) {
            juce::PopupMenu sub, in, out; const std::string ci = remoteIn(k), co = st.getStr("rcOut" + std::to_string(k + 1)); const int base = 1000 * (k + 1);
            in.addItem(base, "None", true, ci.empty()); for (size_t i = 0; i < ports.size() && i < 64; ++i) in.addItem(base + 1 + int(i), juce::String(ports[i]), true, ports[i] == ci);
            if (!ci.empty() && std::find(ports.begin(), ports.end(), ci) == ports.end()) in.addItem(base + 99, juce::String(ci) + " (not connected)", false, true);
            out.addItem(base + 100, "None", true, co.empty()); for (size_t i = 0; i < outs.size() && i < 64; ++i) out.addItem(base + 101 + int(i), juce::String(outs[i]), true, outs[i] == co);
            if (!co.empty() && std::find(outs.begin(), outs.end(), co) == outs.end()) out.addItem(base + 199, juce::String(co) + " (not connected)", false, true);
            sub.addSubMenu("Input", in); sub.addSubMenu("Output (lights, motors, display)", out);
            m.addSubMenu("MIDI remote " + juce::String(k + 1) + (ci.empty() ? juce::String() : ": " + juce::String(ci)), sub);
        }
        m.addItem(4, "Enable OSC control", true, st.getOpt("rcOsc", 0) > 0.5f);
        m.addSeparator();
        m.addItem(10, "Preferences..."); m.addItem(11, "Settings..."); m.addItem(12, "Channel layout..."); m.addItem(13, "Key commands and remote...");
        fillResetMenu(reset, nullptr);
        m.addSubMenu("Reset mix", reset);
        m.addItem(20, "Operational mode..."); m.addSeparator(); m.addItem(21, "Keyboard shortcuts...");
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(anchor), [this, safe = juce::Component::SafePointer<AppView>(this)](int r) {
            if (!safe || r <= 0) return;
            auto& s = wm::mixer::settings();
            auto go = [this](int sec) { if (openPage) openPage(5); settingsView.showSection(sec); };
            if (r == 21) { showKeys(); return; }
            if (r == 1) { bool v = s.getOpt("noSaver", 0) < 0.5f; s.setOpt("noSaver", v); juce::Desktop::getInstance().setScreenSaverEnabled(!v); savePrefs(); }
            else if (r == 2) setAlwaysTop(s.getOpt("alwaysTop", 0) < 0.5f);
            else if (r == 5) { s.setOpt("lockUi", s.getOpt("lockUi", 0) < 0.5f); settingsView.syncSettings(); savePrefs(); }
            else if (r == 3) { s.setOpt("rcMidi", s.getOpt("rcMidi", 0) < 0.5f); settingsView.syncSettings(); savePrefs(); }
            else if (r == 4) { s.setOpt("rcOsc", s.getOpt("rcOsc", 0) < 0.5f); settingsView.syncSettings(); savePrefs(); }
            else if (r >= 1000 && r < 1000 * (kRemotes + 1)) {
                const int k = r / 1000 - 1, v = r % 1000; const bool isOut = v >= 100; const int i = isOut ? v - 101 : v - 1; const auto list = isOut ? RemoteMidiIn::outPorts() : RemoteMidiIn::ports();
                const std::string port = i >= 0 && i < int(list.size()) ? list[size_t(i)] : std::string();
                if (isOut) s.setStr("rcOut" + std::to_string(k + 1), port); else if (k == 0) s.rcMidiIn = port; else s.setStr("rcIn" + std::to_string(k + 1), port);
                if (!port.empty()) s.setOpt("rcMidi", 1.0f);
                surf[k].clear(); settingsView.syncSettings(); savePrefs();
            }
            else if (r == 10) go(2); else if (r == 11) go(3); else if (r == 12) go(0); else if (r == 13) go(4);
            else if (r >= 100 && r < 120) resetMix(r - 100);
            else if (r == 20) operationalMode();
        });
    }
    void fillResetMenu(juce::PopupMenu& m, std::function<std::function<void()>(int)> act) {   // the gear menu uses the numbers, the menu bar the actions
        static const char* rn[] = {"Straight playback with all to Main Out", "Straight playback", "Clear all submixes", nullptr, "Clear all channel effects", "Set output volumes", "Reset channel names", nullptr,
                                   "Set all channels mono", "Set all channels stereo", "Set inputs mono / outputs stereo", nullptr, "Total reset (I/O names)", "Load the Studio 87 example layout"};
        for (int i = 0; i < 14; ++i) { if (!rn[i]) m.addSeparator(); else { juce::PopupMenu::Item it(rn[i]); it.itemID = 100 + i; if (act) it.action = act(i); m.addItem(std::move(it)); } }
    }
    void toggleOption(const char* k) { auto& s = wm::mixer::settings(); s.setOpt(k, s.getOpt(k, 0) < 0.5f); settingsView.syncSettings(); savePrefs(); }
    void menuRecall(const std::string& n) { recallSnap(n); wsName = juce::String(n); }
    void menuStore() { if (mixerView.onStoreSnap) mixerView.onStoreSnap(); }
    void playSpeaker(int k) { if (wm::mixer::selectMonitor(mx.state(), k)) { eng.sync(); mixerView.refreshValues(); } }
    void monitorCommand(const std::string& word) { wm::mixer::ParsedMonitorCmd pc; if (wm::mixer::parseMonitorCmd(word, pc) && wm::mixer::applyMonitorCmd(mx.state(), pc.cmd)) { eng.sync(); mixerView.refreshValues(); } }
    void operationalMode() {
        const bool daw = wm::mixer::settings().getOpt("opMode", 0) > 0.5f;
        juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon).withTitle("Operational mode")
            .withMessage(juce::String("Full mode: mixer active, all routing options available.\nDAW mode: straight playback routing, no input mix.\n\nNow: ") + (daw ? "DAW mode" : "Full mode") + ". In DAW mode every playback goes to the output with the same number at 0 dB, the inputs are not mixed, and output volumes, the control room and the FX of the outputs keep working. Your mix is kept and comes back in Full mode.")
            .withButton("Full mode").withButton("DAW mode").withButton("Cancel"), [this](int r) {
                if (r == 1 || r == 2) { wm::mixer::settings().setOpt("opMode", r == 2 ? 1.0f : 0.0f); eng.sync(); savePrefs(); } });
    }
    // Reset mix actions (each one can be undone).
    void resetMix(int what) {
        auto before = current(); auto& st = mx.state(); const int nc = int(st.channels.size()), nb = int(st.buses.size());
        auto splitAll = [this](bool toMono) {
            for (int c = int(mx.state().channels.size()) - 1; c >= 0; --c) {
                auto& ch = mx.state().channels[size_t(c)];
                if (toMono && ch.stereoLinked) { if (mx.splitStereo(c)) rt.duplicateInput(c); }
                else if (!toMono && !ch.stereoLinked && c + 1 < int(mx.state().channels.size()) && mx.joinStereo(c)) rt.eraseInput(c + 1);
            } };
        switch (what) {
            case 0: { rt.clear(); const int mi = wm::mixer::crMainIndex(st); for (int c = 0; c < nc; ++c) if (st.channels[size_t(c)].playback && mi >= 0) rt.set(c, mi, 0.0f); break; }
            case 1: { rt.clear(); for (int c = 0; c < nc; ++c) { auto& ch = st.channels[size_t(c)]; if (!ch.playback) continue;
                        for (int b = 0; b < nb; ++b) if (st.buses[size_t(b)].hwFirst == ch.hwFirst) { rt.set(c, b, 0.0f); break; } } break; }
            case 2: rt.clear(); break;
            case 4: for (auto& ch : st.channels) { ch.fx = {}; ch.chain = {}; } break;
            case 5: for (auto& b : st.buses) if (!b.controlRoom && b.followOf < 0) b.volumeDb = 0.0f; break;   // speakers and phones keep their level: 0 dB on a monitor would be very loud
            case 6: for (int c = 0; c < nc; ++c) st.channels[size_t(c)].name = "In " + std::to_string(c + 1); break;
            case 8: splitAll(true); break;
            case 9: splitAll(false); break;
            case 10: splitAll(true); for (auto& b : st.buses) b.stereo = true; break;
            case 12: { auto built = wm::mixer::buildFromLayout(wm::mixer::defaultLayout()); mx.state() = built.mixer.state(); rt = built.routing; break; }
            case 13: { auto built = wm::mixer::buildFromLayout(wm::mixer::studioLayout()); mx.state() = built.mixer.state(); rt = built.routing; break; }
            default: return;
        }
        undo.push(before); last = sig(); eng.sync(); mixerView.refreshAll(); settingsView.rebuild(); routing.repaint(); reverb.refresh(); syncFx(); fxPage.repaint();
    }
    std::function<void()> onStartup;   // tray and start at login follow the settings
    std::function<void(int)> onZoom;   // +1 bigger, -1 smaller, 0 = 100 %
    void showKeys() {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Keyboard shortcuts",
            "Ctrl + Z: undo\nCtrl + Shift + Z, or Ctrl + Y: redo\nCtrl + S: save the workspace\nCtrl + O: open a workspace\nCtrl + Q: quit (closing the window can leave it running)\nCtrl + 1 to 6: Mixer, Routing, MIDI hub, Pulse 16, FX, Settings\n"
            "Ctrl + plus or minus: bigger or smaller window\nCtrl + 0: 100 %\nF10, F11, F12: speakers A, B, C\n\nOn a Mac use Cmd in place of Ctrl.");
    }
    void showAbout() {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "WhiskerMix",
            "Studio hub: mixer for the RME Digiface USB, MIDI hub, Ferrofish Pulse 16 control. Free and open source. Digiface hardware mixer and Pulse 16 over USB MIDI; other interfaces are untested.");
    }
    juce::String workspaceName() const { return wsName.isEmpty() ? juce::String("Studio main") : wsName; }
    int currentSlot() const { return slot; }
    // Quick slots 1..5 are snapshots called "Slot n": click recalls, shift-click stores the current mixer there.
    void quickSlot(int i, bool store) {
        juce::String n = "Slot " + juce::String(i + 1);
        if (store) { snapBox.setText(n, juce::dontSendNotification); storeSnap(); slot = i; wsName = n; return; }
        for (auto& nm : mx.snapshotNames()) if (juce::String(nm) == n) { recallSnap(nm); slot = i; wsName = n; return; }
    }
    void showSnapshotMenu(juce::Component* anchor) {
        juce::PopupMenu m; int id = 1; auto names = mx.snapshotNames();
        for (auto& nm : names) m.addItem(id++, juce::String(nm), true, juce::String(nm) == wsName);
        if (!names.empty()) m.addSeparator();
        m.addItem(10000, "Store current as new snapshot");
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(anchor), [this, names](int r) {
            if (r == 10000) { snapBox.setText("", juce::dontSendNotification); storeSnap(); }
            else if (r > 0 && r <= int(names.size())) { recallSnap(names[size_t(r - 1)]); wsName = juce::String(names[size_t(r - 1)]); }
        });
    }
    std::function<void(const std::string&)> onChannelAdded, onBusAdded;
    std::function<std::vector<MockRoutingView::Dev>()> audioDevices;   // Routing page device list (set by the app when the build can list devices)
    std::function<bool(bool, int, float*, float*)> hwMeter;   // the Digiface's own meters (set by the app)
    void appPrograms(std::function<std::vector<std::string>()> f) { mixerView.appList = std::move(f); }   // Windows: programs whose sound can go to a strip
    // Speaker C on the HDMI sound output. Does nothing when a third monitor is there already.
    void addHdmiMonitor() {
        auto& b = mx.state().buses; if (wm::mixer::monitorBuses(mx.state()).size() > 2) { savePrefs(); return; }
        for (auto& x : b) if (x.controlRoom && x.crRole == 8) { savePrefs(); return; }
        int i = -1; for (size_t k = 0; k < b.size(); ++k) if (b[k].hwFirst < 0 && (b[k].name == "System out" || b[k].name == "HDMI")) i = int(k);
        if (i < 0) i = addOutputPair(-1);
        if (i < 0) return;
        auto& x = mx.state().buses[size_t(i)]; x.name = "HDMI"; x.controlRoom = true; x.crRole = 8; x.solo = false;
        eng.sync(); mixerView.refreshAll(); settingsView.rebuild(); routing.repaint(); savePrefs(); autosave();
    }
    std::function<std::vector<std::pair<std::string, std::string>>()> screenList;   // Linux: outputs speaker C can play on (node name, text)
    std::function<juce::String()> screenStatus, soundReport;
    // 5.1 on speaker C: the HDMI monitor gets its centre + sub and surround pairs, and "WhiskerMix Computer 5.1" three strips. Makes only what is missing.
    void ensureSurround() {
        if (!loaded) return;   // never before your mix was read
        auto& st = mx.state(); int f = -1; for (int b : wm::mixer::monitorBuses(st)) if (st.buses[size_t(b)].hwFirst < 0) { f = b; break; }
        if (f < 0) return;
        bool made = false; int have = int(wm::mixer::surroundCompanions(st, f).size());
        if (have < 2 && int(st.buses.size()) + 2 - have > int(wm::engine::kMaxBuses)) return;
        for (; have < 2; ++have) { mx.addBus(have ? "C surround" : "C centre / sub", -1, true, f); auto& b = mx.state().buses.back(); b.hidden = true; rt.addOutput(); made = true; }
        const int main = wm::mixer::crMainIndex(mx.state()); static const char* const names[3] = {"5.1 FRONT", "5.1 CENTRE/SUB", "5.1 SURROUND"};
        for (int k = 1; k <= 3; ++k) {
            bool there = false; for (auto& c : mx.state().channels) if (c.surround == k) { there = true; if (c.hidden && !shown51) { c.hidden = false; made = true; } }
            if (there || mx.state().channels.size() >= wm::engine::kMaxChannels) continue;
            mx.addChannel(); rt.addInput(); auto& c = mx.state().channels.back(); c.name = names[k - 1]; c.playback = true; c.stereoLinked = true; c.surround = k; c.hwFirst = -1; c.gainDb = 0.0f; c.colour = 0;
            const int i = int(mx.state().channels.size()) - 1; for (int b = 0; b < rt.outputs(); ++b) rt.set(i, b, wm::mixer::kNoRoute);
            if (main >= 0) rt.set(i, main, 0.0f);
            made = true;
        }
        shown51 = true;
        if (made) { ensurePorts(); eng.sync(); mixerView.refreshAll(); settingsView.rebuild(); routing.repaint(); autosave(); }
    }
    void surroundOff() { shown51 = false; for (auto& c : mx.state().channels) if (c.surround) c.hidden = true; eng.sync(); mixerView.refreshAll(); autosave(); }
    bool shown51 = surroundOn();   // strips you hid yourself stay hidden
    std::function<juce::String()> mixerStatus;      // Linux: the link to the Digiface's own mixer
    std::function<juce::String()> gapStatus;        // Linux: did the computer deliver the sound in time
    std::function<juce::String()> computerSound;    // Linux: where the computer's sound arrives
    std::function<void()> onShowWindow;              // another start of the app asks for the window
    std::function<void(int)> onDevice;              // Linux: interface chosen
    void showSettingsAt(int s, int y) { settingsView.showSection(s); settingsView.scrollTo(y); }
    void settingsPlace(int& s, int& y) const { s = settingsView.currentSection(); y = settingsView.scrollPos(); }
    std::function<juce::String()> audioStatus;      // what the audio device really opened
    std::function<void()> applyAudio;               // open the chosen audio interface / rate / buffer
    std::function<juce::StringArray()> deviceList;  // audio interfaces found
    std::function<juce::StringArray()> loopList;    // outputs that can be captured as computer audio
    std::function<juce::String()> loopStatus;
    std::function<std::string()> digifaceStatus;   // shown at the right of the toolbar
    std::function<void(int)> onTheme;               // Settings, Theme: the app builds the window again
    std::function<void(bool)> onHardwareMixes;      // true while TotalMix does the mixing (Windows, macOS): WhiskerMix's own mix is silent
    std::function<void()> onWorkspaceLoaded;        // the hardware mixer resends everything
    void paint(juce::Graphics& g) override {
        if (chromeless) { g.fillAll(mock::tc(0xff2a2c31)); return; }
        g.fillAll(col::bg);
        // cat head logo + title
        auto lg = juce::Rectangle<float>(10, 4, 30, 28);
        wmlogo::draw(g, lg);
        g.setColour(col::text); g.setFont(mock::font(mock::fs(17.0f))); g.drawText("WHISKERMIX", 48, 4, 130, 28, juce::Justification::centredLeft);
    }
    void resized() override {
        auto r = getLocalBounds();
        if (chromeless) { tabs.setBounds(r); return; }
        auto bar = r.removeFromTop(38).reduced(4); bar.removeFromLeft(180);
        for (auto* b : {&undoB, &redoB, &addB}) b->setBounds(bar.removeFromLeft(86).reduced(2));
        bar.removeFromLeft(10); snapBox.setBounds(bar.removeFromLeft(150).reduced(2)); storeB.setBounds(bar.removeFromLeft(64).reduced(2)); recallB.setBounds(bar.removeFromLeft(72).reduced(2));
        bar.removeFromLeft(10);
        for (auto* b : {&saveB, &loadB}) b->setBounds(bar.removeFromLeft(80).reduced(2));
        dfLabel.setBounds(bar.removeFromRight(juce::jmin(360, bar.getWidth())).reduced(2));
        tabs.setBounds(r);
    }
private:
    struct FxPage : juce::Component {
        EqGraph eq; CompGraph comp; juce::TextButton eqOn, compOn, presets; juce::ComboBox target; juce::Label info; int room = -1;   // room = output whose room EQ is shown, -1 = the selected channel
        FxPage() { addAndMakeVisible(eq); addAndMakeVisible(comp); addAndMakeVisible(presets); addAndMakeVisible(target); addAndMakeVisible(info); info.setFont(mock::font(mock::fs(11.0f))); info.setColour(juce::Label::textColourId, mock::mute); info.setJustificationType(juce::Justification::centredRight); presets.setButtonText(juce::CharPointer_UTF8("Presets \xE2\x96\xBE")); }
        void paint(juce::Graphics& g) override { g.fillAll(col::bg); }
        void resized() override {
            auto r = getLocalBounds().reduced(10);
            auto top = r.removeFromTop(28);
            eqOn.setBounds(top.removeFromLeft(70).reduced(2)); compOn.setBounds(top.removeFromLeft(70).reduced(2)); presets.setBounds(top.removeFromLeft(90).reduced(2)); target.setBounds(top.removeFromLeft(210).reduced(2)); info.setBounds(top.reduced(4, 2));
            compOn.setVisible(room < 0); comp.setVisible(room < 0);
            eq.setBounds(room < 0 ? r.removeFromLeft(r.getWidth() * 3 / 5) : r); comp.setBounds(r.reduced(10, 0));
        }
    } fxPage;

    // What the FX page edits: the selected channel, or the room EQ of an output.
    wm::mixer::Bus* roomBus() { return fxPage.room >= 0 && fxPage.room < int(mx.state().buses.size()) ? &mx.state().buses[size_t(fxPage.room)] : nullptr; }
    wm::engine::FxParams& fxShown() { auto* b = roomBus(); return b ? b->room : fx(); }
    void fillFxTarget() {
        auto& t = fxPage.target; t.clear(juce::dontSendNotification); t.addItem("Channel: " + juce::String(mx.state().channels[size_t(mixerView.selectedChannel)].name), 1);
        for (int b = 0; b < int(mx.state().buses.size()); ++b) t.addItem("Room EQ: " + juce::String(mx.state().buses[size_t(b)].name), b + 2);
        if (!roomBus()) fxPage.room = -1; t.setSelectedId(fxPage.room + 2, juce::dontSendNotification);
    }
    wm::engine::FxParams& fx() { return mx.state().channels[size_t(mixerView.selectedChannel)].fx; }
    void syncFx() { fillFxTarget(); fxPage.eq.title = roomBus() ? "ROOM EQ, left and right alike" : "EQ, 4 bands + low cut (double-click: low cut, wheel: Q)"; fxPage.eqOn.setToggleState(fxShown().eqOn, juce::dontSendNotification); fxPage.compOn.setToggleState(fx().compOn, juce::dontSendNotification); }
    static std::string fxSig(const wm::engine::FxParams& p) {
        std::ostringstream o;
        o << p.eqOn << p.compOn << ',' << p.lowCutHz << ',' << p.lowGain << ',' << p.lowFreq << ',' << p.midGain << ',' << p.midFreq << ',' << p.midQ
          << ',' << p.highGain << ',' << p.highFreq << ',' << p.threshDb << ',' << p.ratio << ',' << p.attackMs << ',' << p.releaseMs << ',' << p.makeupDb;
        return o.str();
    }
    std::string sig() const {
        std::string s = wm::mixer::toJson(mx.state(), rt);
        for (auto& c : mx.state().channels) s += fxSig(c.fx) + ';';
        for (auto& b : mx.state().buses) s += std::to_string(b.reverbOn) + std::to_string(b.delayOn) + std::to_string(int(b.reverb.type)) +
            std::to_string(b.reverb.p.decay) + std::to_string(b.reverb.p.dampHz) + std::to_string(b.reverb.p.preDelayMs) + std::to_string(b.reverb.p.size) +
            std::to_string(b.reverb.p.modDepth) + std::to_string(b.reverb.p.color) + std::to_string(b.reverb.shimmerSemis) + std::to_string(b.reverb.shimmerAmount) + std::to_string(b.reverb.shimmer2Semis) + std::to_string(b.reverb.shimmer2Amount) + std::to_string(b.reverb.wetHpHz) + std::to_string(b.reverb.wetLpHz) + std::to_string(b.reverb.mix) +
            std::to_string(b.delay.timeMs) + std::to_string(b.delay.feedback) + std::to_string(b.delay.shiftSemis) + std::to_string(b.delay.dampHz) +
            std::to_string(b.delay.shimmerAmount) + std::to_string(b.delay.mix) + ';';
        return s;
    }
    wm::mixer::Workspace current() const { return {mx.state(), rt}; }
    // A hardware output pair that has no strip yet (for example ADAT 17/18) gets one when it is assigned (Main out, Phones ...).
    int addOutputPair(int hw) {
        if (int(mx.state().buses.size()) >= int(wm::engine::kMaxBuses)) return -1;
        // hw < 0: a software output (for example the HDMI sink of the graphics card); it gets PipeWire ports to link to that sink
        const std::string n = hw < 0 ? "System out" : hw >= 32 ? "PH" : "ADAT " + std::to_string(hw + 1) + "/" + std::to_string(hw + 2);
        mx.addBus(n, hw, true); mx.state().buses.back().volumeDb = wm::mixer::kNewOutputDb; rt.addOutput(); ensurePorts();
        eng.sync(); settingsView.rebuild();
        return int(mx.state().buses.size()) - 1;
    }
    // Clock master setting: when Clock master, Sample rate or the Pulse's Digiface input changes, set both units. The first call after start only
    // records the setting (nothing is sent at start). Order: the new master is set first, then the follower, so there is never no master.
    // Exactly one unit may make the clock. Two clocks drift apart and the sound drops out every few seconds.
    juce::String clockWarning() const {
        const int p = pulse.leadsClock(); const std::string d = wmalsa::digifaceClockState(settingsView.isShowing() && settingsView.currentSection() == 3); if (d.empty() || p < 0) return {};
        const bool own = d.find("clock Internal") != std::string::npos;
        if (own && p == 1) return "Digiface and Pulse both lead, sound will cut: click Clock master";
        if (!own && p == 0) return "Digiface and Pulse both follow, nobody leads: click Clock master";
        return {};
    }
    void applyClock() {
        auto& st = wm::mixer::settings();
        static const int rates[] = {44100, 48000, 88200, 96000, 176400, 192000};
        const int master = int(st.getOpt("clkMaster", 0) + 0.5f), hz = rates[juce::jlimit(0, 5, int(st.getOpt("rate", 1) + 0.5f))], port = 1 + juce::jlimit(0, 3, int(st.getOpt("clkPort", 0) + 0.5f));
        const int key = master * 10000000 + port * 1000000 + hz;
        const bool click = settingsView.takeClockClick();   // a click always counts, also the first one after the start
        if (lastClockKey < 0 && !click) { lastClockKey = key; return; }
        if (key == lastClockKey && !click) return;
        lastClockKey = key;
        const auto plan = wm::routing::planClock(wm::routing::masterFromOpt(float(master)), hz, port);
        if (!plan.ok) { clockNote = juce::String(plan.note); return; }
        const bool pulseLeads = plan.digifaceSyncSource != 0;
        bool pulseSent = false;
        if (pulseLeads) pulseSent = pulse.applyClockPlan(plan);          // the Pulse becomes master first
        const juce::String dig = setDigifaceClock(plan.digifaceSyncSource);
        if (!pulseLeads) pulseSent = pulse.applyClockPlan(plan);         // the Digiface is master, then the Pulse follows ADAT
        clockNote = dig + (pulseSent ? "; Pulse set" : "; Pulse not connected (set it on the Pulse page)");
    }
public:
    // The Digiface was just plugged in, or WhiskerMix just started: it may have forgotten its clock source, so give it the one you chose.
    void restoreClock() {
        auto& st = wm::mixer::settings();
        const int want = wm::routing::syncSourceToRestore(st.opt.count("clkMaster") > 0, wm::routing::masterFromOpt(st.getOpt("clkMaster", 0)), 1 + juce::jlimit(0, 3, int(st.getOpt("clkPort", 0) + 0.5f)), wmalsa::digifaceSyncSource());
        if (want >= 0) clockNote = setDigifaceClock(want) + " (your choice, set again)";
    }
private:
    // Sets the Digiface clock source through ALSA (Linux). Returns a short result for the Settings note.
    juce::String setDigifaceClock(int syncSource) { return juce::String(wmalsa::setDigifaceSyncSource(syncSource)); }
    // A 5.1 output (front FL/FR, FC/LFE, SL/SR): three software buses, the last two follow the first. Returns the front bus index, or -1.
    int addSurroundOutput() {
        if (int(mx.state().buses.size()) + 3 > int(wm::engine::kMaxBuses)) return -1;
        const int front = int(mx.state().buses.size());
        for (int k = 0; k < 3; ++k) { mx.addBus(wm::mixer::kSurroundNames[k], -1, true, k ? front : -1); mx.state().buses.back().volumeDb = wm::mixer::kNewOutputDb; rt.addOutput(); }
        ensurePorts();
        eng.sync(); settingsView.rebuild();
        return front;
    }
    void addChannel() {
        if (mx.state().channels.size() >= wm::engine::kMaxChannels) return;
        mx.addChannel(); rt.addInput();
        ensurePorts();   // app tells PipeWire to add a port
        rt.set(int(mx.state().channels.size()) - 1, 0, 0.0f);   // to bus 1
        eng.sync();
        mixerView.refreshAll(); settingsView.rebuild(); resized();
    }
    // Every channel and bus needs its audio ports. After anything that can bring in more of them (load, undo, snapshot recall, Assign) this adds the
    // missing ones, so an output added earlier (for example System out for HDMI) has its ports again after a restart.
    void ensurePorts() {
        for (; portsIn < int(mx.state().channels.size()); ++portsIn) if (onChannelAdded) onChannelAdded(mx.state().channels[size_t(portsIn)].name);
        for (; portsBus < int(mx.state().buses.size()); ++portsBus) if (onBusAdded) onBusAdded(mx.state().buses[size_t(portsBus)].name);
    }
    void apply(const wm::mixer::Workspace& w) { mx.state() = w.state; rt = w.routing; rt.resize(int(mx.state().channels.size()), int(mx.state().buses.size())); ensurePorts(); last = sig(); mixerView.refreshAll(); settingsView.rebuild(); reverb.refresh(); syncFx(); fxPage.repaint(); }
    void timerCallback() override {
        mx.state().fn.dawMode = wm::mixer::settings().getOpt("opMode", 0) > 0.5f;
        eng.sync();   // hand the latest edits to the audio thread
        {   // commands from tools/wm-monitor (the pipe) and from mapped keys (key listener): monitor select, volume, mute, dim, link
            // Settings, Volume keys: step and fine step (Shift) in dB, snap to whole steps, the pop-up (ideas from totalmix-volume-control)
            auto& vs = wm::mixer::settings();
            const float stepDb = juce::jlimit(0.5f, 6.0f, vs.getOpt("volStep", 2)), fineDb = juce::jlimit(0.25f, 3.0f, vs.getOpt("volFine", 1));
            const bool snap = vs.getOpt("volSnap", 1) > 0.5f, popup = vs.getOpt("volPopup", 1) > 0.5f, muteIsDim = vs.getOpt("muteKey", 0) > 0.5f;
            auto run = [&](const std::string& line) {
                wm::mixer::ParsedMonitorCmd pc;
                if (!wm::mixer::parseMonitorCmd(line, pc)) return;
                const float step = pc.step == wm::mixer::ParsedMonitorCmd::Given ? pc.stepDb : pc.step == wm::mixer::ParsedMonitorCmd::Fine ? fineDb : stepDb;
                if (!wm::mixer::applyMonitorCmd(mx.state(), pc.cmd, step, snap)) return;
                eng.sync(); mixerView.refreshAll();
                using MC = wm::mixer::MonitorCmd;
                const bool shows = pc.cmd == MC::VolumeUp || pc.cmd == MC::VolumeDown || pc.cmd == MC::MuteToggle || pc.cmd == MC::DimToggle || pc.cmd == MC::Recall
                    || pc.cmd == MC::Next || pc.cmd == MC::Prev || pc.cmd == MC::SelectA || pc.cmd == MC::SelectB || pc.cmd == MC::SelectC || pc.cmd == MC::SelectD;
                if (popup && shows) showVolumePopup();
            };
            for (const auto& line : control.poll()) { if (line == "show") { if (onShowWindow) onShowWindow(); } else if (line == "quit") juce::JUCEApplicationBase::getInstance()->systemRequestedQuit(); else run(line); }
            if (keyScan % 50 == 25) { settingsView.refreshScreens(); if (loaded && shown51 && !surroundOn()) surroundOff(); }
            if (keyScan++ % 150 == 0) keys.openDevices();   // every five seconds: find keyboards that appeared
            const bool desktopVolKeys = wm::mixer::settings().getOpt("rcVolKeys", 0) > 0.5f;   // Settings: volume keys belong to the desktop
            for (const auto& line : keys.poll()) {
                wm::mixer::ParsedMonitorCmd pc;
                if (desktopVolKeys && wm::mixer::parseMonitorCmd(line, pc) && (pc.cmd == wm::mixer::MonitorCmd::VolumeUp || pc.cmd == wm::mixer::MonitorCmd::VolumeDown || pc.cmd == wm::mixer::MonitorCmd::MuteToggle)) continue;
                run(muteIsDim && line == "mute" ? std::string("dim") : line);   // Settings, "Mute key": Dim, as in totalmix-volume-control
            }
        }
        {   // MIDI remotes: ports from the gear menu, looked for every second so a replugged controller comes back
            auto& s = wm::mixer::settings(); const bool on = s.getOpt("rcMidi", 0) > 0.5f, mackie = s.getOpt("rcMackie", 1) > 0.5f; bool changed = false;
            for (int k = 0; k < kRemotes; ++k) {
                const std::string inPort = remoteIn(k), outPort = s.getStr("rcOut" + std::to_string(k + 1)); const bool want = on && !inPort.empty();
                if (ticks % 30 == 0) { if (want) remote[k].open(inPort); else if (remote[k].isOpen()) remote[k].close(); if (remote[k].openOut(want && mackie ? outPort : std::string())) surf[k].clear(); }
                surf[k].fullDisplay = s.getOpt("rcLcd", 1) > 0.5f;
                for (const auto& m : remote[k].poll()) {
                    if (!want) break;
                    const auto r = mackie ? surf[k].handle(mx.state(), rt, mixerView.submixBus(), m.data(), 3, &mixerView.masterMemory()) : wm::mixer::handleRemoteMidi(mx.state(), rt, mixerView.submixBus(), m.data(), 3, &mixerView.masterMemory());
                    changed = changed || r.changed;
                    if (surf[k].selected >= 0) { mixerView.select(surf[k].selected); surf[k].selected = -1; }
                    if (r.submixBus >= 0) mixerView.remoteSelectSubmix(r.submixBus);
                    if (r.snapshot >= 0) { const auto names = mx.snapshotNames(); if (r.snapshot < int(names.size())) recallSnap(names[size_t(r.snapshot)]); }
                }
                if (want && mackie && remote[k].outOpen()) {
                    wm::mixer::MackieLevels lv; const bool meters = ticks % 3 == 0;   // meters ten times a second, the rest as soon as it changes
                    if (meters) { for (int c = 0; c < int(mx.state().channels.size()); ++c) lv.in.push_back(levelOf(false, c)); for (int b = 0; b < int(mx.state().buses.size()); ++b) lv.out.push_back(levelOf(true, b)); }
                    for (const auto& m : surf[k].feedback(mx.state(), rt, mixerView.submixBus(), mixerView.selectedChannel, meters ? &lv : nullptr)) remote[k].send(m);
                }
            }
            if (changed) { eng.sync(); mixerView.refreshValues(); }
        }
        {   // OSC remote control: listen on the port from Settings while OSC is on
            auto& s = wm::mixer::settings(); const bool want = s.getOpt("rcOsc", 0) > 0.5f; const int port = juce::jlimit(1024, 65535, int(s.getOpt("oscPort", 7001) + 0.5f));
            if (ticks % 30 == 0) { if (want) oscIn.open(port); else if (oscIn.isOpen()) oscIn.close(); }
            bool changed = false;
            for (const auto& m : oscIn.poll()) {
                if (!want) break;
                const auto g = wm::mixer::applyGlobalOsc(mx.state(), rt, m);   // "Global OSC" remotes (TotalMix FX 2.1 addressing): one address per fader
                if (g.known) {
                    changed = changed || g.changed; if (!oscGlobal || g.wantsAll) { oscGlobal = true; oscGlobalSent.clear(); }
                    if (g.snapshot >= 0 && g.snapshot < 5) quickSlot(g.snapshot, false);
                    if (g.undo) doUndo(); if (g.redo) doRedo();
                    continue;
                }
                if (oscGlobal) { oscGlobal = false; oscFbCache.clear(); }   // the remote speaks the classic table after all
                const auto r = wm::mixer::handleRemoteOsc(mx.state(), rt, oscCtx, mixerView.submixBus(), m, &mixerView.masterMemory());
                changed = changed || r.changed;
                if (r.submixBus >= 0) mixerView.remoteSelectSubmix(r.submixBus);
                if (r.undo) doUndo(); if (r.redo) doRedo();
            }
            if (changed) { eng.sync(); mixerView.refreshValues(); }
            // OSC feedback: ten times a second, what changed goes back to the device that sent last; everything again every 5 s, after a bank,
            // row or submix change and when another device takes over (Settings, OSC feedback and OSC port out)
            if (want && oscIn.isOpen() && s.getOpt("oscFb", 1) > 0.5f && ticks % 3 == 0) {
                const juce::String ip = oscIn.remoteIp(); const int sub = mixerView.submixBus();
                if (ip != oscFbIp || oscCtx.row != oscFbRow || oscCtx.bankStart != oscFbBank || sub != oscFbSub || ticks % 150 == 0) { oscFbCache.clear(); oscFbIp = ip; oscFbRow = oscCtx.row; oscFbBank = oscCtx.bankStart; oscFbSub = sub; }
                if (ip.isNotEmpty()) {
                    std::vector<wm::mixer::OscOut> msgs;
                    if (oscGlobal) {
                        if (oscGlobalSent.empty() || ticks % 150 == 0) msgs = wm::mixer::globalOscNames(mx.state());
                        for (auto& x : wm::mixer::globalOscChanges(wm::mixer::globalOscParams(mx.state(), rt), oscGlobalSent)) msgs.push_back(std::move(x));
                        if (s.getOpt("oscLevels", 0) > 0.5f) addGlobalLevels(msgs);
                        if (ticks % 30 == 0) { wm::mixer::OscOut o; o.address = "/status/connection"; o.f = 1; msgs.push_back(o); }
                    } else {
                        auto all = wm::mixer::oscFeedback(mx.state(), rt, oscCtx, sub);
                        if (s.getOpt("oscLevels", 0) > 0.5f) for (auto& x : wm::mixer::oscLevels(mx.state(), oscCtx, [this](bool b, int i, int side) { return levelOf(b, i, side); })) all.push_back(std::move(x));
                        msgs = oscFbCache.changed(all);
                    }
                    if (!msgs.empty()) oscIn.send(juce::jlimit(1024, 65535, int(s.getOpt("oscPortOut", 9001) + 0.5f)), wm::mixer::encodeOscBundles(msgs));
                }
            }
        }
        tickLink(); tickWeb(); mixerView.setRefState(eng.refTrack.on.load());
        if (++ticks >= 1800) ticks = 0;
        if (ticks % 30 == 0 && wm::mixer::settings().autosave) saveIfChanged();   // a change is on disk within a second
        if (ticks % 15 == 0) { settingsView.devicesChanged(); settingsView.repaint(); }
        if (ticks % 15 == 0 && fxPage.isShowing()) {   // what the effects cost
            const float ms = wm::engine::chainLatencyMs(mx.state().channels[size_t(mixerView.selectedChannel)].chain);
            const juce::String t = juce::String(ms, 1) + " ms added by this channel's FX, mixer uses " + juce::String(eng.cpuLoad() * 100.0f, 1) + "% of a block"; if (t != fxPage.info.getText()) fxPage.info.setText(t, juce::dontSendNotification);
        }
        if (ticks % 15 == 0) mixerView.syncNoiseButton();   // the noise switches itself off after five minutes
        if (ticks % 15 == 0 && digifaceStatus) { auto t = juce::String(digifaceStatus()); if (t != dfLabel.getText()) dfLabel.setText(t, juce::dontSendNotification); }
        // Commit an undo step once the user lets go (no drag in progress) and the state differs from the last commit.
        if (juce::Desktop::getInstance().getMainMouseSource().isDragging()) return;
        if (sig() != last) { undo.push(lastWs); last = sig(); }
        lastWs = current();
        undoB.setEnabled(undo.canUndo()); redoB.setEnabled(undo.canRedo());
    }
    // App data folder: settings.json, midi.json, autosave.wmix
    static juce::File dataDir() {
        auto d = wmui::dataFolder();
        d.createDirectory(); return d;
    }
    void loadPrefs() {
        auto f = dataDir().getChildFile("settings.json"); if (f.existsAsFile()) wm::mixer::settings().fromJson(f.loadFileAsString().toStdString());
        auto h = dataDir().getChildFile("midi.json"); if (h.existsAsFile()) hub.fromJson(h.loadFileAsString().toStdString());
    }
    void savePrefs() { const juce::String t(wm::mixer::settings().toJson()); dataDir().getChildFile("settings.json").replaceWithText(t); SafeCopy::write("settings.json", t); }
    void saveHub() { const juce::String t(hub.toJson()); dataDir().getChildFile("midi.json").replaceWithText(t); SafeCopy::write("midi.json", t); }
    void applyPrefs() {
        if (wm::mixer::settings().tooltips) { if (!tipWin) tipWin = std::make_unique<juce::TooltipWindow>(this, 1000); }
        else tipWin.reset();
        settingsView.syncSettings();
    }
    // Snapshots: named copies of the whole mixer state, kept in the app data folder (snapshots/<name>.json).
    static juce::File snapDir() { auto d = dataDir().getChildFile("snapshots"); d.createDirectory(); return d; }
    static juce::String cleanName(juce::String n) { return n.retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-").trim().substring(0, 32); }
    void refreshSnaps(const juce::String& select) {
        snapBox.clear(juce::dontSendNotification); int id = 1, sel = 0;
        mixerView.refreshSnaps();
        for (auto& n : mx.snapshotNames()) { snapBox.addItem(n, id); if (juce::String(n) == select) sel = id; ++id; }
        if (sel) snapBox.setSelectedId(sel, juce::dontSendNotification); else snapBox.setText(select, juce::dontSendNotification);
    }
    void storeSnap() {
        auto n = cleanName(snapBox.getText()); if (n.isEmpty()) n = "Snap " + juce::String(int(mx.snapshotNames().size()) + 1);
        writeSnap(n); refreshSnaps(n);
    }
    void writeSnap(const juce::String& n) {
        mx.store(n.toStdString(), rt);
        snapDir().getChildFile(n + ".json").replaceWithText(juce::String(wm::mixer::toJson(mx.state(), rt))); SafeCopy::snapshots();
    }
    void editSnap(int what, const std::string& name, const std::string& to) {
        const auto file = snapDir().getChildFile(juce::String(name) + ".json");
        if (what == 1) writeSnap(juce::String(name));
        else if (what == 2) { const auto n = cleanName(juce::String(to)); if (n.isNotEmpty() && mx.renameSnapshot(name, n.toStdString())) file.moveFileTo(snapDir().getChildFile(n + ".json")); }
        else if (what == 3 && mx.eraseSnapshot(name)) file.deleteFile();
        SafeCopy::snapshots();
        refreshSnaps("");
    }
    void recallSnap(const std::string& name) {
        auto before = current();
        const auto keepFn = mx.state().fn; std::map<std::string, float> monVol; if (wm::mixer::settings().getOpt("snapKeepMain", 0) > 0.5f) for (int b : wm::mixer::monitorBuses(mx.state())) monVol[mx.state().buses[size_t(b)].name] = mx.state().buses[size_t(b)].volumeDb;
        const auto keepGroups = mx.state().groups;   // Settings, "Load groups with snapshot" off (TotalMix default): groups stay
        if (mx.recall(name, rt)) {
            mx.state().fn.dawMode = keepFn.dawMode; mx.state().fn.pfl = keepFn.pfl; mx.state().fn.monitorCapDb = keepFn.monitorCapDb;   // app settings, not part of a mix
            for (auto& b : mx.state().buses) { auto it = monVol.find(b.name); if (it != monVol.end()) b.volumeDb = it->second; }   // Settings: snapshots do not change the monitor volumes
            if (wm::mixer::settings().getOpt("snapGroups", 0) < 0.5f) { mx.state().groups = keepGroups; wm::mixer::sanitizeGroups(mx.state()); }
            rt.resize(int(mx.state().channels.size()), int(mx.state().buses.size())); ensurePorts();
            undo.push(before); last = sig(); mixerView.refreshAll(); settingsView.rebuild(); reverb.refresh(); syncFx(); fxPage.repaint();
        }
    }
    void loadSnaps() {
        auto keep = mx.state(); const auto keepRt = rt;
        for (auto& f : snapDir().findChildFiles(juce::File::findFiles, false, "*.json")) {
            const auto text = f.loadFileAsString().toStdString(), n = f.getFileNameWithoutExtension().toStdString();
            wm::mixer::State st; wm::mixer::RoutingMatrix r(1, 1);
            if (text.find("\"routing\"") != std::string::npos && wm::mixer::fromJson(text, st, r)) { mx.state() = st; mx.store(n, r); }
            else if (wm::mixer::fromJson(text, st)) { mx.state() = st; mx.store(n); }   // written before 0.6: no routing in it
        }
        mx.state() = keep; refreshSnaps("");
    }
    void autosave() {
        saved = wm::mixer::toJson(mx.state(), rt); const juce::String t(saved); const bool a = dataDir().getChildFile("autosave.wmix").replaceWithText(t), b = SafeCopy::write("autosave.wmix", t);
        savedNote = !a && !b ? juce::String("NOT saved: WhiskerMix cannot write to ") + dataDir().getFullPathName() : juce::String("saved at ") + juce::Time::getCurrentTime().toString(false, true, true, true) + (a && b ? ", with a second copy" : ", one copy only");
    }
    // Not before the autosave was read: a window that closes at once must not write the start layout over your mix.
    void saveIfChanged() { if (loaded && wm::mixer::toJson(mx.state(), rt) != saved) autosave(); }
    void loadAutosave() {
        if (!wm::mixer::settings().loadAutosaveOnStart) return;
        // The second copy is there for a file that cannot be read. That file is kept beside it, never written over by the start layout.
        const auto f = dataDir().getChildFile("autosave.wmix"), second = SafeCopy::folder().getChildFile("autosave.wmix");
        const bool ok = readMix(f); startNote("mix: " + juce::String(f.existsAsFile() ? juce::String(f.getSize()) + " bytes, " + (ok ? "read" : "could not be read") : juce::String("no file")));
        if (ok || !f.existsAsFile()) { savedNote = ok ? "opened where you left it" : "nothing saved yet"; return; }
        f.copyFileTo(dataDir().getChildFile("autosave-damaged.wmix")); const bool two = readMix(second); startNote(juce::String("second copy: ") + (two ? "read" : "not usable")); savedNote = two ? "opened from the second copy" : "the saved mix could not be read; kept as autosave-damaged.wmix";
    }
    bool readMix(const juce::File& f) {
        if (!f.existsAsFile()) return false;
        wm::mixer::State s = mx.state(); wm::mixer::RoutingMatrix keep = rt;
        if (!wm::mixer::fromJson(f.loadFileAsString().toStdString(), s, rt)) { rt = keep; return false; }
        apply({s, rt});   // apply() adds the audio ports of channels and buses the file brings in
        eng.sync(); midi.refresh(); return true;
    }
    void save() {
        chooser = std::make_unique<juce::FileChooser>("Save workspace", juce::File(), "*.wmix");
        dialogOpen() = true; chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& c) { dialogOpen() = false;
            auto f = c.getResult(); if (f != juce::File()) f.replaceWithText(wm::mixer::toJson(mx.state(), rt)); });
    }
    void load() {
        chooser = std::make_unique<juce::FileChooser>("Load workspace", juce::File(), "*.wmix");
        dialogOpen() = true; chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& c) { dialogOpen() = false;
            auto f = c.getResult(); if (!f.existsAsFile()) return;
            wm::mixer::State s = mx.state(); wm::mixer::RoutingMatrix keep = rt;
            if (wm::mixer::fromJson(f.loadFileAsString().toStdString(), s, rt)) { undo.push(current()); apply({s, rt}); if (onWorkspaceLoaded) onWorkspaceLoaded(); } });
    }
    static constexpr int kRemotes = 4;
    static std::string remoteIn(int k) { auto& s = wm::mixer::settings(); return k == 0 ? s.rcMidiIn : s.getStr("rcIn" + std::to_string(k + 1)); }
    float levelOf(bool bus, int i, int side) {
        float pk[2], rm[2]; float v = bus ? eng.outputPeakDb(i * 2 + side) : eng.inputPeakDb(i, side);
        if (mixerView.hwMeter && mixerView.hwMeter(bus, i, pk, rm)) v = juce::jmax(v, pk[side]);
        return v;
    }
    float levelOf(bool bus, int i) { return juce::jmax(levelOf(bus, i, 0), levelOf(bus, i, 1)); }
    // ---- WhiskerMix as a remote of TotalMix (Windows, macOS; see mixer/GlobalOsc.h)
    bool linkOn() const { return peer.state() != wm::mixer::TotalMixPeer::State_::Off; }
    juce::String linkText() const {
        using S = wm::mixer::TotalMixPeer::State_;
        switch (peer.state()) {
            case S::Off: return linkErr.isEmpty() ? juce::String("off") : linkErr;
            case S::Waiting: return "waiting for TotalMix";
            case S::Reading: return "reading the mix";
            case S::Lost: return "no answer, TotalMix closed?";
            default: break;
        }
        if (!peer.info().connected) return "TotalMix runs, no interface connected";
        const auto odd = peer.pairMismatches(mx.state());
        if (!odd.empty()) { juce::String t = "linked, but stereo / mono differs on "; for (size_t i = 0; i < odd.size() && i < 3; ++i) t << (i ? ", " : "") << odd[i]; if (odd.size() > 3) t << " and " << int(odd.size() - 3) << " more"; return t; }
        return "linked" + (peer.device().empty() ? juce::String() : " (" + juce::String(peer.device()) + ")") + (peer.hasLevels() ? juce::String() : juce::String(", no levels (Send Level Messages)"));
    }
    bool linkMeter(bool bus, int i, float* pk, float* rms) const {
        const auto& st = mx.state(); int hw = -1, group = 2; bool two = false;
        if (bus) { if (i >= int(st.buses.size())) return false; hw = st.buses[size_t(i)].hwFirst; two = st.buses[size_t(i)].stereo; }
        else { if (i >= int(st.channels.size())) return false; const auto& c = st.channels[size_t(i)]; hw = c.hwFirst; two = c.stereoLinked; group = c.playback ? 1 : 0; }
        if (hw < 0) return false;
        bool any = false;
        for (int k = 0; k < 2; ++k) { float db = -120.0f; any = peer.level(group, hw + (two ? k : 0), db) || any; pk[k] = db; rms[k] = db; }   // TotalMix sends peaks only
        return any;
    }
    void tickLink() {
#ifdef WM_JUCE_AUDIO
        auto& s = wm::mixer::settings(); const bool want = s.getOpt("tmLink", 0) > 0.5f; const auto now = juce::Time::getMillisecondCounter();
        const int in = juce::jlimit(1024, 65535, int(s.getOpt("tmIn", 9002) + 0.5f)), out = juce::jlimit(1024, 65535, int(s.getOpt("tmOut", 7002) + 0.5f));
        if (!want) { if (linkOn()) { peer.stop(); tmSock.close(); if (onHardwareMixes) onHardwareMixes(false); } linkErr = {}; return; }
        if (!linkOn() || tmSock.port() != in) {
            if (linkOn()) peer.stop();
            if (ticks % 30 != 0) return;
            if (!tmSock.open(in, true)) { linkErr = "port " + juce::String(in) + " is taken"; return; }
            linkErr = {}; writeSnap("Before TotalMix"); refreshSnaps(""); undo.push(current()); peer.start(now); if (onHardwareMixes) onHardwareMixes(true);
        }
        bool changed = false;
        for (const auto& m : tmSock.poll()) changed = peer.onMessage(mx.state(), rt, m, now) || changed;
        const auto msgs = peer.tick(mx.state(), rt, now, changed);
        if (!msgs.empty()) { std::vector<std::vector<uint8_t>> packets; for (const auto& m : msgs) packets.push_back(wm::mixer::encodeOscMessage(m)); tmSock.sendTo("127.0.0.1", out, packets); }
        if (changed) { eng.sync(); mixerView.refreshValues(); routing.repaint(); }
        if (ticks % 30 == 0) mixerView.syncTmSnaps();
        if (ticks % 30 == 0 && s.getOpt("tmNames", 0) > 0.5f && peer.takeNames(mx.state()) > 0) mixerView.refreshAll();
#endif
    }
    void addGlobalLevels(std::vector<wm::mixer::OscOut>& msgs) {
        auto add = [&](const char* g, int hw, float db) { wm::mixer::OscOut o; o.address = std::string("/level/") + g + "/" + std::to_string(hw); o.f = std::round(db * 10.0f) / 10.0f; msgs.push_back(o); };
        for (int c = 0; c < int(mx.state().channels.size()); ++c) { const auto& ch = mx.state().channels[size_t(c)]; if (ch.hwFirst >= 0) for (int k = 0; k < (ch.stereoLinked ? 2 : 1); ++k) add(ch.playback ? "pb" : "in", ch.hwFirst + k, levelOf(false, c, k)); }
        for (int b = 0; b < int(mx.state().buses.size()); ++b) { const auto& bu = mx.state().buses[size_t(b)]; if (bu.hwFirst >= 0) for (int k = 0; k < (bu.stereo ? 2 : 1); ++k) add("out", bu.hwFirst + k, levelOf(true, b, k)); }
    }
    wm::mixer::TotalMixPeer peer; RemoteOscIn tmSock; juce::String linkErr;
    bool oscGlobal = false; wm::mixer::OscMap oscGlobalSent;
    // ---- phone remote
    static int webPort() { return juce::jlimit(1024, 65535, int(wm::mixer::settings().getOpt("webPort", 8087) + 0.5f)); }
    std::string webCode() {
        auto& s = wm::mixer::settings(); auto c = s.getStr("webCode");
        if (c.size() != 6) { juce::Random r; r.setSeedRandomly(); c = juce::String(r.nextInt(900000) + 100000).toStdString(); s.setStr("webCode", c); savePrefs(); }
        return c;
    }
    void tickWeb() {
        const bool want = wm::mixer::settings().getOpt("webOn", 0) > 0.5f;
        if (ticks % 30 == 0) { if (want) web.open(webPort(), webCode()); else if (web.isOpen()) web.close(); }
        if (!web.isOpen()) return;
        bool changed = false;
        for (const auto& l : web.poll()) { const auto r = wm::mixer::webCommand(mx.state(), rt, l); changed = changed || r.changed; if (!r.snapshot.empty()) for (auto& n : mx.snapshotNames()) if (n == r.snapshot) { recallSnap(n); break; } }
        if (changed) { eng.sync(); mixerView.refreshValues(); }
        if (web.wanted() && ticks % 4 == 0) web.setState(wm::mixer::webState(mx.state(), rt, mx.snapshotNames(), mixerView.deviceStatus ? mixerView.deviceStatus() : std::string(), [this](bool b, int i) { return levelOf(b, i); }));
    }
    WebRemoteServer web;
    // ---- reference track
    void refClick(bool menu) {
        if (!menu && eng.refTrack.loaded()) { eng.refTrack.on = !eng.refTrack.on.load(); return; }
        if (!menu) { loadRef(); return; }
        auto& rf = eng.refTrack; juce::PopupMenu m, lv; const bool has = rf.loaded();
        if (has) m.addSectionHeader(refName + ", " + juce::String(rf.lufs(), 1) + " LUFS, plays at " + juce::String(rf.gainDb(eng.loudness().integrated.load()), 1) + " dB");
        m.addItem(1, has ? "Load another song..." : "Load a song (WAV, AIFF, FLAC, OGG, MP3)..."); m.addItem(2, "Match the loudness of the mix", has, rf.match.load());
        for (int d = 6; d >= -12; d -= 1) lv.addItem(100 - d, (d > 0 ? "+" : "") + juce::String(d) + " dB", true, std::lround(rf.trimDb.load()) == d); m.addSubMenu("Trim", lv, has);
        juce::PopupMenu sk; for (int k = 0; k < 10; ++k) sk.addItem(200 + k, juce::String(k * 10) + " %"); m.addSubMenu("Jump to", sk, has); m.addItem(3, "Remove the song", has);
        if (linkOn()) m.addItem(9, "Not heard while TotalMix does the mixing", false);
        m.showMenuAsync(juce::PopupMenu::Options(), [this, safe = juce::Component::SafePointer<AppView>(this)](int r) {
            if (!safe || r <= 0) return; auto& t = eng.refTrack;
            if (r == 1) loadRef(); else if (r == 2) t.match = !t.match.load(); else if (r == 3) { t.unload(); refName = {}; } else if (r >= 200) t.seek(float(r - 200) * 0.1f); else if (r >= 90) t.trimDb = float(100 - r); });
    }
    void loadRef() {
        chooser = std::make_unique<juce::FileChooser>("Load a reference song", juce::File::getSpecialLocation(juce::File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        dialogOpen() = true; chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& c) { dialogOpen() = false;
            const auto f = c.getResult(); if (!f.existsAsFile()) return;
            const auto err = wmref::load(f, eng.refTrack, double(eng.sampleRate()));
            if (err.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Reference track", err); else { refName = f.getFileNameWithoutExtension(); eng.refTrack.on = true; } });
    }
    juce::String refName;
    wm::mixer::MackieSurface surf[kRemotes];
    RemoteMidiIn remote[kRemotes];   // MIDI remote control input (TotalMix 22.5 notes and CCs)
    RemoteOscIn oscIn;     // OSC remote control (RME's TotalMix OSC table), with feedback to the last remote
    wm::mixer::OscContext oscCtx;
    wm::mixer::OscFeedbackCache oscFbCache; juce::String oscFbIp; int oscFbRow = -1, oscFbBank = -1, oscFbSub = -2;   // what the OSC remote was last sent
    VolumePopup volPopup;   // volume shown in the screen corner after a volume key, Mute or Dim
    void showVolumePopup() {
        const auto& st = mx.state(); const auto v = wm::mixer::monitorBuses(st);
        if (v.empty()) return;
        const auto& b = st.buses[size_t(v[size_t(wm::mixer::monitorSelected(st))])];
        volPopup.show(juce::String(b.name), b.volumeDb, b.dim, b.mute);
    }
    wmkeys::KeyListener keys{wmkeys::loadKeyMap()};   // mapped keys (volume keys by default; ~/.config/whiskermix/keys.conf changes them)
    int keyScan = 0;
    int fxSub = 0;   // FX tab part: 0 channel FX, 1 reverb and echo
    int portsIn = 0, portsBus = 0;   // how many channel and bus port sets were asked for so far
    int lastClockKey = -1; juce::String clockNote;   // clock master setting last applied, and what happened
    std::string saved; juce::String savedNote; bool loaded = false;   // the autosave as it is on disk; true once it was read at start
    wmctl::ControlFifo control;   // command pipe for keyboard shortcuts (see docs/MANUAL.md, Monitor outputs)
    wm::mixer::Mixer& mx; wm::mixer::RoutingMatrix& rt; MockMixerView mixerView; MockRoutingView routing; ReverbView reverb; wm::engine::AudioEngine& eng;
    wm::mixer::MidiHub hub; MidiView midi; PulseView pulse; PulseHost pulseHost{pulse, pulseVp}; juce::Viewport pulseVp; SettingsView settingsView; std::unique_ptr<juce::TooltipWindow> tipWin; int ticks = 0;
    juce::TabbedComponent tabs{juce::TabbedButtonBar::TabsAtTop};
    juce::TextButton undoB, redoB, addB, storeB, recallB, saveB, loadB; juce::ComboBox snapBox; juce::Label dfLabel;
    bool chromeless = false; int slot = -1; juce::String wsName;
    wm::mixer::WorkspaceUndo undo; wm::mixer::Workspace lastWs; std::string last;
    std::unique_ptr<juce::FileChooser> chooser;
};
}
