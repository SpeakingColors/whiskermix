// "Global OSC", the OSC addressing of TotalMix FX 2.1 and later: one absolute address per fader, so nothing has to be selected first.
// WhiskerMix speaks it in both directions with the same table:
//   1. as a remote of TotalMix (TotalMixPeer): on Windows and macOS RME's driver holds the hardware, so WhiskerMix works the Digiface through
//      TotalMix, faders, volumes, control room and meters included;
//   2. as the mixer (AppView, OSC remote control): a Stream Deck, Companion or tablet that speaks Global OSC works WhiskerMix.
// Checked against RME's own table (OSCProtocoll_260721, "Global OSC" for TotalMix FX 2.1, 21.07.2026): addresses, value kinds, channel
// numbers from 0, presets and snapshots from 1, and the fader curve (the same formula, see RemoteOsc.h). First written from two open source
// remotes, companion-module-rme-totalmix (MIT, Copyright (c) 2026 Daniel Jocher) and streamdeck-totalmix. NOT yet run against a real TotalMix.
//   /mix/{in|pb}/{channel}/{output}/faderlin  0..1 in the fader curve; .../fader dB; .../balpan -1..+1; .../solo 0/1
//   /{input|playback|output}/{channel}/mute, /phase, /name; /output/{n}/faderlin, /volume (dB), /balpan, /loopback
//   /input|playback/{n}/width, /msproc, /stereo; /controlroom/dim, speakerb, mainmono, linkab, recallvolume, talkback, externalin, mutefx
//   /level/{in|pb|out}/{n} peak in dBFS, sent only when it changes
//   /sendall 2, /sendsettings 1, /sendstate 1 ask for everything (2 = only sends above -65 dB); /status/device, /status/connection
//   /snapshot/load/1..8: 1 loads it; TotalMix sends 0 = off, 2 = active, 3 = active and changed since; /undo, /redo
// Read but never sent, because the table does not give the range or sign: /controlroom/dimreduction, extingain.
// Channels and outputs count single hardware channels from 0; a stereo pair is addressed by its left channel. Pure C++.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>
#include "MasterSolo.h"
#include "MixerModel.h"
#include "OscFeedback.h"
#include "RemoteOsc.h"
#include "Submix.h"

