// WhiskerMix app (JUCE): wires the mixer, the audio path, the hardware links and the window together.
#include "BinaryData.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <thread>
#include <csignal>
#include "../engine/AudioEngine.h"
#ifdef WM_JUCE_AUDIO
#include "JuceAudio.h"
#else
#include "../pipewire/PipeWireMixer.h"
#include "../pipewire/PipeGraph.h"

#endif
#include "../mixer/StateJson.h"
#include "../mixer/Layout.h"
#include "AppView.h"
#include "MockFrame.h"
#include "AppMenu.h"
#include "Tray.h"
#include "OneCopy.h"
#if defined(__linux__) && !defined(WM_JUCE_AUDIO)
#include "StatusItem.h"
#include "StayOnTop.h"
#include "WindowShape.h"
#include "GlobalMenu.h"
using TrayIcon = wmui::StatusItem;
#else
using TrayIcon = wmui::Tray;
#endif
#include "DigifaceLink.h"
#include "WasapiLoopback.h"
#include "AppCapture.h"

class MainWindow : public juce::DocumentWindow, private juce::Timer {
public:
    // content = the app view; the window shows it inside the mockup frame (wood cheeks, logo, tabs), scaled with the aspect kept.
    MainWindow(wmui::AppView* app, wm::mixer::Mixer& m, bool show) : DocumentWindow("WhiskerMix", wmui::mock::outer, allButtons) {
        setUsingNativeTitleBar(true);
        setIcon(juce::ImageFileFormat::loadFrom(BinaryData::whiskermixicon256_png, BinaryData::whiskermixicon256_pngSize));
        auto* host = new wmui::ScaledHost(*app);
        host->frame.resetSize = [this] { setContentComponentSize(wmui::mock::kW, wmui::mock::kH); };
        host->frame.setSizePercent = [this](int p) { setPercent(p); };
        owned.reset(app); setContentOwned(host, true);
        setResizable(true, true);
        constrainer.win = this; constrainer.setMinimumSize(540, 466);
        setConstrainer(&constrainer);
        setContentComponentSize(wmui::mock::kW, wmui::mock::kH);
        centreWithSize(getWidth(), getHeight());
        const auto last = wm::mixer::settings().getStr("win"); if (!last.empty()) restoreWindowStateFromString(juce::String(last));   // size and place of the last time
#if defined(__linux__) && !defined(WM_JUCE_AUDIO)
        if (!isFullScreen()) shapeNow();   // a stretched window that was remembered comes back in its own shape
        shaping = true; shapeSoon();
#endif
        menus = std::make_unique<wmui::AppMenu>(*app, m, wmui::AppMenu::Hooks{[host] { return host->frame.currentPage(); }, [host] { return host->frame.percent(); }, [this](int p) { setPercent(p); }, [this] { closeButtonPressed(); }});
#if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu(menus.get());
#elif defined(__linux__) && !defined(WM_JUCE_AUDIO)
        global = std::make_unique<wmui::GlobalMenu>(*menus); global->window = this;
#endif
        setVisible(show); startTimer(2000);
    }
    ~MainWindow() override {
#if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu(nullptr);
#elif defined(__linux__) && !defined(WM_JUCE_AUDIO)
        global.reset();
#endif
        menus.reset(); timerCallback(); clearContentComponent(); }
    void timerCallback() override {   // remembers size and place, also when the computer is switched off with WhiskerMix open
        if (isMinimised() || !isVisible()) return;
#if defined(__linux__) && !defined(WM_JUCE_AUDIO)
        if (auto* p = getPeer()) if (wmui::followWindow(*p)) return;
#endif
        const auto w = getWindowStateAsString().toStdString(); if (w != wm::mixer::settings().getStr("win")) { wm::mixer::settings().setStr("win", w); owned->keepPrefs(); }
    }
    // A size in percent, never bigger than the screen; 0 = as big as fits.
    void setPercent(int p) {
        const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect(getBounds()); if (!d) return;
        juce::BorderSize<int> f; if (auto* pe = getPeer()) f = pe->getFrameSize(); if (isFullScreen()) setFullScreen(false);
        const auto a = f.subtractedFrom(d->userArea); const float mx = juce::jmin(float(a.getWidth()) / wmui::mock::kW, float(a.getHeight()) / wmui::mock::kH), s = p <= 0 ? mx : juce::jmin(mx, p / 100.0f);
        setContentComponentSize(juce::roundToInt(wmui::mock::kW * s), juce::roundToInt(wmui::mock::kH * s)); setBounds(getBounds().constrainedWithin(a));
    }
    void keepOnTop(bool on) {
#if defined(__linux__) && !defined(WM_JUCE_AUDIO)
        if (auto* p = getPeer()) if (wmui::stayOnTop(p->getNativeHandle(), on)) return;
#endif
        setAlwaysOnTop(on);
    }
    // The window manager forgets it when a window is hidden, so it is asked again each time the window shows.
    void topSoon() { if (wm::mixer::settings().getOpt("alwaysTop", 0) > 0.5f) juce::Timer::callAfterDelay(400, [safe = juce::Component::SafePointer<MainWindow>(this)] { if (safe && safe->isVisible() && wm::mixer::settings().getOpt("alwaysTop", 0) > 0.5f) safe->keepOnTop(true); }); }
    void visibilityChanged() override {
        juce::DocumentWindow::visibilityChanged(); if (isVisible()) topSoon();
#if defined(__linux__) && !defined(WM_JUCE_AUDIO)
        shapeSoon();
        juce::Timer::callAfterDelay(2500, [safe = juce::Component::SafePointer<MainWindow>(this)] { if (safe) safe->shapeSoon(); });   // JUCE writes its hints once more when it learns the size of the title bar
#endif
    }
#if defined(__linux__) && !defined(WM_JUCE_AUDIO)
    // On Linux the window manager resizes the window and never asks the Shape below, so a resize could make it too narrow for its height. It is told the shape, and what still comes out stretched is put right once it stands still.
    void resized() override { juce::DocumentWindow::resized(); shapeSoon(); }
    void shapeSoon() {
        if (!shaping) return;
        if (auto* p = getPeer()) wmui::keepShape(*p, wmui::mock::kW, wmui::mock::kH);
        const int n = ++shapeCount;
        juce::Timer::callAfterDelay(900, [safe = juce::Component::SafePointer<MainWindow>(this), n] {
            if (!safe || n != safe->shapeCount || !safe->isVisible() || safe->isMinimised()) return;
            auto* p = safe->getPeer(); if (!p || wmui::followWindow(*p)) return;   // out of step: first take over the real size
            if (safe->isFullScreen() || wmui::filledByDesktop(p->getNativeHandle())) return;
            const auto now = safe->getBounds(); if (now.withZeroOrigin() == safe->refused.withZeroOrigin()) return;   // the desktop insists on this size (a tile): no tug of war
            if (safe->shapeNow()) { safe->refused = now; safe->followSoon(300); }
        });
    }
    void followSoon(int ms) { juce::Timer::callAfterDelay(ms, [safe = juce::Component::SafePointer<MainWindow>(this)] { if (safe && safe->isVisible() && !safe->isMinimised()) if (auto* p = safe->getPeer()) wmui::followWindow(*p); }); }
    // One side was pulled: the other follows, up to the size of the screen. Both changed, or a remembered size: the largest right shape inside it.
    bool shapeNow() {   // true = it was wrong
        const int w = getWidth(), h = getHeight(); const double sw = double(w) / wmui::mock::kW, sh = double(h) / wmui::mock::kH; double s = juce::jmin(sw, sh);
        if (goodW > 0 && std::abs(w - goodW) <= 2 && std::abs(h - goodH) > 2) s = sh; else if (goodH > 0 && std::abs(h - goodH) <= 2 && std::abs(w - goodW) > 2) s = sw;
        if (const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect(getBounds())) {
            juce::BorderSize<int> b; if (auto* p = getPeer()) b = p->getFrameSize(); const auto a = b.subtractedFrom(d->userArea);
            s = juce::jmin(s, juce::jmax(0.5, double(a.getWidth()) / wmui::mock::kW), juce::jmax(0.5, double(a.getHeight()) / wmui::mock::kH)); }
        if (sw >= sh - 0.004) { goodW = w; goodH = h; return false; }   // wider than the mixer: the pages use the room
        const int nw = juce::roundToInt(s * wmui::mock::kW), nh = juce::roundToInt(s * wmui::mock::kH);
        goodW = nw; goodH = nh; if (std::abs(nw - w) <= 2 && std::abs(nh - h) <= 2) return false;
        setSize(nw, nh); return true;
    }
#endif
    void closeButtonPressed() override { if (wm::mixer::settings().getOpt("trayOn", wmui::kStayOn) > 0.5f) {
            if (wm::mixer::settings().getOpt("closeTold", 0) > 0.5f) { setVisible(false); return; }
            wm::mixer::settings().setOpt("closeTold", 1.0f); owned->keepPrefs();
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "WhiskerMix keeps running", "Your sound keeps playing with the window closed.\n\nTo get the window back: click the cat head in the system tray, or start WhiskerMix again.\nTo stop it: right-click the cat head, Quit, or press Ctrl + Q.\n\nSettings, Preferences switches this off.", "OK", nullptr,
                juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<MainWindow>(this)](int) { if (safe) safe->setVisible(false); }));
            return; }
        juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
