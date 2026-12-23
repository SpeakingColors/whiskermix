// Keeps the Digiface USB hardware mixer in step with the mixer model: call sync() whenever the state may have changed (a 20 ms timer in
// the app, like the vendor mixer's write pace). Only what changed is written, so a fader move costs one small transfer and an idle mixer
// costs nothing.
//
// The hardware mixer is a table of routes: one input or playback channel to one output channel, each with a signed gain (see
// DigifaceCodec.h). Everything the mixer does to a hardware channel is worked out here as those gains: fader, send, pan, balance, width,
// M/S, phase, mute, solo, talkback, listenback, external input, cue, PFL, DAW mode, and on the output side mono, listen checks, balance
// and polarity. Output volume, dim, mute, trim and the speaker switch use the output volume writes.
//   route table, gains, handle reuse      CONFIRMED (docs/DIGIFACE-PROTOCOL.md, replay of the "all faders" capture)
//   outputs 0 to 3 (Main, Main B)         CONFIRMED; other outputs and more than 16 routes at once: EXTRAPOLATED, not seen in a capture
// Not possible in the hardware (WhiskerMix's own effects): EQ, dynamics, room EQ, reverb, echo, limiter, subwoofer crossover.
// Everything can run against a RecordingTransport (dry run).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <vector>
#include "../../mixer/MasterSolo.h"
#include "../../mixer/MixerModel.h"
#include "../../mixer/Submix.h"
#include "DigifaceTransport.h"

namespace wm::digiface {

class Sync {
public:
    explicit Sync(Transport& t) : tr_(&t) {}
    // Switch to another transport (the real device after a reconnect); everything is sent again on the next sync().
    void setTransport(Transport& t) { tr_ = &t; invalidate(); }

    // Monitor buses (speaker sets A, B, C, ...) as bus indices, and which one plays (position in the list, 0 = A). Only the selected one is
    // written with its volume; the other hardware monitor outputs are written as 0. A monitor that is not on the hardware (hwFirst < 0, for
    // example the HDMI output) can be selected too: then every hardware monitor is silent.
    void setMonitors(const std::vector<int>& buses, int selected) { mons_ = buses; monSel_ = selected; }
    // Two-output form kept for the original Main / Speaker B pair: -1 = none. Only one of the two plays at a time.
    void setMainBuses(int mainA, int mainB) { mons_.clear(); if (mainA >= 0) mons_.push_back(mainA); if (mainB >= 0) mons_.push_back(mainB); }
    void setSpeakerB(bool on) { monSel_ = on ? 1 : 0; }
    // The routing matrix. Without it (older callers, tests) every channel plays on the Main output at its fader.
    void setRouting(const wm::mixer::RoutingMatrix* rt) { rt_ = rt; }

    // false = only the output volumes are written (the bulk interface is held by another driver).
    void setRoutesEnabled(bool on) { if (on != routesOn_) { routesOn_ = on; invalidate(); } }

    // Forget what was sent so the next sync() clears the route table and writes everything again (after the device reconnects).
    void invalidate() { live_.clear(); used_.clear(); ctl_.clear(); cleared_ = false; }