namespace wm::mixer {

using OscMap = std::map<std::string, float>;

namespace gosc {
inline std::vector<std::string> split(const std::string& a) {
    std::vector<std::string> v; size_t p = 1;
    if (a.empty() || a[0] != '/') return v;
    for (;;) { const size_t e = a.find('/', p); v.push_back(a.substr(p, e == std::string::npos ? e : e - p)); if (e == std::string::npos) return v; p = e + 1; }
}
inline int number(const std::string& s) { if (s.empty() || s.size() > 4) return -1; int n = 0; for (char c : s) { if (c < '0' || c > '9') return -1; n = n * 10 + (c - '0'); } return n; }
template <class S> inline int channelAt(const S& st, bool playback, int hw) { for (size_t c = 0; c < st.channels.size(); ++c) if (st.channels[c].playback == playback && st.channels[c].hwFirst == hw && hw >= 0) return int(c); return -1; }
template <class S> inline int busAt(const S& st, int hw) { for (size_t b = 0; b < st.buses.size(); ++b) if (st.buses[b].hwFirst == hw && hw >= 0) return int(b); return -1; }
}  // namespace gosc

// Every value of the mix that Global OSC has an address for. A monitor that plays the Main mix has no faders of its own here.
inline OscMap globalOscParams(const State& st, const RoutingMatrix& rt) {
    OscMap m; auto fader = [](float db) { return db <= kFaderMinDb - 5.0f ? 0.0f : dbToOscFader(db); };
    for (int c = 0; c < int(st.channels.size()); ++c) {
        const auto& ch = st.channels[size_t(c)]; if (ch.hwFirst < 0) continue;
        const std::string n = std::to_string(ch.hwFirst), own = (ch.playback ? "/playback/" : "/input/") + n, mix = (ch.playback ? "/mix/pb/" : "/mix/in/") + n + "/";
        m[own + "/mute"] = ch.mute; m[own + "/phase"] = ch.phaseL; m[own + "/msproc"] = ch.midSide;
        if (ch.stereoLinked) m[own + "/width"] = std::min(1.0f, ch.width);   // TotalMix: 1 = full stereo, 0 = mono; wider than 1 exists only in WhiskerMix's own path
        if (ch.stereoLinked) m[(ch.playback ? "/playback/" : "/input/") + std::to_string(ch.hwFirst + 1) + "/phase"] = ch.phaseR;
        for (int b = 0; b < int(st.buses.size()) && c < rt.inputs() && b < rt.outputs(); ++b) {
            const auto& bu = st.buses[size_t(b)]; if (bu.hwFirst < 0 || mixSource(st, b) != b) continue;
            const std::string a = mix + std::to_string(bu.hwFirst) + "/";
            const bool on = rt.routed(c, b) && !rt.muted(c, b);
            m[a + "faderlin"] = on ? fader(std::min(6.0f, rt.get(c, b) + (bu.noTrim ? 0.0f : ch.gainDb))) : 0.0f;
            m[a + "balpan"] = ch.pan; m[a + "solo"] = ch.solo && on && soloAppliesTo(st, b);
        }
    }
    for (int b = 0; b < int(st.buses.size()); ++b) {
        const auto& bu = st.buses[size_t(b)]; if (bu.hwFirst < 0) continue;
        const std::string a = "/output/" + std::to_string(bu.hwFirst) + "/";
        m[a + "faderlin"] = fader(isMonitorBus(st, b) ? std::min(bu.volumeDb, st.fn.monitorCapDb) : bu.volumeDb); m[a + "balpan"] = bu.pan; m[a + "mute"] = bu.mute; m[a + "loopback"] = bu.loopback;
    }
    const auto mons = monitorBuses(st);
    if (!mons.empty()) {
        m["/controlroom/dim"] = st.buses[size_t(mons[size_t(monitorSelected(st))])].dim; m["/controlroom/mainmono"] = st.buses[size_t(mons[0])].mono;
        if (mons.size() > 1) { m["/controlroom/speakerb"] = monitorSelected(st) == 1; m["/controlroom/linkab"] = st.buses[size_t(mons[0])].link && st.buses[size_t(mons[1])].link; }
        m["/controlroom/recallvolume"] = st.fn.recallDb;
        m["/controlroom/talkback"] = st.fn.talkback; m["/controlroom/externalin"] = st.fn.extInput; m["/controlroom/mutefx"] = st.fn.muteFx;
    }
    return m;
}

struct GlobalOscResult { bool known = false, changed = false, wantsAll = false, undo = false, redo = false; int snapshot = -1; };

// Puts one message into the mix. known = an address this table has (even when it changed nothing).
inline GlobalOscResult applyGlobalOsc(State& st, RoutingMatrix& rt, const OscMessage& m) {
    GlobalOscResult r; const auto p = gosc::split(m.address); if (p.empty()) return r;
    const float v = m.args.empty() ? 1.0f : m.args[0]; const bool on = v > 0.5f; if (!std::isfinite(v)) return r;
    auto put = [&](float& dst, float nv) { if (std::fabs(dst - nv) > 1e-4f) { dst = nv; r.changed = true; } };
    auto flag = [&](bool& dst) { if (dst != on) { dst = on; r.changed = true; } };
    if (p[0] == "sendall" || p[0] == "sendsettings" || p[0] == "sendstate" || p[0] == "sendchan" || p[0] == "sendmix" || p[0] == "sendsubmix") { r.known = r.wantsAll = true; return r; }
    if ((p[0] == "undo" || p[0] == "redo") && p.size() == 1) { r.known = true; (p[0] == "undo" ? r.undo : r.redo) = on; return r; }
    if (p[0] == "snapshot" && p.size() == 3 && p[1] == "load") { const int k = gosc::number(p[2]); if (k >= 1 && k <= 8) { r.known = true; if (on) r.snapshot = k - 1; } return r; }
    if (p[0] == "mix" && p.size() == 5) {
        const int c = gosc::channelAt(st, p[1] == "pb", gosc::number(p[2])), b = gosc::busAt(st, gosc::number(p[3]));
        if (c < 0 || b < 0 || c >= rt.inputs() || b >= rt.outputs() || mixSource(st, b) != b) return r;
        auto& ch = st.channels[size_t(c)]; const float gain = st.buses[size_t(b)].noTrim ? 0.0f : ch.gainDb;
        if (p[4] == "faderlin" || p[4] == "fader") {
            r.known = true; const float db = p[4] == "faderlin" ? oscFaderToDb(v) : v <= -64.9f ? -120.0f : std::min(6.0f, v);
            if (db <= kFaderMinDb - 5.0f + 0.01f) { if (rt.routed(c, b) && !rt.muted(c, b)) { rt.set(c, b, kNoRoute); r.changed = true; } return r; }
            const float want = std::max(kNoRoute + 1.0f, db - gain); if (rt.muted(c, b)) { rt.setMuted(c, b, false); r.changed = true; }
            if (!rt.routed(c, b) || std::fabs(rt.get(c, b) - want) > 1e-3f) { rt.set(c, b, want); r.changed = true; }
        } else if (p[4] == "balpan") { r.known = true; put(ch.pan, std::min(1.0f, std::max(-1.0f, v))); }
        else if (p[4] == "solo") { r.known = true; flag(ch.solo); }
        return r;
    }
    if ((p[0] == "input" || p[0] == "playback") && p.size() == 3) {
        const bool pb = p[0] == "playback"; const int hw = gosc::number(p[1]); int c = gosc::channelAt(st, pb, hw); bool right = false;
        if (c < 0 && hw > 0) { c = gosc::channelAt(st, pb, hw - 1); right = true; if (c >= 0 && !st.channels[size_t(c)].stereoLinked) c = -1; }
        if (c < 0) return r;
        auto& ch = st.channels[size_t(c)];
        if (p[2] == "phase") { r.known = true; flag(right ? ch.phaseR : ch.phaseL); } else if (p[2] == "mute" && !right) { r.known = true; flag(ch.mute); }
        else if (p[2] == "msproc" && !right) { r.known = true; flag(ch.midSide); }
        else if (p[2] == "width" && !right) { r.known = true; put(ch.width, std::min(1.0f, std::max(0.0f, v))); }
        return r;
    }
    if (p[0] == "output" && p.size() == 3) {
        const int b = gosc::busAt(st, gosc::number(p[1])); if (b < 0) return r; auto& bu = st.buses[size_t(b)];
        if (p[2] == "faderlin" || p[2] == "volume") { r.known = true; const float db = p[2] == "faderlin" ? oscFaderToDb(v) : v <= -64.9f ? -120.0f : v; put(bu.volumeDb, std::max(-120.0f, std::min(kMonitorMaxDb, db))); }
        else if (p[2] == "balpan") { r.known = true; put(bu.pan, std::min(1.0f, std::max(-1.0f, v))); }
        else if (p[2] == "mute") { r.known = true; flag(bu.mute); } else if (p[2] == "loopback") { r.known = true; flag(bu.loopback); }
        return r;
    }
    if (p[0] == "controlroom" && p.size() == 2) {
        const auto mons = monitorBuses(st); if (mons.empty()) return r; r.known = true;
        if (p[1] == "dim") flag(st.buses[size_t(mons[size_t(monitorSelected(st))])].dim);
        else if (p[1] == "mainmono") { for (int i : mons) flag(st.buses[size_t(i)].mono); }
        else if (p[1] == "speakerb") { if (mons.size() > 1 && (monitorSelected(st) == 1) != on) { selectMonitor(st, on ? 1 : 0); r.changed = true; } }
        else if (p[1] == "talkback") flag(st.fn.talkback); else if (p[1] == "externalin") flag(st.fn.extInput); else if (p[1] == "mutefx") flag(st.fn.muteFx);
        else if (p[1] == "linkab") { if (mons.size() > 1) for (int k = 0; k < 2; ++k) flag(st.buses[size_t(mons[size_t(k)])].link); }
        else if (p[1] == "recallvolume") put(st.fn.recallDb, std::min(kMonitorMaxDb, std::max(-120.0f, v)));
        else if (p[1] == "dimreduction") { for (int i : mons) put(st.buses[size_t(i)].dimDb, -std::min(65.0f, std::fabs(v))); }
        else if (p[1] == "extingain") put(st.fn.extGainDb, std::min(6.0f, std::max(-120.0f, v)));
        else if (p[1] == "recall") { if (on) r.changed = applyMonitorCmd(st, MonitorCmd::Recall); } else r.known = false;
    }
    return r;
}

// What changed since the last call, as messages. The first call after clear() returns everything.
inline std::vector<OscOut> globalOscChanges(const OscMap& now, OscMap& sent, bool force = false, size_t most = 100000) {
    std::vector<OscOut> o;
    for (const auto& kv : now) {
        auto it = sent.find(kv.first); if (!force && it != sent.end() && std::fabs(it->second - kv.second) < 5e-4f) continue;
        if (o.size() >= most) break;
        OscOut m; m.address = kv.first; m.f = kv.second; o.push_back(m); sent[kv.first] = kv.second;
    }
    return o;
}
// Names and the unit's name, for a remote that just connected.
inline std::vector<OscOut> globalOscNames(const State& st) {
    std::vector<OscOut> o; auto str = [&](const std::string& a, const std::string& v) { OscOut m; m.address = a; m.isString = true; m.s = v; o.push_back(m); };
    str("/status/device", "WhiskerMix");
    for (const auto& c : st.channels) if (c.hwFirst >= 0) str((c.playback ? "/playback/" : "/input/") + std::to_string(c.hwFirst) + "/name", c.name);
    for (const auto& b : st.buses) if (b.hwFirst >= 0) str("/output/" + std::to_string(b.hwFirst) + "/name", b.name);
    return o;
}

// WhiskerMix as a remote of TotalMix. The app owns the socket and calls tick() about 30 times a second.
//  - When the link starts, TotalMix's mix is read first and WhiskerMix takes it over: nothing is sent until that is done, so linking never
//    changes what you hear. Sends TotalMix does not mention are off there and are switched off here.
//  - After that every change goes both ways. A value that was just sent is not overwritten by an older echo for a moment.
//  - When another TotalMix snapshot becomes active the mix is read again, so sends that are off in it are off here too.
//  - No packet for three seconds = lost; when TotalMix comes back its mix is read again.
class TotalMixPeer {
public:
    enum class State_ { Off, Waiting, Reading, Linked, Lost };
    static constexpr uint32_t kEchoMs = 400, kQuietMs = 700, kReadMinMs = 1500, kLostMs = 3000, kAskMs = 1000, kRereadMs = 250;