private:
    // Never narrower than the mixer needs for its height (measured on the content: the title bar has its own height). Wider is fine.
    struct Shape : juce::ComponentBoundsConstrainer {
        juce::Component* win = nullptr;
        void checkBounds(juce::Rectangle<int>& b, const juce::Rectangle<int>& old, const juce::Rectangle<int>& limits, bool top, bool left, bool bottom, bool right) override {
            juce::ComponentBoundsConstrainer::checkBounds(b, old, limits, top, left, bottom, right);
            auto* p = win ? win->getPeer() : nullptr; if (p == nullptr || p->isFullScreen()) return;
            const auto f = p->getFrameSize(); const double ratio = double(wmui::mock::kW) / wmui::mock::kH; const int fw = f.getLeftAndRight(), fh = f.getTopAndBottom();
            if ((b.getWidth() - fw) >= (b.getHeight() - fh) * ratio) return;   // wider is fine, the pages use the room
            const int cx = b.getCentreX(), r0 = b.getRight(), b0 = b.getBottom();
            if ((top || bottom) && !(left || right)) { b.setWidth(juce::roundToInt((b.getHeight() - fh) * ratio) + fw); b.setX(cx - b.getWidth() / 2); }
            else { b.setHeight(juce::roundToInt((b.getWidth() - fw) / ratio) + fh); if (top) b.setY(b0 - b.getHeight()); if (left) b.setX(r0 - b.getWidth()); }
        }
    };
    std::unique_ptr<wmui::AppMenu> menus;   // File, Edit, View, Mixer, Help in the desktop's menu bar