    // Returns the number of USB transfers made.
    int sync(const wm::mixer::Mixer& m) {
        int n = 0; failed_ = false;
        const auto& st = m.state();
        std::vector<Word> w;
        if (!cleared_ && routesOn_) {   // what the table holds at the start is unknown: end every route first
            for (int h = 0; h < kMaxHandles; ++h) w.push_back({0, uint8_t(kFirstHandle + h), 0});
            cleared_ = true;
        }
        const auto want = routesOn_ ? routes(m) : std::map<uint16_t, uint16_t>{};
        // 1. routes that ended free their handles
        for (auto it = live_.begin(); it != live_.end();) {
            if (want.count(it->first)) { ++it; continue; }
            w.push_back({0, it->second.handle, 0}); used_.erase(it->second.handle); it = live_.erase(it);
        }
        // 2. changed gains, then new routes on the lowest free handles (the monitor that plays first, so it stays inside the handles seen in captures)
        dropped_ = 0;
        std::vector<uint16_t> fresh;
        for (const auto& r : want) {
            auto it = live_.find(r.first);
            if (it == live_.end()) { fresh.push_back(r.first); continue; }
            if (it->second.value != r.second) { it->second.value = r.second; w.push_back({r.second, it->second.handle, 0}); }
        }
        const int first = playingOutput(st);
        std::stable_sort(fresh.begin(), fresh.end(), [&](uint16_t a, uint16_t b) { auto pr = [&](uint16_t v) { const int o = v >> 9; return first >= 0 && (o == first || o == first + 1) ? 0 : 1; }; return pr(a) < pr(b); });
        int h = 0;
        for (uint16_t b : fresh) {
            while (h < kMaxHandles && used_.count(uint8_t(kFirstHandle + h))) ++h;
            if (h >= kMaxHandles) { ++dropped_; continue; }
            const uint8_t id = uint8_t(kFirstHandle + h); used_.insert(id);
            const uint16_t v = want.at(b); live_[b] = {id, v};
            w.push_back({b, id, 0x40}); w.push_back({v, id, 0});
        }
        for (size_t i = 0; i < w.size(); i += 64) { send(std::vector<Word>(w.begin() + long(i), w.begin() + long(std::min(w.size(), i + 64)))); ++n; }
        // 3. hardware outputs: volume, dim, mute, trim, the maximum monitor volume; monitors that do not play are written as 0
        const int selBus = mons_.empty() ? -1 : (monSel_ >= 0 && monSel_ < int(mons_.size())) ? mons_[size_t(monSel_)] : mons_[0];
        for (size_t b = 0; b < st.buses.size(); ++b) {
            const auto& bus = st.buses[b];
            if (bus.hwFirst < 0) continue;
            bool isMon = false; for (int m2 : mons_) isMon |= m2 == int(b);
            float db = isMon ? std::min(bus.volumeDb, st.fn.monitorCapDb) : bus.volumeDb;
            db = bus.mute ? -120.0f : db + (bus.dim ? bus.dimDb : 0.0f) + std::max(-12.0f, std::min(12.0f, bus.trimDb));
            if (isMon && mons_.size() > 1 && int(b) != selBus) db = -120.0f;
            for (const auto& x : outputVolume(bus.hwFirst, bus.stereo, db)) {
                auto it = ctl_.find(x.index);
                if (it != ctl_.end() && it->second == x.value) continue;
                if (tr_->controlOut(x)) { ++n; ctl_[x.index] = x.value; }   // remembered only when it really went out
                else failed_ = true;
            }
        }
        if (failed_) invalidate();   // something did not reach the device: send everything again next time
        return n;
    }

    // Channel fader + send to Main in dB, with mute and the solo rules applied (the Main mix as one number per channel).
    float mainFaderDb(const wm::mixer::Mixer& m, int c) const { const int mb = wm::mixer::crMainIndex(m.state()); return faderDb(m, c, mb); }