    void start(uint32_t now) { state_ = State_::Waiting; reset(now); }
    void stop() { state_ = State_::Off; levels_.clear(); device_.clear(); info_ = {}; }
    State_ state() const { return state_; }
    const std::string& device() const { return device_; }
    int faders() const { return int(seen_.size()); }

    // What TotalMix tells about itself. Group 0 inputs, 1 playbacks, 2 outputs; keys are group * 1000 + hardware channel.
    struct Info { std::map<int, std::string> names; std::map<int, bool> stereo; int snapshot = 0; bool snapshotChanged = false, connected = true; };
    const Info& info() const { return info_; }
    // Loads a TotalMix snapshot (1..8); the mix is read again when TotalMix reports it as active.
    void loadSnapshot(int n) { if (n >= 1 && n <= 8 && state_ == State_::Linked) { OscOut o; o.address = "/snapshot/load/" + std::to_string(n); o.f = 1; queue_.push_back(o); wanted_ = n; } }
    // Strips whose names differ: puts TotalMix's names on them. Returns how many changed.
    int takeNames(wm::mixer::State& st) const {
        int n = 0; auto put = [&](std::string& dst, int key) { auto it = info_.names.find(key); if (it != info_.names.end() && !it->second.empty() && it->second != dst) { dst = it->second; ++n; } };
        for (auto& c : st.channels) if (c.hwFirst >= 0) put(c.name, (c.playback ? 1000 : 0) + c.hwFirst);
        for (auto& b : st.buses) if (b.hwFirst >= 0) put(b.name, 2000 + b.hwFirst);
        return n;
    }
    // Strips that are a pair on one side and single channels on the other, by name: these cannot follow each other fully.
    std::vector<std::string> pairMismatches(const wm::mixer::State& st) const {
        std::vector<std::string> v; auto look = [&](int key, bool two, const std::string& name) { auto it = info_.stereo.find(key); if (it != info_.stereo.end() && it->second != two) v.push_back(name); };
        for (auto& c : st.channels) if (c.hwFirst >= 0) look((c.playback ? 1000 : 0) + c.hwFirst, c.stereoLinked, c.name);
        for (auto& b : st.buses) if (b.hwFirst >= 0) look(2000 + b.hwFirst, b.stereo, b.name);
        return v;
    }