#if defined(__linux__) && !defined(WM_JUCE_AUDIO)
    std::unique_ptr<wmui::GlobalMenu> global;
    bool shaping = false; int shapeCount = 0, goodW = 0, goodH = 0; juce::Rectangle<int> refused;
#endif
    Shape constrainer; std::unique_ptr<wmui::AppView> owned;
};

#ifndef _WIN32
static volatile std::sig_atomic_t gStop = 0;
extern "C" void wmOnStop(int) { gStop = 1; }
#endif
class WhiskerMixApp : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "WhiskerMix"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override {
#ifdef __linux__
        return true;    // OneCopy does it on Linux
#else
        return false;
#endif
    }   // two copies would fight over the interface and the MIDI ports
    void anotherInstanceStarted(const juce::String&) override { showWindow(); }
    void showWindow() { if (window) { window->setVisible(true); window->setMinimised(false); window->toFront(true); if (auto* c = window->getContentComponent()) c->grabKeyboardFocus(); } }
    void initialise(const juce::String& args) override {
        if (!only.first(JUCE_APPLICATION_VERSION_STRING)) { quit(); return; }
        hidden = args.contains("--tray");
        { const auto back = wmui::SafeCopy::restoreMissing(); wmui::startNote("WhiskerMix " + juce::String(JUCE_APPLICATION_VERSION_STRING) + (std::getenv("FLATPAK_ID") ? ", Flatpak" : "") + (back.isNotEmpty() ? ", back from the second copy: " + back : juce::String())); }
        // Starts from the studio layout (hardware inputs, software playback, hardware outputs, control room).
        auto built = wm::mixer::buildFromLayout(wm::mixer::defaultLayout());   // I/O names; your own names come from the autosave or a workspace
        mixer = std::make_unique<wm::mixer::Mixer>(built.mixer);
        routing = std::make_unique<wm::mixer::RoutingMatrix>(built.routing);
        engine = std::make_unique<wm::engine::AudioEngine>(*mixer, *routing);
        std::vector<std::string> ins, buses;
        for (auto& c : mixer->state().channels) ins.push_back(wm::mixer::stripPortName(c));
        for (auto& b : mixer->state().buses) buses.push_back(b.name);
#ifdef WM_JUCE_AUDIO
        jaudio = std::make_unique<JuceAudio>(*engine, feed);
        adm.initialiseWithDefaultDevices(0, 4); // 0 inputs: never open the microphone by default
        adm.addAudioCallback(jaudio.get());
#else
        if (pw.start(*engine, ins, buses)) { audio = std::thread([this] { pw.run(); }); graph.start(); }
#endif
        // Digiface hardware mixer: bus 0 = Main (control room), bus 1 = Speaker B (iLoud Micro).
        digiface = std::make_unique<wmui::DigifaceLink>(*mixer, 0, (mixer->state().buses.size() >= 2 && mixer->state().buses[1].controlRoom) ? 1 : -1);
        digiface->setRouting(routing.get());   // hardware Main mix = channel fader + send to Main
#ifndef WM_JUCE_AUDIO
        std::signal(SIGTERM, wmOnStop); std::signal(SIGHUP, wmOnStop);   // logging out: close in order, put the system's sound output back
        graphTimer.onTick = [this] { if (gStop) { gStop = 0; quit(); return; } tickGraph(); }; graphTimer.startTimer(100);
#endif
        openWindow();
    }
