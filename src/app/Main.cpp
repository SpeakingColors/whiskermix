// WhiskerMix app (JUCE): wires the mixer, the audio path, the hardware links and the window together.
#include "BinaryData.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <thread>
#include "../engine/AudioEngine.h"
#ifdef WM_JUCE_AUDIO
#include "JuceAudio.h"
#else
#include "../pipewire/PipeWireMixer.h"
#endif
#include "../mixer/StateJson.h"
#include "../mixer/Layout.h"
#include "AppView.h"
#include "MockFrame.h"
#include "Tray.h"
#include "DigifaceLink.h"
#include "WasapiLoopback.h"
#include "AppCapture.h"

class MainWindow : public juce::DocumentWindow, private juce::Timer {
public:
    // content = the app view; the window shows it inside the mockup frame (wood cheeks, logo, tabs), scaled with the aspect kept.
    MainWindow(wmui::AppView* app, bool show) : DocumentWindow("WhiskerMix", wmui::mock::outer, allButtons) {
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
        setVisible(show); startTimer(2000);
    }
    ~MainWindow() override { timerCallback(); clearContentComponent(); }
    void timerCallback() override {   // remembers size and place, also when the computer is switched off with WhiskerMix open
        if (isMinimised() || !isVisible()) return;
        const auto w = getWindowStateAsString().toStdString(); if (w != wm::mixer::settings().getStr("win")) { wm::mixer::settings().setStr("win", w); owned->keepPrefs(); }
    }
    // A size in percent, never bigger than the screen; 0 = as big as fits.
    void setPercent(int p) {
        const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect(getBounds()); if (!d) return;
        juce::BorderSize<int> f; if (auto* pe = getPeer()) f = pe->getFrameSize(); if (isFullScreen()) setFullScreen(false);
        const auto a = f.subtractedFrom(d->userArea); const float mx = juce::jmin(float(a.getWidth()) / wmui::mock::kW, float(a.getHeight()) / wmui::mock::kH), s = p <= 0 ? mx : juce::jmin(mx, p / 100.0f);
        setContentComponentSize(juce::roundToInt(wmui::mock::kW * s), juce::roundToInt(wmui::mock::kH * s)); setBounds(getBounds().constrainedWithin(a));
    }
    void closeButtonPressed() override { if (wm::mixer::settings().getOpt("trayOn", 0) > 0.5f) { setVisible(false); return; } juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
private:
    // Keeps the shape of the content, not of the whole window: the title bar has its own height, so a plain fixed ratio left bars at the sides.
    struct Shape : juce::ComponentBoundsConstrainer {
        juce::Component* win = nullptr;
        void checkBounds(juce::Rectangle<int>& b, const juce::Rectangle<int>& old, const juce::Rectangle<int>& limits, bool top, bool left, bool bottom, bool right) override {
            juce::ComponentBoundsConstrainer::checkBounds(b, old, limits, top, left, bottom, right);
            auto* p = win ? win->getPeer() : nullptr; if (p == nullptr || p->isFullScreen()) return;
            const auto f = p->getFrameSize(); const double ratio = double(wmui::mock::kW) / wmui::mock::kH; const int fw = f.getLeftAndRight(), fh = f.getTopAndBottom();
            const int cx = b.getCentreX(), r0 = b.getRight(), b0 = b.getBottom();
            if ((top || bottom) && !(left || right)) { b.setWidth(juce::roundToInt((b.getHeight() - fh) * ratio) + fw); b.setX(cx - b.getWidth() / 2); }
            else { b.setHeight(juce::roundToInt((b.getWidth() - fw) / ratio) + fh); if (top) b.setY(b0 - b.getHeight()); if (left) b.setX(r0 - b.getWidth()); }
        }
    };
    Shape constrainer; std::unique_ptr<wmui::AppView> owned;
};

class WhiskerMixApp : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "WhiskerMix"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return false; }   // two copies would fight over the interface and the MIDI ports
    void anotherInstanceStarted(const juce::String&) override { showWindow(); }
    void showWindow() { if (window) { window->setVisible(true); window->setMinimised(false); window->toFront(true); } }
    void initialise(const juce::String& args) override {
        hidden = args.contains("--tray");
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
        if (pw.start(*engine, ins, buses)) audio = std::thread([this] { pw.run(); });
#endif
        // Digiface hardware mixer: bus 0 = Main (control room), bus 1 = Speaker B (iLoud Micro).
        digiface = std::make_unique<wmui::DigifaceLink>(*mixer, 0, (mixer->state().buses.size() >= 2 && mixer->state().buses[1].controlRoom) ? 1 : -1);
        digiface->setRouting(routing.get());   // hardware Main mix = channel fader + send to Main
        openWindow();
    }
    // Builds the window. Called at the start and again when the theme changes: the engine, the audio and the hardware link keep running.
    void openWindow() {
        window.reset();   // the old one first: it holds MIDI ports and sockets the new one needs
        { const auto f = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("WhiskerMix").getChildFile("settings.json"); if (f.existsAsFile()) wm::mixer::settings().fromJson(f.loadFileAsString().toStdString()); }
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
    view->digifaceStatus = [this] { return digiface->status(); };
        view->hwMeter = [this](bool bus, int i, float* p, float* r) { return digiface->meter(bus, i, p, r); };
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
        window = std::make_unique<MainWindow>(view, !(hidden && wm::mixer::settings().getOpt("trayOn", 0) > 0.5f)); hidden = false;
        view->onStartup = [this] { applyTray(); }; applyTray();
        view->onTheme = [this](int t) { if (t != themeNow) juce::MessageManager::callAsync([this] { openWindow(); if (page) page(5); }); };
        page = view->openPage;
        view->onAlwaysOnTop = [this](bool v) { if (window) window->setAlwaysOnTop(v); };
        if (wm::mixer::settings().getOpt("alwaysTop", 0) > 0.5f) window->setAlwaysOnTop(true);
        if (wm::mixer::settings().getOpt("noSaver", 0) > 0.5f) juce::Desktop::getInstance().setScreenSaverEnabled(false);
    }
    // The cat head in the system tray and the start at login follow their two settings.
    void applyTray() {
        const bool on = wm::mixer::settings().getOpt("trayOn", 0) > 0.5f;
        if (on && !tray) { tray = std::make_unique<wmui::Tray>(); tray->onShow = [this] { showWindow(); }; tray->onQuit = [this] { systemRequestedQuit(); }; } else if (!on) tray.reset();
        const int want = wm::mixer::settings().getOpt("autoStart", 0) > 0.5f ? (on ? 2 : 1) : 0; if (want != startNow) { if (startNow >= 0 || want > 0) wmui::setAutoStart(want); startNow = want; }
    }
    void shutdown() override {
        tray.reset();
#ifdef WM_JUCE_AUDIO
        adm.removeAudioCallback(jaudio.get());
#ifdef _WIN32
        appTimer.stopTimer();
#endif
#else
        pw.quit(); if (audio.joinable()) audio.join();
#endif
        digiface.reset(); window.reset();
#ifdef _WIN32
        apps.reset(); loop.reset();
#endif
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr); }
private:
    std::unique_ptr<wmui::SodaLook> look; int themeNow = 0, startNow = -1; bool hidden = false; std::unique_ptr<wmui::Tray> tray; std::function<void(int)> page;   // shows a page of the window that is open now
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
    wm::pw::PipeWireMixer pw;
    std::thread audio;
#endif
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<wmui::DigifaceLink> digiface;
};
START_JUCE_APPLICATION(WhiskerMixApp)