    // One message from TotalMix. Returns true when the mix changed (publish it, redraw).
    bool onMessage(wm::mixer::State& st, RoutingMatrix& rt, const OscMessage& m, uint32_t now) {
        if (state_ == State_::Off) return false;
        lastRx_ = now;
        if (m.address.compare(0, 7, "/level/") == 0) {
            const auto p = gosc::split(m.address); const int n = p.size() == 3 ? gosc::number(p[2]) : -1;
            if (n >= 0 && !m.args.empty()) levels_[(p[1] == "in" ? 0 : p[1] == "pb" ? 1000 : 2000) + n] = {std::max(-120.0f, std::min(24.0f, m.args[0]))};
            return false;
        }
        if (m.address == "/status/device") { if (!m.strings.empty()) device_ = m.strings[0].substr(0, 64); return false; }
        if (m.address == "/status/connection") { if (!m.args.empty()) info_.connected = m.args[0] > 0.5f; return false; }
        if (m.address.compare(0, 8, "/status/") == 0) return false;
        if (m.address.compare(0, 15, "/snapshot/load/") == 0) {
            const int n = gosc::number(m.address.substr(15)); const float v = m.args.empty() ? 0.0f : m.args[0]; if (n < 1 || n > 8) return false;
            if (v < 1.5f) { if (info_.snapshot == n) info_.snapshot = 0; return false; }
            const bool other = info_.snapshot != n; info_.snapshot = n; info_.snapshotChanged = v > 2.5f;
            if (state_ == State_::Linked && (n == wanted_ || (other && known_))) { wanted_ = 0; reread_ = now + kRereadMs; }   // let TotalMix finish loading first
            known_ = true; return false;
        }
        { const auto p = gosc::split(m.address); const int g = p.size() != 3 ? -1 : p[0] == "input" ? 0 : p[0] == "playback" ? 1000 : p[0] == "output" ? 2000 : -1, n = g < 0 ? -1 : gosc::number(p[1]);
          if (n >= 0 && n < 1000 && p[2] == "name") { if (!m.strings.empty()) info_.names[g + n] = m.strings[0].substr(0, 40); return false; }
          if (n >= 0 && n < 1000 && p[2] == "stereo") { if (!m.args.empty()) info_.stereo[g + n] = m.args[0] > 0.5f; return false; } }
        if (state_ == State_::Waiting || state_ == State_::Lost) { state_ = State_::Reading; readFrom_ = now; seen_.clear(); pending_.clear();
            // TotalMix has one fader per send, so the channel faders of the hardware strips go into their sends first (same levels)
            for (int c = 0; c < int(st.channels.size()) && c < rt.inputs(); ++c) { auto& ch = st.channels[size_t(c)]; if (ch.hwFirst < 0 || ch.gainDb == 0.0f) continue;
                for (int b = 0; b < rt.outputs() && b < int(st.buses.size()); ++b) if (rt.routed(c, b) && !st.buses[size_t(b)].noTrim) rt.set(c, b, std::max(kNoRoute + 1.0f, std::min(6.0f, rt.get(c, b) + ch.gainDb)));
                ch.gainDb = 0.0f; }
        }
        lastValue_ = now;
        const std::string key = canonical(m.address);
        if (state_ == State_::Linked) {   // an echo of something sent a moment ago must not pull a moving fader back
            auto it = sentAt_.find(key);
            if (it != sentAt_.end() && now - it->second < kEchoMs) { pending_[key] = m; return false; }
        }
        return take(st, rt, m, key);
    }