#ifndef WM_JUCE_AUDIO
    static int bufferSize() { static const int b[] = {32, 64, 128, 256, 512, 1024, 2048}; return b[juce::jlimit(0, 6, int(wm::mixer::settings().getOpt("buf", 5) + 0.5f))]; }
    static int sampleRate() { static const int r[] = {44100, 48000, 88200, 96000, 176400, 192000}; return r[juce::jlimit(0, 5, int(wm::mixer::settings().getOpt("rate", 1) + 0.5f))]; }
    // Ten times a second: tells the patch bay what the mixer looks like and decides who mixes, the computer or the Digiface. The order matters
    // when that changes: the sound before the faders may only reach the Digiface while its own mixer holds the faders.
    void tickGraph() {
        const auto& st = mixer->state(); auto& set = wm::mixer::settings();
        const auto now = juce::Time::getMillisecondCounter(); const auto gs = graph.status();
        if (!gs.digiface) digiSince = 0; else if (digiSince == 0) digiSince = now | 1u; else if (digiSince != 2 && now - digiSince > 1500 && fixClock) { digiSince = 2; fixClock(); }   // once per connection
        const bool ask = set.getOpt("mixAt", 0) > 0.5f; if (!ask) { hwMix = wantHw = false; if (!gs.hardwareMix) digiface->setEnabled(false); } else digiface->setEnabled(true);
        const bool want = ask && digiface->canMix() && gs.digiface;
        if (want != wantHw) { wantHw = want; hwSince = now; }
        hwMix = want && now - hwSince > 700;
        wm::pw::PipeGraph::Config c; c.device = set.getStr("pwDev"); c.takeDefault = set.getOpt("pwTake", 1) > 0.5f; c.catchDirect = set.getOpt("pwCatch", 1) > 0.5f; c.hardwareMix = hwMix;
        c.screen = set.getStr("pwScreen"); if (gs.screenChannels >= 6 && set.getOpt("c51seen", 0) < 0.5f) set.setOpt("c51seen", 1.0f);   // stays on while the encoder is away for a moment
        c.surround = wmui::surroundOn(); c.cardSurround = set.getOpt("c51m", 0) > 0.5f && set.getOpt("c51m", 0) < 1.5f; if (c.surround && surround51) surround51();
        if (set.opt.count("buf")) c.quantum = bufferSize();
        if (set.opt.count("rate")) c.rate = sampleRate();
        bool chat = false; for (const auto& ch : st.channels) { const bool s = ch.playback && ch.hwFirst < 0 && !ch.surround && !chat; chat = chat || s; c.strips.push_back({ch.hwFirst, ch.stereoLinked, ch.playback, s ? 1 : ch.surround ? ch.surround + 1 : 0}); }
        int soft = 0, comp = 3; const int hdmi = wm::mixer::screenBus(st);
        for (int b = 0; b < int(st.buses.size()); ++b) {
            const auto& bu = st.buses[size_t(b)]; int role = 0;
            if (bu.hwFirst < 0) {
                if (bu.followOf >= 0) role = bu.followOf == hdmi && comp < 5 ? ++comp : 0;
                else if (b == hdmi) role = 3;
                else if (wm::mixer::isScreenBus(st, b)) role = 0;   // one output plays on the screen
                else if (soft < 2) role = ++soft;
            }
            c.buses.push_back({bu.hwFirst, bu.stereo, role});
        }
        engine->setSurroundOut(c.surround && gs.screenChannels >= 6); engine->setRearCopy(set.getOpt("c51rear", 1) > 0.5f);
        graph.setConfig(c);
        if (gs.hdmi && set.getOpt("hdmiC", 0) < 0.5f && now - startedAt > 4000 && addHdmi) { set.setOpt("hdmiC", 1.0f); addHdmi(); }   // a monitor output for the screen or receiver, made once
        int d[4] = {-1, -1, -1, -1}; std::vector<float> g(st.channels.size(), 0.0f); const bool solo = mixer->anySolo(); const int mb = wm::mixer::crMainIndex(st);
        for (int i = 0; i < int(st.channels.size()); ++i) {
            const auto& ch = st.channels[size_t(i)]; if (!ch.playback) continue;
            if (ch.hwFirst >= 0) { if (ch.hwFirst < 4) d[ch.hwFirst] = i * 2; if (ch.stereoLinked && ch.hwFirst + 1 < 4) d[ch.hwFirst + 1] = i * 2 + 1; }
            else if (ch.surround < 2 && !ch.mute && (!solo || ch.solo) && mb >= 0 && routing->routed(i, mb)) g[size_t(i)] = wm::engine::dbToLin(ch.gainDb + routing->get(i, mb));
        }
        pw.setDirect(hwMix && gs.hardwareMix, d, g);
    }
    juce::String screenText() const {
        const auto s = graph.status(); if (s.screen.empty()) return "no HDMI output found";
        const bool on = wmui::surroundOn();
        return juce::String(juce::CharPointer_UTF8(s.screenName.c_str())) + (!on ? "" : s.screenChannels >= 6 ? (s.encoder ? ", 5.1 as Dolby Digital" : ", 5.1") : ", offers stereo only: 5.1 is folded to left and right");
    }
    juce::String reportText() {
        const auto& set = wm::mixer::settings(); const auto& st = mixer->state(); const auto mons = wm::mixer::monitorBuses(st); std::string o = "WhiskerMix " JUCE_APPLICATION_VERSION_STRING;
        o += std::string(std::getenv("FLATPAK_ID") ? ", Flatpak" : "") + "\nSettings: DAW through WhiskerMix " + (set.getOpt("pwCatch", 1) > 0.5f ? "on" : "off") + ", computer sound " + (set.getOpt("pwTake", 1) > 0.5f ? "on" : "off") + ", 5.1 " + (wmui::surroundOn() ? "on" : "off") + ", stereo to the rear " + (set.getOpt("c51rear", 1) > 0.5f ? "on" : "off") + ", clock master " + (set.getOpt("clkMaster", 0) > 0.5f ? "Pulse 16" : "Digiface") + ", sound gaps " + std::to_string(pw.gaps()) + "\nMonitors:";
        for (size_t k = 0; k < mons.size(); ++k) { const auto& b = st.buses[size_t(mons[k])]; char t[160]; std::snprintf(t, sizeof t, "\n  %c%s %s, %s, %d.%d dB%s, level %d dBFS", char('A' + k), int(k) == wm::mixer::monitorSelected(st) ? " (plays)" : "", b.name.substr(0, 60).c_str(), b.hwFirst < 0 ? "HDMI or software" : ("output " + std::to_string(b.hwFirst + 1)).c_str(), int(b.volumeDb), std::abs(int(b.volumeDb * 10)) % 10, b.mute ? ", muted" : "", int(engine->outputPeakDb(mons[k] * 2))); o += t; }
        return juce::String(juce::CharPointer_UTF8((o + "\n" + graph.report()).c_str()));
    }
    wm::pw::PipeGraph::Status s0() const { return graph.status(); }
    juce::String soundStatus() const {
        const auto s = graph.status(); if (!s.running) return "no PipeWire, no sound";
        if (!s.deviceFound) return "no sound device found";
        juce::String t(juce::CharPointer_UTF8(s.device.c_str()));
        t << ": " << s.channelsIn << " in / " << s.channelsOut << " out"; if (pw.rate() > 0) t << ", " << juce::String(pw.rate() / 1000.0, 1) << " kHz, " << pw.quantum() << " smp";
        if (s.missing > 0) t << ", " << s.missing << " not connected";
        return t;
    }