    // Every route the mix needs: bind value -> gain word.
    std::map<uint16_t, uint16_t> routes(const wm::mixer::Mixer& m) const {
        using namespace wm::mixer;
        std::map<uint16_t, uint16_t> out;
        const auto& st = m.state();
        const int mainBus = std::max(0, crMainIndex(st));
        const bool pfl = st.fn.pfl && m.anySolo();
        const int act = mons_.empty() ? -1 : (monSel_ >= 0 && monSel_ < int(mons_.size())) ? mons_[size_t(monSel_)] : mons_[0];
        const int cueDest = cueDestination(st, act), cued = st.fn.cueBus;
        const bool cue = !pfl && cueDest >= 0 && cued >= 0 && cued < int(st.buses.size()) && cued != cueDest;
        for (int b = 0; b < int(st.buses.size()); ++b) {
            const auto& bu = st.buses[size_t(b)];
            if (bu.hwFirst < 0 || bu.hwFirst > 126) continue;
            // the 2 x 2 of the output side: mono, listen check, balance, polarity
            double o[2][2] = {{1, 0}, {0, 1}};   // o[side][in side]
            if (bu.mono || !bu.stereo) o[0][0] = o[0][1] = o[1][0] = o[1][1] = 0.5;
            if (bu.check > 0) {
                double p[2][2] = {{o[0][0], o[0][1]}, {o[1][0], o[1][1]}};
                for (int k = 0; k < 2; ++k) {
                    if (bu.check == 1) o[1][k] = p[0][k]; else if (bu.check == 2) o[0][k] = p[1][k];
                    else if (bu.check == 3) o[0][k] = o[1][k] = 0.5 * (p[0][k] - p[1][k]); else { o[0][k] = p[1][k]; o[1][k] = p[0][k]; }
                }
            }
            const double bl = (bu.pan > 0 ? 1.0 - bu.pan : 1.0) * (bu.polL ? -1 : 1), br = (bu.pan < 0 ? 1.0 + bu.pan : 1.0) * (bu.polR ? -1 : 1);
            for (int k = 0; k < 2; ++k) { o[0][k] *= bl; o[1][k] *= br; }
            const bool isCue = b == cueDest && cue, isPfl = b == cueDest && pfl;
            const int from = isCue ? cued : b, src = mixSource(st, from);
            double cv = 1.0;
            if (isCue) { const auto& cb = st.buses[size_t(busReference(st, cued))]; cv = cb.mute ? 0.0 : amp(cb.volumeDb); }
            for (int c = 0; c < int(st.channels.size()); ++c) {
                const auto& ch = st.channels[size_t(c)];
                if (ch.hwFirst < 0 || ch.hwFirst > 254) continue;
                double x[2][2] = {{0, 0}, {0, 0}};   // x[mix side][channel side]
                if (st.fn.dawMode && !isPfl) {
                    const int sd = dawRoute(st, c, src);
                    if (ch.stereoLinked) { if (sd == 3) x[0][0] = x[1][1] = 1; } else { if (sd & 1) x[0][0] = 1; if (sd & 2) x[1][0] = 1; }
                } else {
                    double g = 0; bool inv = false;
                    if (isPfl) g = ch.solo ? 1.0 : 0.0;
                    else { g = amp(sendDb(m, c, from, src, mainBus)); inv = rt_ && c < rt_->inputs() && src < rt_->outputs() && rt_->inverted(c, src); }
                    if (g <= 0) continue;
                    double mk[2][2] = {{1, 0}, {0, 1}};   // matrix mono mode: [mix side][channel side]
                    if (!isPfl && rt_ && c < rt_->inputs() && src < rt_->outputs() && !rt_->plain(c, src)) {
                        using RM = RoutingMatrix;
                        mk[0][0] = rt_->cross(c, src, RM::LL); mk[1][1] = rt_->cross(c, src, RM::RR); mk[1][0] = rt_->cross(c, src, RM::LR); mk[0][1] = rt_->cross(c, src, RM::RL);
                    }
                    strip(ch, isPfl, mk, x);
                    for (auto& r : x) for (auto& v : r) v *= g * cv * (inv ? -1 : 1);
                }
                for (int s = 0; s < (bu.stereo ? 2 : 1); ++s) for (int k = 0; k < (ch.stereoLinked ? 2 : 1); ++k) {
                    const double a = o[s][0] * x[0][k] + o[s][1] * x[1][k];
                    const uint16_t v = encodeAmp(a);
                    if (v != 0) out[bindValue(bu.hwFirst + s, ch.playback, ch.hwFirst + k)] = v;
                }
            }
        }
        return out;
    }
    // True when the last sync() had a transfer that failed (device unplugged, stalled or held by another driver).
    bool failed() const { return failed_; }
    struct Route { uint8_t handle; uint16_t value; };
    const std::map<uint16_t, Route>& live() const { return live_; }          // bind value -> handle and gain
    const std::map<uint16_t, int>& outputs() const { return ctl_; }
    int dropped() const { return dropped_; }                                  // routes that found no free handle

private:
    static double amp(float db) { return db <= -119.0f ? 0.0 : std::pow(10.0, double(db) / 20.0); }
    int playingOutput(const wm::mixer::State& st) const {
        const int b = mons_.empty() ? wm::mixer::crMainIndex(st) : mons_[size_t(monSel_ >= 0 && monSel_ < int(mons_.size()) ? monSel_ : 0)];
        return b >= 0 && b < int(st.buses.size()) ? st.buses[size_t(b)].hwFirst : -1;
    }
    float faderDb(const wm::mixer::Mixer& m, int c, int bus) const {
        const auto& st = m.state(); const auto& ch = st.channels[size_t(c)];
        if (ch.mute) return -120.0f;
        if (!st.fn.pfl && m.anySolo() && !ch.solo && (bus < 0 || wm::mixer::soloAppliesTo(st, bus))) return -120.0f;
        float db = ch.gainDb;
        if (rt_ && bus >= 0 && c < rt_->inputs() && bus < rt_->outputs()) {
            if (!rt_->routed(c, bus) || rt_->muted(c, bus)) return -120.0f;
            db = (st.buses[size_t(bus)].noTrim ? 0.0f : ch.gainDb) + rt_->get(c, bus);
        }
        return std::max(-120.0f, std::min(6.0f, db));
    }
    // Fader and send of channel c in output b (whose mix is the row of output src), with the control room functions applied.
    float sendDb(const wm::mixer::Mixer& m, int c, int b, int src, int mainBus) const {
        const bool row = rt_ ? c < rt_->inputs() && src < rt_->outputs() : src == mainBus;
        const float f = row ? faderDb(m, c, src) : -120.0f;
        return wm::mixer::monitorSendDb(m.state(), c, b, f > -119.9f, f);
    }
    // Pan, width, M/S and phase of one strip: x[mix side][channel side]. The same rules as the software engine.
    static void strip(const wm::mixer::Channel& ch, bool preFader, const double mk[2][2], double x[2][2]) {
        if (!ch.stereoLinked) {   // mono: constant power pan, -3 dB in the centre (the capture shows it)
            const double p = preFader ? 0.0 : ch.pan, s = ch.phaseL && !preFader ? -1 : 1;
            x[0][0] = preFader ? 1 : mk[0][0] * s * std::cos((p + 1) * 0.78539816339744831); x[1][0] = preFader ? 1 : mk[1][1] * s * std::sin((p + 1) * 0.78539816339744831);
            return;
        }
        const double w = std::max(0.0f, std::min(2.0f, ch.width));
        for (int k = 0; k < 2; ++k) {
            double l = k == 0, r = k == 1;
            if (ch.midSide) { const double mid = l, sd = r; l = mid + sd; r = mid - sd; }
            const double mid = 0.5 * (l + r), sd = 0.5 * (l - r) * w;
            const double a = (mid + sd) * (ch.phaseL && !preFader ? -1 : 1), b = (mid - sd) * (ch.phaseR && !preFader ? -1 : 1);
            x[0][k] = (mk[0][0] * a + mk[0][1] * b) * (preFader ? 1 : ch.pan > 0 ? 1.0 - ch.pan : 1.0);
            x[1][k] = (mk[1][0] * a + mk[1][1] * b) * (preFader ? 1 : ch.pan < 0 ? 1.0 + ch.pan : 1.0);
        }
    }
    void send(const std::vector<Word>& w) { if (!w.empty() && !tr_->bulkOut(pack(w))) failed_ = true; }
    Transport* tr_;
    const wm::mixer::RoutingMatrix* rt_ = nullptr;
    std::vector<int> mons_;   // monitor buses in order A, B, C, ...
    int monSel_ = 0;          // which of them plays
    bool failed_ = false, cleared_ = false, routesOn_ = true;
    int dropped_ = 0;
    std::map<uint16_t, Route> live_; std::set<uint8_t> used_;
    std::map<uint16_t, int> ctl_;
};

}  // namespace wm::digiface