    // Returns the messages to send now. changed is set when held-back values were applied.
    std::vector<OscOut> tick(wm::mixer::State& st, RoutingMatrix& rt, uint32_t now, bool& changed) {
        std::vector<OscOut> out; if (state_ == State_::Off) return out;
        if ((state_ == State_::Linked || state_ == State_::Reading) && now - lastRx_ > kLostMs) { state_ = State_::Lost; levels_.clear(); lastAsk_ = now - kAskMs; }
        if (state_ == State_::Linked && reread_ != 0 && int32_t(now - reread_) >= 0) {   // another snapshot is active: read, send nothing until done
            reread_ = 0; state_ = State_::Reading; readFrom_ = lastValue_ = now; seen_.clear(); pending_.clear(); sentAt_.clear(); askNow_ = true; }
        if (state_ != State_::Linked) {
            // The first requests after a start can go unanswered, so it asks again until the mix has been read
            const bool nothingYet = state_ != State_::Reading || (seen_.empty() && now - lastValue_ > kAskMs);
            if ((nothingYet && now - lastAsk_ >= kAskMs) || askNow_) { askNow_ = false; lastAsk_ = now; ask(out); }
            if (state_ == State_::Reading && !seen_.empty() && now - readFrom_ >= kReadMinMs && now - lastValue_ >= kQuietMs) {
                changed = closeUnmentioned(st, rt) || changed;
                sent_ = globalOscParams(st, rt); state_ = State_::Linked; sentAt_.clear();
            }
            return out;
        }
        out.swap(queue_); if (!out.empty() || reread_ != 0) return out;   // a snapshot is being loaded: the old mix is not written into it
        for (auto it = pending_.begin(); it != pending_.end();) {
            auto s = sentAt_.find(it->first);
            if (s != sentAt_.end() && now - s->second < kEchoMs) { ++it; continue; }
            changed = take(st, rt, it->second, it->first) || changed; it = pending_.erase(it);
        }
        out = globalOscChanges(globalOscParams(st, rt), sent_, false, 48);   // the rest goes with the next tick
        for (const auto& o : out) { sentAt_[o.address] = now; pending_.erase(o.address); }
        if (now - lastAsk_ >= kAskMs) { lastAsk_ = now; OscOut o; o.address = "/sendstate"; o.f = 1; out.push_back(o); }   // keeps the link alive while nothing moves
        return out;
    }