#endif
    // Builds the window. Called at the start and again when the theme changes: the engine, the audio and the hardware link keep running.
    void openWindow() {
        window.reset();   // the old one first: it holds MIDI ports and sockets the new one needs
        { const auto f = wmui::dataFolder().getChildFile("settings.json"); if (f.existsAsFile()) wm::mixer::settings().fromJson(f.loadFileAsString().toStdString()); }
        { const int t = juce::jlimit(0, 3, int(wm::mixer::settings().getOpt("theme", 0) + 0.5f)); wmui::mock::textSize() = juce::jlimit(0, 2, int(wm::mixer::settings().getOpt("textSize", 1) + 0.5f)); themeNow = t + 10 * wmui::mock::textSize(); wmui::mock::setTheme(wmui::Theme(t)); }
        look = std::make_unique<wmui::SodaLook>(); juce::LookAndFeel::setDefaultLookAndFeel(look.get());
        auto* view = new wmui::AppView(*mixer, *routing, *engine);
#ifdef WM_JUCE_AUDIO
        // Windows/macOS test build: no USB control, but say what is really there (is an RME audio device listed?)
        view->digifaceStatus = [this] {
            static bool seen = false; static juce::uint32 last = 0; const auto now = juce::Time::getMillisecondCounter();
            if (last == 0 || now - last > 3000) { last = now; seen = false;
            for (auto* t : adm.getAvailableDeviceTypes()) { t->scanForDevices(); for (auto& n : t->getDeviceNames(false)) if (n.containsIgnoreCase("digiface") || n.containsIgnoreCase("madiface") || n.containsIgnoreCase("rme")) seen = true; } }
            return std::string(seen ? "Digiface USB found (audio only)" : "Digiface USB not found");
        };
#else
        view->digifaceStatus = [this]() -> std::string {
            if (!digiface->enabled()) return !s0().deviceFound ? soundStatus().toStdString() : (s0().digiface ? "Digiface USB" : s0().device) + (pw.rate() > 0 ? ", " + juce::String(pw.rate() / 1000.0, pw.rate() % 1000 ? 1 : 0).toStdString() + " kHz" : "");
            return digiface->status() + (digiface->canMix() ? "" : "; until then the computer mixes"); };
        view->mixerStatus = [this] { return juce::String(digiface->status()).fromFirstOccurrenceOf(": ", false, false); };
        view->hwMeter = [this](bool bus, int i, float* p, float* r) { return hwMix && digiface->meter(bus, i, p, r); };
        view->deviceList = [this] { juce::StringArray l; l.add("Automatic (Digiface first)"); for (auto& d : graph.status().devices) l.add(juce::String(juce::CharPointer_UTF8(d.second.c_str()))); return l; };
        view->onDevice = [this](int i) { const auto d = graph.status().devices; wm::mixer::settings().setStr("pwDev", i >= 0 && i < int(d.size()) ? d[size_t(i)].first : ""); };
        view->audioStatus = [this] { return soundStatus(); };
        view->gapStatus = [this]() -> juce::String { const int n = pw.gaps(); return n == 0 ? juce::String("none since the start") : juce::String(n) + ", last at " + juce::Time(pw.lastGap() * 1000).toString(false, true, true, true); };
        view->computerSound = [this]() -> juce::String { const auto s = graph.status(); return juce::String(s.defaultTaken ? (wmui::surroundOn() ? "stereo on ADAT 1/2, 5.1 on the 5.1 strips" : "arrives on ADAT 1/2, Software playback") : "output: choose WhiskerMix Computer") + (s.insists > 0 ? "; a DAW insists on the Digiface itself: choose WhiskerMix DAW in it" : s.dawDevice ? "; a DAW on WhiskerMix DAW" : s.caught > 0 ? "; a DAW on the interface too" : ""); };
        view->audioDevices = [this] {
            std::vector<wmui::MockRoutingView::Dev> v; const auto s = graph.status();
            for (auto& d : s.devices) { const bool on = d.first == s.nodeName; v.push_back({d.second, on ? std::to_string(s.channelsIn) + " in + " + std::to_string(s.channelsOut) + " out" : "out", on ? "in use" : "", on}); }
            std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.enabled && !b.enabled; }); return v; };
