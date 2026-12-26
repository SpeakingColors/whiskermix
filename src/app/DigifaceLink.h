// Links the mixer model to the Digiface USB hardware mixer: a 20 ms timer (the vendor mixer's own write pace)
// runs Sync, which writes only what changed. Without the device (not plugged, no permission, Windows/macOS
// build) it runs in dry-run mode: the same work, nothing is sent, and keeps trying to open the device every 3 s.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <string>
#include "../backends/digiface/DigifaceSync.h"
#include "../backends/digiface/DigifaceMeters.h"
#ifndef WM_JUCE_AUDIO
#include "../backends/digiface/LibusbTransport.h"
#endif

namespace wmui {

class DigifaceLink : private juce::Timer {
public:
    // mainA / mainB: bus indices used as Main (control room) and Speaker B.
    DigifaceLink(wm::mixer::Mixer& m, int mainA, int mainB) : mx(m), sync(dry) {
        sync.setMainBuses(mainA, mainB);
        startTimer(20);
    }
    ~DigifaceLink() override { stopTimer(); }

    // Only while the Digiface is asked to do the mixing (Settings, Devices) is its own mixer opened at all. Otherwise nothing is read from it
    // or written to it: it is a plain interface with 34 channels and WhiskerMix mixes in the computer.
    void setEnabled(bool on) {
        if (on == enabled_) return;
        enabled_ = on;
        if (on) { tryOpen(); return; }
        sync.setTransport(dry); liveTr.reset(); seenMeters = false; meterAge = 1000; reason.clear();
    }
    bool enabled() const { return enabled_; }
    bool canMix() const { return live() && routesOk && seenMeters; }   // the levels coming back prove that the mixer interface answers
    bool live() const { return liveTr != nullptr; }
    std::string status() const {
        if (!enabled_) return "Digiface USB: not used, the computer mixes";
        if (!live()) return "Digiface USB: " + reason;
        if (!routesOk) return "Digiface USB: volumes only (mixer interface busy)";
        return sync.dropped() > 0 ? "Digiface USB: connected, " + std::to_string(sync.dropped()) + " routes too many" : "Digiface USB: connected, the Digiface mixes";
    }
    // Levels measured by the Digiface itself for one strip. false = no live meters, or a strip without a hardware channel.
    bool meter(bool isBus, int idx, float* peak, float* rms) const {
        if (!metersLive()) return false;
        const auto& st = mx.state(); int hw = -1, group = 2; bool two = false;
        if (isBus) { if (idx >= int(st.buses.size())) return false; hw = st.buses[size_t(idx)].hwFirst; two = st.buses[size_t(idx)].stereo; }
        else { if (idx >= int(st.channels.size())) return false; const auto& c = st.channels[size_t(idx)]; hw = c.hwFirst; two = c.stereoLinked; group = c.playback ? 1 : 0; }
        if (hw < 0) return false;
        for (int k = 0; k < 2; ++k) { peak[k] = meters.peakDb(group, hw + (two ? k : 0)); rms[k] = meters.rmsDb(group, hw + (two ? k : 0)); }
        return true;
    }
    bool metersLive() const { return live() && meterAge < 25; }   // read in the last half second
    // Send the whole state again (after a reconnect or a workspace load).
    void resend() { sync.invalidate(); }
    void setRouting(const wm::mixer::RoutingMatrix* rt) { sync.setRouting(rt); }
    int writesLastSecond() const { return perSecond; }

private:
    void tryOpen() {
#ifndef WM_JUCE_AUDIO
        auto t = std::make_unique<wm::digiface::LibusbTransport>();
        std::string err;
        if (t->open(&err)) {
            liveTr = std::move(t);
            routesOk = liveTr->bulkReady(); sync.setTransport(*liveTr); sync.setRoutesEnabled(routesOk);
            reason.clear(); meterFails = 0; meterAge = 1000;
            return;
        }
        reason = err.empty() ? "device not found" : err;
#else
        reason = "no USB access in this build";
#endif
    }
    void timerCallback() override {
        ++tick;
        if (enabled_ && !live() && tick % 150 == 0) {   // every 3 s
#ifndef WM_JUCE_AUDIO
            tryOpen();
#endif
        }
        if (!enabled_) return;
        sync.setMonitors(wm::mixer::monitorBuses(mx.state()), wm::mixer::monitorSelected(mx.state()));   // A, B, C, ... and the one that plays
        const int n = sync.sync(mx);
        if (live() && sync.failed()) {   // writes did not reach the device: after three bad rounds in a row let go of it and look for it again
            if (++failStreak >= 3) { failStreak = 0; sync.setTransport(dry); sync.setRoutesEnabled(true); liveTr.reset(); reason = "connection lost, looking for the device again"; seenMeters = false; }
        } else failStreak = 0;
        readMeters();
        count += n;
        if (tick % 50 == 0) { perSecond = count; count = 0; }
    }
    // Six blocks per round: averages and peaks of the inputs, playbacks and outputs, as the vendor mixer reads them.
    void readMeters() {
        if (meterAge < 1000) ++meterAge;
        if (!live() || (meterFails >= 5 && tick % 50 != 0)) return;   // nothing came five times in a row: try once a second only
        uint8_t block[wm::digiface::MeterReader::kBlock]; bool any = false;
        for (int i = 0; i < 6; ++i) { if (!liveTr->bulkIn(block, int(sizeof block))) break; if (meters.feed(block, sizeof block) >= 0) any = true; }
        if (any) { meterFails = 0; meterAge = 0; seenMeters = true; } else ++meterFails;
    }
    struct NoTransport : wm::digiface::Transport { bool bulkOut(const std::vector<uint8_t>&) override { return true; } bool controlOut(const wm::digiface::ControlWrite&) override { return true; } };
    wm::mixer::Mixer& mx;
    NoTransport dry;
    wm::digiface::MeterReader meters; int meterFails = 0, meterAge = 1000; bool routesOk = true;
#ifndef WM_JUCE_AUDIO
    std::unique_ptr<wm::digiface::LibusbTransport> liveTr;
#else
    std::unique_ptr<wm::digiface::Transport> liveTr;
#endif
    wm::digiface::Sync sync;
    std::string reason;
    bool enabled_ = false, seenMeters = false;
    int tick = 0, count = 0, perSecond = 0, failStreak = 0;
};

}  // namespace wmui