    // Peak level in dBFS of a hardware channel (group 0 inputs, 1 playbacks, 2 outputs), or false when TotalMix does not send levels.
    bool level(int group, int hw, float& db) const {
        auto it = levels_.find(group * 1000 + hw); if (it == levels_.end()) return false;
        db = state_ == State_::Lost ? -120.0f : it->second.db; return true;   // TotalMix sends changes only: a steady tone keeps its last value
    }
    bool hasLevels() const { return !levels_.empty(); }

private:
    struct Level { float db; };
    static std::string canonical(const std::string& a) {   // dB forms name the same fader as the 0..1 form
        auto swap = [&](const char* from, const char* to) { const std::string f = from; return a.size() > f.size() && a.compare(a.size() - f.size(), f.size(), f) == 0 ? a.substr(0, a.size() - f.size()) + to : std::string(); };
        if (a.compare(0, 5, "/mix/") == 0) { const auto s = swap("/fader", "/faderlin"); if (!s.empty()) return s; }
        if (a.compare(0, 8, "/output/") == 0) { const auto s = swap("/volume", "/faderlin"); if (!s.empty()) return s; }
        return a;
    }
    void reset(uint32_t now) { sent_.clear(); sentAt_.clear(); pending_.clear(); seen_.clear(); levels_.clear(); info_ = {}; queue_.clear(); known_ = askNow_ = false; wanted_ = 0; reread_ = 0; lastRx_ = lastValue_ = now; lastAsk_ = now - kAskMs; }
    static void ask(std::vector<OscOut>& out) { for (auto a : {std::pair<const char*, float>{"/sendall", 2.0f}, {"/sendsettings", 1.0f}, {"/sendstate", 1.0f}}) { OscOut o; o.address = a.first; o.f = a.second; out.push_back(o); } }
    bool take(wm::mixer::State& st, RoutingMatrix& rt, const OscMessage& m, const std::string& key) {
        const bool linked = state_ == State_::Linked; OscMap before; if (linked) before = globalOscParams(st, rt);
        const auto r = applyGlobalOsc(st, rt, m); if (!r.known) return false;
        if (state_ == State_::Reading && key.size() > 9 && key.compare(key.size() - 9, 9, "/faderlin") == 0) seen_[key] = 1.0f;
        if (linked) for (const auto& kv : globalOscParams(st, rt)) { auto it = before.find(kv.first); if (kv.first == key || it == before.end() || it->second != kv.second) sent_[kv.first] = kv.second; }   // what TotalMix changed is never sent back to it
        return r.changed;
    }
    bool closeUnmentioned(wm::mixer::State& st, RoutingMatrix& rt) {
        bool mix = false; for (auto& s : seen_) mix = mix || s.first.compare(0, 5, "/mix/") == 0;
        if (!mix) return false;
        bool any = false;
        for (int c = 0; c < rt.inputs() && c < int(st.channels.size()); ++c) for (int b = 0; b < rt.outputs() && b < int(st.buses.size()); ++b) {
            const auto& ch = st.channels[size_t(c)]; const auto& bu = st.buses[size_t(b)]; if (ch.hwFirst < 0 || bu.hwFirst < 0 || mixSource(st, b) != b || !rt.routed(c, b)) continue;
            if (!seen_.count((ch.playback ? "/mix/pb/" : "/mix/in/") + std::to_string(ch.hwFirst) + "/" + std::to_string(bu.hwFirst) + "/faderlin")) { rt.set(c, b, kNoRoute); any = true; }
        }
        return any;
    }
    State_ state_ = State_::Off; OscMap sent_, seen_; std::map<std::string, uint32_t> sentAt_; std::map<std::string, OscMessage> pending_;
    std::map<int, Level> levels_; std::string device_; uint32_t lastRx_ = 0, lastValue_ = 0, lastAsk_ = 0, readFrom_ = 0, reread_ = 0;
    Info info_; std::vector<OscOut> queue_; bool known_ = false, askNow_ = false; int wanted_ = 0;
};

}  // namespace wm::mixer