#endif
#ifdef WM_JUCE_AUDIO
        // Audio interface choice (Settings > Devices): every device of every driver type, e.g. "Windows Audio: Digiface USB". Index 0 = system default, no input.
        devs.clear();
        for (auto* t : adm.getAvailableDeviceTypes()) { t->scanForDevices(); auto outs = t->getDeviceNames(false), ins = t->getDeviceNames(true);
            juce::StringArray all; all.addArray(outs); for (auto& n : ins) all.addIfNotAlreadyThere(n);
            for (auto& n : all) devs.push_back({t->getTypeName(), n}); }
        view->deviceList = [this] { juce::StringArray l; l.add("System default"); for (auto& d : devs) l.add(d.first + ": " + d.second); return l; };
#ifdef _WIN32
        if (!loop) loop = std::make_unique<WasapiLoopback>(feed);
        view->loopList = [this] { juce::StringArray l; l.add("Windows default output"); for (auto& n : WasapiLoopback::deviceNames()) l.add(juce::String::fromUTF8(n.c_str())); return l; };
#endif
        view->onHardwareMixes = [this](bool on) { jaudio->hardwareMixes = on; };
#ifdef _WIN32
        if (!apps) apps = std::make_unique<AppCapture>(feed); view->appPrograms([this] { return apps->programs(); });
        appTimer.onTick = [this] {   // the programs chosen in the strip menus (settings "app<channel>")
            std::map<int, std::string> w; for (const auto& kv : wm::mixer::settings().str) if (kv.first.compare(0, 3, "app") == 0) { const int ch = std::atoi(kv.first.c_str() + 3); if (ch >= 0 && ch < 63) w[ch] = kv.second; }
            if (loop) loop->setMuted(w.count(0) || w.count(1)); apps->setWanted(w); jaudio->passThrough = apps->feeding(); if (auto* d = adm.getCurrentAudioDevice()) apps->setTargetRate(d->getCurrentSampleRate()); };
        appTimer.startTimer(500);
#endif
        view->loopStatus = [this]() -> juce::String {
#ifdef _WIN32
            return loop ? juce::String(loop->status()) : juce::String("loopback off");
#else
            return "Windows only (macOS: TotalMix link)";
#endif
        };
        view->audioStatus = [this] {
            auto* d = adm.getCurrentAudioDevice();
#ifdef _WIN32
            if (loop && d) loop->setTargetRate(d->getCurrentSampleRate());
#endif
            if (!d) return juce::String("no device open") + (audioErr.isNotEmpty() ? ": " + audioErr : juce::String());
            return d->getName() + ": " + juce::String(d->getActiveInputChannels().countNumberOfSetBits()) + " in / " + juce::String(d->getActiveOutputChannels().countNumberOfSetBits()) + " out, "
                + juce::String(d->getCurrentSampleRate() / 1000.0, 1) + " kHz, " + juce::String(d->getCurrentBufferSizeSamples()) + " smp" + (audioErr.isNotEmpty() ? " | " + audioErr : juce::String());
        };
        view->applyAudio = [this] {
            auto& st = wm::mixer::settings(); const int sel = int(st.getOpt("iface", 0) + 0.5f);
#ifdef _WIN32
            { const int ls = int(st.getOpt("loopSrc", 0) + 0.5f); static int lastLs = -2; if (loop && ls != lastLs) { lastLs = ls; loop->start(ls - 1); } }
#endif
            static const double rates[] = {44100, 48000, 88200, 96000, 176400, 192000}; static const int bufs[] = {32, 64, 128, 256, 512, 1024, 2048};
            const double rate = rates[juce::jlimit(0, 5, int(st.getOpt("rate", 1) + 0.5f))]; const int buf = bufs[juce::jlimit(0, 6, int(st.getOpt("buf", 5) + 0.5f))];
            const int key = sel * 100000 + int(rate) / 100 * 10 + int(buf); static int lastKey = -1; if (key == lastKey) return; lastKey = key;
            if (sel <= 0 || sel > int(devs.size())) return;     // system default: leave what JUCE opened (output only)
            auto& d = devs[size_t(sel - 1)]; adm.setCurrentAudioDeviceType(d.first, true);
            juce::AudioDeviceManager::AudioDeviceSetup s; adm.getAudioDeviceSetup(s);
            s.outputDeviceName = d.second; s.inputDeviceName = d.second; s.sampleRate = rate; s.bufferSize = buf;
            s.useDefaultInputChannels = false; s.useDefaultOutputChannels = false; s.inputChannels.setRange(0, 64, true); s.outputChannels.setRange(0, 64, true);
            audioErr = adm.setAudioDeviceSetup(s, true);
            if (audioErr.isNotEmpty()) { const auto first = audioErr; s.inputDeviceName = {}; s.inputChannels.clear(); audioErr = adm.setAudioDeviceSetup(s, true); if (audioErr.isEmpty()) audioErr = "inputs refused: " + first; }   // output-only devices
        };
        view->audioDevices = [this] {
            std::vector<wmui::MockRoutingView::Dev> v;
            if (auto* t = adm.getCurrentDeviceTypeObject()) {
                auto outs = t->getDeviceNames(false), ins = t->getDeviceNames(true);
                juce::StringArray all; all.addArray(outs); for (auto& n : ins) all.addIfNotAlreadyThere(n);
                for (auto& n : all) v.push_back({n.toStdString(), std::string(ins.contains(n) ? "in" : "") + (ins.contains(n) && outs.contains(n) ? " + " : "") + (outs.contains(n) ? "out" : ""), "", true});
                if (!v.empty()) v[0].status = "clock master";
            }
            return v;
        };
#endif
#ifndef WM_JUCE_AUDIO
        view->onBusAdded = [this](const std::string& n) { pw.addBus(n); };
#endif
        view->onWorkspaceLoaded = [this] { digiface->resend(); };
#ifndef WM_JUCE_AUDIO
        view->onChannelAdded = [this](const std::string& n) { pw.addInput(n); };
#endif
#ifdef WM_JUCE_AUDIO
        if (view->applyAudio) view->applyAudio();
#endif
        window = std::make_unique<MainWindow>(view, *mixer, !(hidden && wm::mixer::settings().getOpt("trayOn", wmui::kStayOn) > 0.5f)); hidden = false;
        view->onStartup = [this] { applyTray(); }; applyTray();
        view->onTheme = [this](int t) { if (t != themeNow) juce::MessageManager::callAsync([this] { int sec = 0, y = 0; if (place) place(sec, y); openWindow(); if (page) page(5); if (section) section(sec, y); }); };
#ifndef WM_JUCE_AUDIO
        fixClock = [view] { view->restoreClock(); };
#endif
        addHdmi = [view] { view->addHdmiMonitor(); }; surround51 = [view] { view->ensureSurround(); };
#ifndef WM_JUCE_AUDIO
        view->screenList = [this] { std::vector<std::pair<std::string, std::string>> v = graph.status().screens; return v; };
        view->soundReport = [this] { return reportText(); };
        view->screenStatus = [this] { return screenText(); };
#endif
        page = view->openPage; section = [view](int s, int y) { view->showSettingsAt(s, y); }; place = [view](int& s, int& y) { view->settingsPlace(s, y); };
        view->onShowWindow = [this] { showWindow(); };
        view->onAlwaysOnTop = [this](bool v) { if (window) window->keepOnTop(v); };
        window->topSoon();
        if (wm::mixer::settings().getOpt("noSaver", 0) > 0.5f) juce::Desktop::getInstance().setScreenSaverEnabled(false);
    }
    // The cat head in the system tray and the start at login follow their two settings.
    void applyTray() {
        const bool on = wm::mixer::settings().getOpt("trayOn", wmui::kStayOn) > 0.5f;
        if (on && !tray) { tray = std::make_unique<TrayIcon>(); tray->onShow = [this] { showWindow(); }; tray->onQuit = [this] { systemRequestedQuit(); }; } else if (!on) tray.reset();
        const int want = wm::mixer::settings().getOpt("autoStart", wmui::kStayOn) > 0.5f ? (on ? 2 : 1) : 0; if (want != startNow) { if (startNow >= 0 || want > 0) wmui::setAutoStart(want); startNow = want; }
    }
    void shutdown() override {
        tray.reset();
#ifdef WM_JUCE_AUDIO
        adm.removeAudioCallback(jaudio.get());
#ifdef _WIN32
        appTimer.stopTimer();
#endif
#else
        graphTimer.stopTimer(); { int none[4] = {-1, -1, -1, -1}; pw.setDirect(false, none, {}); }
        graph.stop(); pw.quit(); if (audio.joinable()) audio.join();
#endif
        digiface.reset(); window.reset();
#ifdef _WIN32
        apps.reset(); loop.reset();
#endif
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr); }
private:
    wmctl::OneCopy only;
    std::unique_ptr<wmui::SodaLook> look; int themeNow = 0, startNow = -1; bool hidden = false; std::unique_ptr<TrayIcon> tray; std::function<void(int)> page; std::function<void(int, int)> section; std::function<void()> addHdmi, surround51; juce::uint32 startedAt = juce::Time::getMillisecondCounter(); std::function<void(int&, int&)> place;   // shows a page of the window that is open now
    std::unique_ptr<wm::mixer::Mixer> mixer;
    std::unique_ptr<wm::mixer::RoutingMatrix> routing;
    std::unique_ptr<wm::engine::AudioEngine> engine;
    wm::engine::VirtualFeed feed;
#ifdef _WIN32
    std::unique_ptr<WasapiLoopback> loop; std::unique_ptr<AppCapture> apps;
    struct Ticker : juce::Timer { std::function<void()> onTick; void timerCallback() override { if (onTick) onTick(); } } appTimer;
#endif
       // computer audio delivered by a virtual device or loopback (Windows/macOS test builds)
#ifdef WM_JUCE_AUDIO
    juce::AudioDeviceManager adm; std::vector<std::pair<juce::String, juce::String>> devs; juce::String audioErr;
    std::unique_ptr<JuceAudio> jaudio;
#else
    wm::pw::PipeWireMixer pw; wm::pw::PipeGraph graph; bool wantHw = false, hwMix = false; juce::uint32 hwSince = 0, digiSince = 0; std::function<void()> fixClock;
    struct GraphTimer : juce::Timer { std::function<void()> onTick; void timerCallback() override { if (onTick) onTick(); } } graphTimer;
    std::thread audio;
#endif
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<wmui::DigifaceLink> digiface;
};
START_JUCE_APPLICATION(WhiskerMixApp)
